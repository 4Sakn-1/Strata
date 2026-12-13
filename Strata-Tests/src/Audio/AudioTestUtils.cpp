#include "AudioTestUtils.h"

#include <Strata/Core/FileSystem.h>

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <iterator>
#include <optional>
#include <utility>

namespace Strata::Tests {

	namespace {

		// Sample formats of WAV files.
		constexpr uint16_t c_PcmFormat = 1;
		constexpr uint16_t c_FloatFormat = 3;

		// The header of an MPEG-1 Layer III frame without a checksum: 128 kbit/s, 44100 Hz,
		// mono. A frame takes 144 * 128000 / 44100 bytes, 417 without the padding byte. The
		// zeros after the header make side information that points at no data at all, which
		// decodes to silence.
		constexpr uint8_t c_Mp3FrameHeader[] = { 0xFF, 0xFB, 0x90, 0xC0 };
		constexpr size_t c_Mp3FrameSize = 417;

		// WAV files are little-endian whatever the machine.
		void AppendUInt16(std::vector<uint8_t>& data, uint16_t value)
		{
			data.push_back((uint8_t)(value & 0xFF));
			data.push_back((uint8_t)(value >> 8));
		}

		void AppendUInt32(std::vector<uint8_t>& data, uint32_t value)
		{
			for (uint32_t shift = 0; shift < 32; shift += 8)
				data.push_back((uint8_t)((value >> shift) & 0xFF));
		}

		void AppendTag(std::vector<uint8_t>& data, std::string_view tag)
		{
			data.insert(data.end(), tag.begin(), tag.end());
		}

		// A WAV file of @p samples, which are already in the format the header names.
		std::vector<uint8_t> CreateWav(uint16_t format, uint16_t bitsPerSample, uint32_t channelCount, uint32_t sampleRate, const std::vector<uint8_t>& samples)
		{
			const uint32_t blockAlign = channelCount * bitsPerSample / 8;

			std::vector<uint8_t> data;
			AppendTag(data, "RIFF");
			AppendUInt32(data, 36 + (uint32_t)samples.size());
			AppendTag(data, "WAVE");

			AppendTag(data, "fmt ");
			AppendUInt32(data, 16);
			AppendUInt16(data, format);
			AppendUInt16(data, (uint16_t)channelCount);
			AppendUInt32(data, sampleRate);
			AppendUInt32(data, sampleRate * blockAlign);
			AppendUInt16(data, (uint16_t)blockAlign);
			AppendUInt16(data, bitsPerSample);

			AppendTag(data, "data");
			AppendUInt32(data, (uint32_t)samples.size());
			data.insert(data.end(), samples.begin(), samples.end());
			return data;
		}

		AudioEngineSpecification GetDevicelessSpecification(uint32_t sampleRate)
		{
			AudioEngineSpecification specification;
			specification.UseDevice = false;
			specification.SampleRate = sampleRate;
			return specification;
		}

	}

	std::vector<uint8_t> CreateFloatWav(std::span<const float> samples, uint32_t channelCount, uint32_t sampleRate)
	{
		std::vector<uint8_t> bytes;
		for (const float sample : samples)
			AppendUInt32(bytes, std::bit_cast<uint32_t>(sample));

		return CreateWav(c_FloatFormat, 32, channelCount, sampleRate, bytes);
	}

	std::vector<uint8_t> CreatePcm16Wav(std::span<const int16_t> samples, uint32_t channelCount, uint32_t sampleRate)
	{
		std::vector<uint8_t> bytes;
		for (const int16_t sample : samples)
			AppendUInt16(bytes, (uint16_t)sample);

		return CreateWav(c_PcmFormat, 16, channelCount, sampleRate, bytes);
	}

	std::vector<uint8_t> CreateSilentMp3(uint32_t mpegFrameCount)
	{
		std::vector<uint8_t> data;
		for (uint32_t i = 0; i < mpegFrameCount; i++)
		{
			data.insert(data.end(), std::begin(c_Mp3FrameHeader), std::end(c_Mp3FrameHeader));
			data.resize(data.size() + c_Mp3FrameSize - sizeof(c_Mp3FrameHeader), 0);
		}

		return data;
	}

	Ref<AudioClip> CreateClip(std::span<const float> samples, uint32_t channelCount, uint32_t sampleRate)
	{
		const Ref<AudioClip> clip = AudioClip::Create(CreateFloatWav(samples, channelCount, sampleRate), "TestClip");
		REQUIRE(clip);
		return clip;
	}

	Ref<AudioClip> CreateConstantClip(float value, size_t frameCount, uint32_t sampleRate)
	{
		const std::vector<float> samples(frameCount, value);
		return CreateClip(samples, 1, sampleRate);
	}

	Ref<AudioClip> CreateRampClip(size_t frameCount, float step)
	{
		std::vector<float> samples;
		for (size_t i = 0; i < frameCount; i++)
			samples.push_back((float)(i + 1) * step);

		return CreateClip(samples);
	}

	Buffer ReadAudioSample(std::string_view name)
	{
		std::optional<Buffer> data = FileSystem::ReadFileBinary(FileSystem::ToPath(STRATA_AUDIO_SAMPLE_DIR) / FileSystem::ToPath(name));
		REQUIRE(data);
		return std::move(*data);
	}

	ScopedAudioEngine::ScopedAudioEngine(uint32_t sampleRate)
		: ScopedAudioEngine(GetDevicelessSpecification(sampleRate))
	{
	}

	ScopedAudioEngine::ScopedAudioEngine(const AudioEngineSpecification& specification)
	{
		REQUIRE_FALSE(AudioEngine::IsInitialized());
		REQUIRE(AudioEngine::Init(specification));
	}

	ScopedAudioEngine::~ScopedAudioEngine()
	{
		AudioEngine::Shutdown();
	}

	StereoFrames MixFrames(size_t frameCount)
	{
		std::vector<float> samples(frameCount * AudioEngine::ChannelCount);
		AudioEngine::Mix(samples);

		StereoFrames frames;
		for (size_t i = 0; i < frameCount; i++)
		{
			frames.Left.push_back(samples[i * AudioEngine::ChannelCount]);
			frames.Right.push_back(samples[i * AudioEngine::ChannelCount + 1]);
		}

		return frames;
	}

}
