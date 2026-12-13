#include "AudioTestUtils.h"
#include "TestUtils.h"

#include <Strata/Audio/AudioEngine.h>
#include <Strata/Audio/Sound.h>

#include <catch2/catch_test_macros.hpp>

#include <limits>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

// miniaudio's resampler, which every sound goes through, puts each frame of a clip out one
// frame late: the first frame of a sound is silent.

namespace {

	constexpr float c_NotANumber = std::numeric_limits<float>::quiet_NaN();
	constexpr float c_Infinity = std::numeric_limits<float>::infinity();

}

TEST_CASE("The audio engine mixes without a device", "[audio][engine]")
{
	REQUIRE_FALSE(AudioEngine::IsInitialized());
	CHECK_FALSE(AudioEngine::HasDevice());

	ScopedAudioEngine engine(44100);
	CHECK(AudioEngine::IsInitialized());
	CHECK_FALSE(AudioEngine::HasDevice());
	CHECK(AudioEngine::GetSampleRate() == 44100);
	CHECK(AudioEngine::GetVolume() == 1.0f);

	// Silence, while nothing plays.
	const StereoFrames frames = MixFrames(300);
	CHECK(frames.Left == std::vector<float>(300, 0.0f));
	CHECK(frames.Right == std::vector<float>(300, 0.0f));

	AudioEngine::Shutdown();
	CHECK_FALSE(AudioEngine::IsInitialized());
	CHECK_FALSE(AudioEngine::HasDevice());

	// Shutting down an engine that does not run does nothing.
	AudioEngine::Shutdown();
	CHECK_FALSE(AudioEngine::IsInitialized());
}

TEST_CASE("The audio engine plays through a device", "[audio][engine][device]")
{
	// miniaudio falls back to a device that plays nowhere when a system has none, so there
	// practically always is one. Without, the engine says so and mixes without one.
	const ScopedWarningCounter warnings;
	const AudioEngineSpecification specification;
	REQUIRE(specification.UseDevice);
	const ScopedAudioEngine engine(specification);

	if (AudioEngine::HasDevice())
	{
		CHECK(warnings.GetWarningCount() == 0);
		CHECK(AudioEngine::GetSampleRate() > 0);

		// The device takes the mix; what it plays cannot be had, nor moved on.
		std::vector<float> samples(8);
		CHECK_THROWS_AS(AudioEngine::Mix(samples), AssertionException);
		CHECK_NOTHROW(AudioEngine::Advance(0.25f));

		// A sound of silence, which plays while nobody listens.
		const Scope<Sound> sound = Sound::Create(CreateConstantClip(0.0f, TestSampleRate));
		REQUIRE(sound);
		sound->Play();
		CHECK(sound->IsPlaying());
	}
	else
	{
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(AudioEngine::GetSampleRate() == specification.SampleRate);
	}
}

TEST_CASE("The audio engine starts once, at a sample rate it can mix at", "[audio][engine]")
{
	SECTION("not while it runs")
	{
		const ScopedAudioEngine engine;
		CHECK_THROWS_AS(AudioEngine::Init(), AssertionException);
		CHECK(AudioEngine::GetSampleRate() == TestSampleRate);
	}

	SECTION("not at a rate out of range")
	{
		AudioEngineSpecification specification;
		specification.UseDevice = false;

		for (const uint32_t sampleRate : { 0u, AudioEngine::MinSampleRate - 1, AudioEngine::MaxSampleRate + 1 })
		{
			specification.SampleRate = sampleRate;
			CHECK_THROWS_AS(AudioEngine::Init(specification), AssertionException);
			CHECK_FALSE(AudioEngine::IsInitialized());
		}
	}

	SECTION("at the lowest and the highest rate")
	{
		for (const uint32_t sampleRate : { AudioEngine::MinSampleRate, AudioEngine::MaxSampleRate })
		{
			const ScopedAudioEngine engine(sampleRate);
			CHECK(AudioEngine::GetSampleRate() == sampleRate);
			CHECK(MixFrames(4).Left == std::vector<float>(4, 0.0f));
		}
	}
}

TEST_CASE("The functions of the audio engine need it to run", "[audio][engine]")
{
	REQUIRE_FALSE(AudioEngine::IsInitialized());

	std::vector<float> samples(8);
	CHECK_THROWS_AS(AudioEngine::GetSampleRate(), AssertionException);
	CHECK_THROWS_AS(AudioEngine::SetVolume(0.5f), AssertionException);
	CHECK_THROWS_AS(AudioEngine::GetVolume(), AssertionException);
	CHECK_THROWS_AS(AudioEngine::Advance(0.25f), AssertionException);
	CHECK_THROWS_AS(AudioEngine::Mix(samples), AssertionException);
	CHECK_THROWS_AS(Sound::Create(CreateConstantClip(0.5f, 4)), AssertionException);
	CHECK_FALSE(AudioEngine::HasDevice());
}

