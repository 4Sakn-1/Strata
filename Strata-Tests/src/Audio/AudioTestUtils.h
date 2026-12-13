#pragma once

#include <Strata/Audio/AudioClip.h>
#include <Strata/Audio/AudioEngine.h>
#include <Strata/Core/Base.h>
#include <Strata/Core/Buffer.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace Strata::Tests {

	/// Frames per second of the mix in tests, and of the clips they make unless they say
	/// otherwise.
	inline constexpr uint32_t TestSampleRate = 48000;

	/// The contents of a WAV file of 32-bit float samples, @p channelCount to a frame. The
	/// samples decode to exactly the values they have here.
	std::vector<uint8_t> CreateFloatWav(std::span<const float> samples, uint32_t channelCount = 1, uint32_t sampleRate = TestSampleRate);
	/// The contents of a WAV file of 16-bit samples, @p channelCount to a frame. A sample
	/// decodes to its value divided by 32768.
	std::vector<uint8_t> CreatePcm16Wav(std::span<const int16_t> samples, uint32_t channelCount = 1, uint32_t sampleRate = TestSampleRate);
	/// The contents of an MP3 file of @p mpegFrameCount frames of silence: MPEG-1 Layer III,
	/// mono, 44100 frames of sound per second and 1152 of them to an MPEG frame.
	std::vector<uint8_t> CreateSilentMp3(uint32_t mpegFrameCount);

	/// A clip of float samples (see CreateFloatWav).
	Ref<AudioClip> CreateClip(std::span<const float> samples, uint32_t channelCount = 1, uint32_t sampleRate = TestSampleRate);
	/// A mono clip of @p frameCount frames that all have the value @p value.
	Ref<AudioClip> CreateConstantClip(float value, size_t frameCount, uint32_t sampleRate = TestSampleRate);
	/// A mono clip of @p frameCount frames that rise by @p step: frame i has the value
	/// (i + 1) * step.
	Ref<AudioClip> CreateRampClip(size_t frameCount, float step);

	/// The contents of one of the sounds in the public domain that come with miniaudio: real
	/// files of the formats tests cannot make themselves. Fails the test when it is missing.
	Buffer ReadAudioSample(std::string_view name);

	/// Runs the audio engine without a device while the object lives: what plays is mixed
	/// only when tests mix it. There must not be an audio engine already.
	class ScopedAudioEngine
	{
	public:
		explicit ScopedAudioEngine(uint32_t sampleRate = TestSampleRate);
		/// Runs the audio engine as @p specification says, with a device if it asks for one.
		explicit ScopedAudioEngine(const AudioEngineSpecification& specification);
		~ScopedAudioEngine();

		ScopedAudioEngine(const ScopedAudioEngine&) = delete;
		ScopedAudioEngine& operator=(const ScopedAudioEngine&) = delete;
	};

	/// Frames of a mix, a channel at a time.
	struct StereoFrames
	{
		std::vector<float> Left;
		std::vector<float> Right;
	};

	/// Mixes the next @p frameCount frames of what plays.
	StereoFrames MixFrames(size_t frameCount);

}
