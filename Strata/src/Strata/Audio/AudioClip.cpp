#include "stpch.h"
#include "Strata/Audio/AudioClip.h"

#include <miniaudio.h>

namespace Strata {

	Ref<AudioClip> AudioClip::Create(std::span<const uint8_t> data, const std::string& name)
	{
		ST_PROFILE_FUNCTION();

		if (data.empty())
		{
			ST_CORE_ERROR("'{0}' is not a sound: it is empty", name);
			return nullptr;
		}

		// The decoder reads what the file says about the sound, which is all a clip has to
		// know: sounds decode it again as they play.
		const ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
		ma_decoder decoder;
		const ma_result result = ma_decoder_init_memory(data.data(), data.size(), &config, &decoder);
		if (result != MA_SUCCESS)
		{
			ST_CORE_ERROR("'{0}' is not a sound the engine can read (WAV, FLAC, MP3 or Ogg Vorbis): {1}", name, ma_result_description(result));
			return nullptr;
		}

		ma_uint32 channelCount = 0;
		ma_uint32 sampleRate = 0;
		ma_uint64 frameCount = 0;
		ma_decoder_get_data_format(&decoder, nullptr, &channelCount, &sampleRate, nullptr, 0);
		if (ma_decoder_get_length_in_pcm_frames(&decoder, &frameCount) != MA_SUCCESS)
			frameCount = 0;
		ma_decoder_uninit(&decoder);

		if (channelCount == 0)
		{
			ST_CORE_ERROR("'{0}' is not a sound the engine can play: it has no channels", name);
			return nullptr;
		}

		if (sampleRate < MinSampleRate || sampleRate > MaxSampleRate)
		{
			ST_CORE_ERROR("'{0}' is not a sound the engine can play: it has {1} frames per second, and clips have from {2} to {3}", name, sampleRate, MinSampleRate, MaxSampleRate);
			return nullptr;
		}

		Ref<AudioClip> clip = Ref<AudioClip>(new AudioClip());
		clip->m_Name = name;
		clip->m_Data = Buffer::Copy(data);
		clip->m_ChannelCount = channelCount;
		clip->m_SampleRate = sampleRate;
		clip->m_FrameCount = frameCount;
		return clip;
	}

	float AudioClip::GetDuration() const
	{
		return (float)((double)m_FrameCount / m_SampleRate);
	}

}