TEST_CASE("The volume of the audio engine scales everything that plays", "[audio][engine]")
{
	const ScopedAudioEngine engine;
	const Scope<Sound> first = Sound::Create(CreateConstantClip(0.5f, 100));
	const Scope<Sound> second = Sound::Create(CreateConstantClip(0.0625f, 100));
	REQUIRE(first);
	REQUIRE(second);

	AudioEngine::SetVolume(0.5f);
	CHECK(AudioEngine::GetVolume() == 0.5f);
	first->Play();
	second->Play();
	CHECK(MixFrames(3).Left == std::vector<float>{ 0.0f, 0.28125f, 0.28125f });

	AudioEngine::SetVolume(0.0f);
	CHECK(MixFrames(2).Right == std::vector<float>{ 0.0f, 0.0f });

	AudioEngine::SetVolume(Sound::MaxVolume);
	CHECK(MixFrames(2).Right == std::vector<float>{ 5.625f, 5.625f });

	// Volumes out of range change nothing.
	CHECK_THROWS_AS(AudioEngine::SetVolume(-0.5f), AssertionException);
	CHECK_THROWS_AS(AudioEngine::SetVolume(Sound::MaxVolume + 0.5f), AssertionException);
	CHECK_THROWS_AS(AudioEngine::SetVolume(c_Infinity), AssertionException);
	CHECK_THROWS_AS(AudioEngine::SetVolume(c_NotANumber), AssertionException);
	CHECK(AudioEngine::GetVolume() == Sound::MaxVolume);
}

TEST_CASE("Advancing the audio engine moves what plays on by the time", "[audio][engine]")
{
	// 2^15 frames per second, which makes a second divided by a power of two whole frames,
	// or half of one.
	constexpr uint32_t sampleRate = 32768;
	const ScopedAudioEngine engine(sampleRate);

	std::vector<float> samples;
	for (size_t i = 0; i < 4096; i++)
		samples.push_back((float)(i + 1) / 4096.0f);

	const Scope<Sound> sound = Sound::Create(CreateClip(samples, 1, sampleRate));
	REQUIRE(sound);
	sound->Play();

	// A 64th of a second is 512 frames, the first of which is the silent one.
	AudioEngine::Advance(1.0f / 64.0f);
	CHECK(MixFrames(2).Left == std::vector<float>{ samples[511], samples[512] });

	// Half a frame is carried over to the next time.
	AudioEngine::Advance(1.0f / 65536.0f);
	CHECK(MixFrames(1).Left == std::vector<float>{ samples[513] });
	AudioEngine::Advance(1.0f / 65536.0f);
	CHECK(MixFrames(1).Left == std::vector<float>{ samples[515] });

	AudioEngine::Advance(0.0f);
	CHECK(MixFrames(1).Left == std::vector<float>{ samples[516] });

	// The time has to be one that can pass.
	CHECK_THROWS_AS(AudioEngine::Advance(-1.0f / 64.0f), AssertionException);
	CHECK_THROWS_AS(AudioEngine::Advance(c_Infinity), AssertionException);
	CHECK_THROWS_AS(AudioEngine::Advance(c_NotANumber), AssertionException);
	CHECK(MixFrames(1).Left == std::vector<float>{ samples[517] });

	// A second takes the sound past its end, which is far less.
	CHECK(sound->IsPlaying());
	AudioEngine::Advance(1.0f);
	CHECK_FALSE(sound->IsPlaying());
	CHECK(MixFrames(2).Left == std::vector<float>{ 0.0f, 0.0f });
}

TEST_CASE("Mixes are made of whole frames", "[audio][engine]")
{
	const ScopedAudioEngine engine;

	std::vector<float> samples(3, 1.0f);
	CHECK_THROWS_AS(AudioEngine::Mix(samples), AssertionException);
	CHECK_NOTHROW(AudioEngine::Mix({}));
}

TEST_CASE("Sounds stop when the audio engine shuts down, and play through the next one", "[audio][engine][sound]")
{
	Scope<Sound> sound;
	{
		const ScopedAudioEngine engine;
		sound = Sound::Create(CreateConstantClip(0.5f, 1000));
		REQUIRE(sound);
		sound->SetVolume(0.5f);
		sound->Play();
		CHECK(sound->IsPlaying());
		CHECK(MixFrames(2).Left == std::vector<float>{ 0.0f, 0.25f });

		sound->Pause();
		CHECK(sound->IsPaused());
	}

	// Without an engine, there is nothing to play through.
	CHECK_FALSE(sound->IsPlaying());
	CHECK_FALSE(sound->IsPaused());
	sound->Resume();
	sound->Play();
	CHECK_FALSE(sound->IsPlaying());

	const ScopedAudioEngine engine;
	CHECK_FALSE(sound->IsPlaying());
	sound->Resume();
	CHECK(MixFrames(2).Left == std::vector<float>{ 0.0f, 0.0f });

	// Played again, the sound starts over in the engine that runs, as it was set up.
	sound->Play();
	CHECK(sound->IsPlaying());
	CHECK(MixFrames(3).Left == std::vector<float>{ 0.0f, 0.25f, 0.25f });

	sound.reset();
	CHECK(MixFrames(2).Left == std::vector<float>{ 0.0f, 0.0f });
}
