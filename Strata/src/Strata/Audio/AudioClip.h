#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Core/Buffer.h"

#include <cstdint>
#include <span>
#include <string>

namespace Strata {

	/// A sound as a file holds it: the contents of a WAV, FLAC, MP3 or Ogg Vorbis file, which
	/// a Sound decodes as it plays. Clips are assets (AssetManager::Get<AudioClip>), shared by
	/// everything that plays them, and do not change.
	class AudioClip
	{
	public:
		/// The range of frames per second a clip can have: miniaudio's standard rates. Slower
		/// clips could not be played at the lowest pitches on the fastest mixes (see
		/// Sound::SetPitch).
		static constexpr uint32_t MinSampleRate = 8000;
		static constexpr uint32_t MaxSampleRate = 384000;

		/// Makes a clip of the contents of a sound file, which it copies. Returns null and logs
		/// an error when they are not in one of the formats above, or are not a sound the
		/// engine can play. @p name names the clip in messages.
		static Ref<AudioClip> Create(std::span<const uint8_t> data, const std::string& name = "AudioClip");

		AudioClip(const AudioClip&) = delete;
		AudioClip& operator=(const AudioClip&) = delete;

		/// Names the clip in messages: the asset path of a clip that AssetManager loaded.
		const std::string& GetName() const { return m_Name; }
		/// The contents of the file.
		const Buffer& GetData() const { return m_Data; }

		/// How many channels the clip has: 1 for mono, 2 for stereo. Clips with more are
		/// heard from their front left and right channels.
		uint32_t GetChannelCount() const { return m_ChannelCount; }
		/// Frames per second.
		uint32_t GetSampleRate() const { return m_SampleRate; }
		/// How many frames the file says it holds, which is 0 when it does not say.
		uint64_t GetFrameCount() const { return m_FrameCount; }
		/// The length of GetFrameCount frames, in seconds.
		float GetDuration() const;
	private:
		AudioClip() = default;
	private:
		std::string m_Name;
		Buffer m_Data;
		uint32_t m_ChannelCount = 0;
		uint32_t m_SampleRate = 0;
		uint64_t m_FrameCount = 0;
	};

}
