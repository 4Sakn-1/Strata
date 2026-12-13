#include "stpch.h"
#include "Strata/Audio/AudioEngine.h"

#include "Strata/Audio/Sound.h"

#include <miniaudio.h>

#include <cmath>
#include <vector>

namespace Strata {

	namespace {

		// How many frames Advance mixes at a time, which bounds the memory it needs.
		constexpr uint64_t c_AdvanceFrames = 4096;

		struct AudioEngineData
		{
			// The miniaudio engine, shared with the sounds that play through it.
			Ref<void> Engine;
			bool HasDevice = false;
			uint32_t SampleRate = 0;
			float Volume = 1.0f;
			// What is left of a frame for Advance to mix, less than one.
			double PendingFrames = 0.0;
			// Where Advance mixes what nobody hears.
			std::vector<float> Discarded;
		};

		Scope<AudioEngineData> s_Data;

		ma_engine* GetEngine()
		{
			return static_cast<ma_engine*>(s_Data->Engine.get());
		}

		// Makes a miniaudio engine. Returns null with the reason in @p result when it cannot.
		Ref<void> CreateEngine(const ma_engine_config& config, ma_result& result)
		{
			Scope<ma_engine> engine = CreateScope<ma_engine>();
			result = ma_engine_init(&config, engine.get());
			if (result != MA_SUCCESS)
				return nullptr;

			return Ref<void>(engine.release(), [](void* pointer)
			{
				ma_engine* miniaudioEngine = static_cast<ma_engine*>(pointer);
				ma_engine_uninit(miniaudioEngine);
				delete miniaudioEngine;
			});
		}

		// The name of the device a miniaudio engine plays through.
		std::string GetDeviceName(ma_engine* engine)
		{
			ma_device_info info = {};
			if (ma_device_get_info(ma_engine_get_device(engine), ma_device_type_playback, &info) != MA_SUCCESS)
				return "the default device";

			return info.name;
		}

	}

	bool AudioEngine::Init(const AudioEngineSpecification& specification)
	{
		ST_PROFILE_FUNCTION();

		ST_CORE_VERIFY(!IsInitialized(), "The audio engine runs already");
		if (IsInitialized())
			return true;

		const bool rateValid = specification.SampleRate >= MinSampleRate && specification.SampleRate <= MaxSampleRate;
		ST_CORE_VERIFY(rateValid, "The audio engine cannot mix {0} frames per second", specification.SampleRate);
		if (!rateValid)
			return false;

		ma_engine_config config = ma_engine_config_init();
		config.channels = ChannelCount;

		ma_result result = MA_SUCCESS;
		Ref<void> engine;
		if (specification.UseDevice)
		{
			engine = CreateEngine(config, result);
			if (!engine)
				ST_CORE_WARN("No audio device could be opened ({0}): sounds play without being heard.", ma_result_description(result));
		}

		const bool hasDevice = engine != nullptr;
		if (!hasDevice)
		{
			config.noDevice = MA_TRUE;
			config.sampleRate = specification.SampleRate;
			engine = CreateEngine(config, result);
			if (!engine)
			{
				ST_CORE_ERROR("The audio engine could not be started: {0}", ma_result_description(result));
				return false;
			}
		}

		s_Data = CreateScope<AudioEngineData>();
		s_Data->Engine = engine;
		s_Data->HasDevice = hasDevice;
		s_Data->SampleRate = ma_engine_get_sample_rate(GetEngine());

		if (hasDevice)
			ST_CORE_INFO("Audio plays through {0} at {1} frames per second", GetDeviceName(GetEngine()), s_Data->SampleRate);
		else
			ST_CORE_INFO("Audio is mixed without a device at {0} frames per second", s_Data->SampleRate);

		return true;
	}

	void AudioEngine::Shutdown()
	{
		if (!s_Data)
			return;

		// Sounds that still exist hold on to the engine, which goes when they do. The device
		// stops now, and with it everything that would have been heard: those sounds count
		// as stopped from here on (see Sound).
		if (s_Data->HasDevice)
			ma_engine_stop(GetEngine());

		s_Data.reset();
	}

	bool AudioEngine::IsInitialized()
	{
		return s_Data != nullptr;
	}

	bool AudioEngine::HasDevice()
	{
		return s_Data && s_Data->HasDevice;
	}

	uint32_t AudioEngine::GetSampleRate()
	{
		ST_CORE_VERIFY(IsInitialized(), "The audio engine does not run");
		return IsInitialized() ? s_Data->SampleRate : 0;
	}

	void AudioEngine::SetVolume(float volume)
	{
		const bool valid = volume >= 0.0f && volume <= Sound::MaxVolume;
		ST_CORE_VERIFY(IsInitialized(), "The audio engine does not run");
		ST_CORE_VERIFY(valid, "The audio engine cannot have a volume of {0}", volume);
		if (!IsInitialized() || !valid)
			return;

		s_Data->Volume = volume;
		ma_engine_set_volume(GetEngine(), volume);
	}

	float AudioEngine::GetVolume()
	{
		ST_CORE_VERIFY(IsInitialized(), "The audio engine does not run");
		return IsInitialized() ? s_Data->Volume : 0.0f;
	}

	void AudioEngine::Advance(Timestep timestep)
	{
		ST_PROFILE_FUNCTION();

		const float seconds = timestep.GetSeconds();
		const bool timeValid = std::isfinite(seconds) && seconds >= 0.0f;
		ST_CORE_VERIFY(IsInitialized(), "The audio engine does not run");
		ST_CORE_VERIFY(timeValid, "Audio cannot move on by {0} seconds", seconds);
		if (!IsInitialized() || !timeValid || s_Data->HasDevice)
			return;

		s_Data->PendingFrames += (double)seconds * s_Data->SampleRate;
		uint64_t frames = (uint64_t)s_Data->PendingFrames;
		s_Data->PendingFrames -= (double)frames;

		s_Data->Discarded.resize(c_AdvanceFrames * ChannelCount);
		while (frames > 0)
		{
			const uint64_t count = std::min(frames, c_AdvanceFrames);
			ma_engine_read_pcm_frames(GetEngine(), s_Data->Discarded.data(), count, nullptr);
			frames -= count;
		}
	}

	void AudioEngine::Mix(std::span<float> output)
	{
		ST_PROFILE_FUNCTION();

		ST_CORE_VERIFY(IsInitialized(), "The audio engine does not run");
		ST_CORE_VERIFY(!HasDevice(), "The mix of an audio device cannot be taken");
		ST_CORE_VERIFY(output.size() % ChannelCount == 0, "A mix takes {0} samples to a frame, which {1} samples are not made of", ChannelCount, output.size());
		if (!IsInitialized() || HasDevice() || output.size() % ChannelCount != 0)
			return;

		ma_uint64 mixed = 0;
		if (!output.empty())
			ma_engine_read_pcm_frames(GetEngine(), output.data(), output.size() / ChannelCount, &mixed);

		// Whatever miniaudio did not fill is silence.
		std::fill(output.begin() + (ptrdiff_t)(mixed * ChannelCount), output.end(), 0.0f);
	}

	const Ref<void>& AudioEngine::GetNativeEngine()
	{
		static const Ref<void> s_NoEngine;
		return s_Data ? s_Data->Engine : s_NoEngine;
	}

}
