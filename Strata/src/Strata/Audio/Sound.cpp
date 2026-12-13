#include "stpch.h"
#include "Strata/Audio/Sound.h"

#include "Strata/Audio/AudioEngine.h"

#include <miniaudio.h>

namespace Strata {

	struct Sound::Data
	{
		// The engine the sound plays through, kept for as long as the sound needs it.
		Ref<void> Engine;
		Ref<AudioClip> Clip;
		// The decoder reads the clip, and the voice plays what it decodes. Both are made anew
		// when a sound that played starts over: a voice keeps frames it has decoded, which it
		// would play first after going back to the start.
		Scope<ma_decoder> Decoder;
		Scope<ma_sound> Voice;
		float Volume = 1.0f;
		float Pitch = 1.0f;
		float Pan = 0.0f;
		bool Looping = false;
		bool Paused = false;
		// Whether the voice has not played yet, and so is where a new one would be.
		bool Fresh = false;

		~Data()
		{
			DestroyVoice();
		}

		// Makes a decoder and a voice at the start of the clip. Returns false and logs an error
		// when they cannot be made: the sound then has no voice, and is silent.
		bool CreateVoice();
		void DestroyVoice();
		// Whether the sound has a voice in the engine that runs. Nothing mixes the voices of
		// an engine that has shut down.
		bool HasCurrentVoice() const { return Voice && Engine == AudioEngine::GetNativeEngine(); }
	};

	bool Sound::Data::CreateVoice()
	{
		DestroyVoice();

		const Buffer& data = Clip->GetData();
		const ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
		Scope<ma_decoder> decoder = CreateScope<ma_decoder>();
		ma_result result = ma_decoder_init_memory(data.Data(), (size_t)data.Size(), &config, decoder.get());
		if (result != MA_SUCCESS)
		{
			ST_CORE_ERROR("'{0}' cannot be played: {1}", Clip->GetName(), ma_result_description(result));
			return false;
		}

		// The scene places its sounds itself, by their volume and pan: miniaudio's own
		// placement in three dimensions is left out.
		Scope<ma_sound> voice = CreateScope<ma_sound>();
		result = ma_sound_init_from_data_source(static_cast<ma_engine*>(Engine.get()), decoder.get(), MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, voice.get());
		if (result != MA_SUCCESS)
		{
			ma_decoder_uninit(decoder.get());
			ST_CORE_ERROR("'{0}' cannot be played: {1}", Clip->GetName(), ma_result_description(result));
			return false;
		}

		ma_sound_set_volume(voice.get(), Volume);
		ma_sound_set_pitch(voice.get(), Pitch);
		ma_sound_set_pan(voice.get(), Pan);
		ma_sound_set_looping(voice.get(), Looping);

		Decoder = std::move(decoder);
		Voice = std::move(voice);
		Fresh = true;
		return true;
	}

	void Sound::Data::DestroyVoice()
	{
		// The voice first: the mix reads from the decoder until the voice has left it.
		if (Voice)
		{
			ma_sound_uninit(Voice.get());
			Voice.reset();
		}

		if (Decoder)
		{
			ma_decoder_uninit(Decoder.get());
			Decoder.reset();
		}

		Fresh = false;
		Paused = false;
	}

	Scope<Sound> Sound::Create(const Ref<AudioClip>& clip)
	{
		ST_PROFILE_FUNCTION();

		ST_CORE_VERIFY(clip, "A sound needs a clip to play");
		ST_CORE_VERIFY(AudioEngine::IsInitialized(), "Sounds can only be made while the audio engine runs");
		if (!clip || !AudioEngine::IsInitialized())
			return nullptr;

		Scope<Data> data = CreateScope<Data>();
		data->Engine = AudioEngine::GetNativeEngine();
		data->Clip = clip;
		if (!data->CreateVoice())
			return nullptr;

		return Scope<Sound>(new Sound(std::move(data)));
	}

	Sound::Sound(Scope<Data> data)
		: m_Data(std::move(data))
	{
	}

	Sound::~Sound() = default;

	void Sound::Play()
	{
		const Ref<void>& engine = AudioEngine::GetNativeEngine();
		if (!engine)
			return;

		// The engine the voice was made in has shut down since: the sound moves to this one.
		if (m_Data->Engine != engine)
		{
			m_Data->DestroyVoice();
			m_Data->Engine = engine;
		}

		if (!m_Data->Fresh && !m_Data->CreateVoice())
			return;

		m_Data->Fresh = false;
		m_Data->Paused = false;
		ma_sound_start(m_Data->Voice.get());
	}

	void Sound::Pause()
	{
		if (!IsPlaying())
			return;

		ma_sound_stop(m_Data->Voice.get());
		m_Data->Paused = true;
	}

	void Sound::Resume()
	{
		if (!IsPaused())
			return;

		m_Data->Paused = false;
		// A voice the mix ran to the end of just before the pause has nothing left to play.
		if (!ma_sound_at_end(m_Data->Voice.get()))
			ma_sound_start(m_Data->Voice.get());
	}

	void Sound::Stop()
	{
		if (m_Data->Voice)
			ma_sound_stop(m_Data->Voice.get());

		m_Data->Paused = false;
	}

	bool Sound::IsPlaying() const
	{
		// miniaudio stops a voice that ran out at the next mix: until then it is at its end.
		const ma_sound* voice = m_Data->Voice.get();
		return m_Data->HasCurrentVoice() && ma_sound_is_playing(voice) && !ma_sound_at_end(voice);
	}

	bool Sound::IsPaused() const
	{
		return m_Data->Paused && m_Data->HasCurrentVoice();
	}

	void Sound::SetVolume(float volume)
	{
		const bool valid = volume >= 0.0f && volume <= MaxVolume;
		ST_CORE_VERIFY(valid, "A sound cannot have a volume of {0}", volume);
		if (!valid)
			return;

		m_Data->Volume = volume;
		if (m_Data->Voice)
			ma_sound_set_volume(m_Data->Voice.get(), volume);
	}

	float Sound::GetVolume() const
	{
		return m_Data->Volume;
	}

	void Sound::SetPitch(float pitch)
	{
		const bool valid = pitch >= MinPitch && pitch <= MaxPitch;
		ST_CORE_VERIFY(valid, "A sound cannot have a pitch of {0}", pitch);
		if (!valid)
			return;

		m_Data->Pitch = pitch;
		if (m_Data->Voice)
			ma_sound_set_pitch(m_Data->Voice.get(), pitch);
	}

	float Sound::GetPitch() const
	{
		return m_Data->Pitch;
	}

	void Sound::SetPan(float pan)
	{
		const bool valid = pan >= -1.0f && pan <= 1.0f;
		ST_CORE_VERIFY(valid, "A sound cannot have a pan of {0}", pan);
		if (!valid)
			return;

		m_Data->Pan = pan;
		if (m_Data->Voice)
			ma_sound_set_pan(m_Data->Voice.get(), pan);
	}

	float Sound::GetPan() const
	{
		return m_Data->Pan;
	}

	void Sound::SetLooping(bool looping)
	{
		m_Data->Looping = looping;
		if (m_Data->Voice)
			ma_sound_set_looping(m_Data->Voice.get(), looping);
	}

	bool Sound::IsLooping() const
	{
		return m_Data->Looping;
	}

	const Ref<AudioClip>& Sound::GetClip() const
	{
		return m_Data->Clip;
	}

}
