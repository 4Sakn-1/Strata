#include "AudioTestUtils.h"
#include "TestUtils.h"

#include <Strata/Audio/AudioClip.h>
#include <Strata/Audio/AudioEngine.h>
#include <Strata/Audio/Sound.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

// miniaudio's resampler, which every sound goes through whatever its pitch, puts each frame
// of a clip out one frame late, and holds back the last frame of a clip that does not loop:
// a clip of the frames a, b, c plays as 0, a, b.

namespace {

	constexpr float c_NotANumber = std::numeric_limits<float>::quiet_NaN();

	using Samples = std::vector<float>;

	// The frames 0.125, 0.25, ..., 1.
	const Samples c_Ramp = { 0.125f, 0.25f, 0.375f, 0.5f, 0.625f, 0.75f, 0.875f, 1.0f };

	Scope<Sound> CreateSound(const Ref<AudioClip>& clip)
	{
		Scope<Sound> sound = Sound::Create(clip);
		REQUIRE(sound);
		return sound;
	}

}

TEST_CASE("Sounds play their clips frame by frame", "[audio][sound]")
{
	const ScopedAudioEngine engine;

	SECTION("mono on both sides")
	{
		const Scope<Sound> sound = CreateSound(CreateClip(Samples{ 0.5f, -0.25f, 0.125f, 1.0f }));
		CHECK(sound->GetClip()->GetFrameCount() == 4);
		CHECK_FALSE(sound->IsPlaying());
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

		sound->Play();
		CHECK(sound->IsPlaying());
		const StereoFrames frames = MixFrames(6);
		CHECK(frames.Left == Samples{ 0.0f, 0.5f, -0.25f, 0.125f, 0.0f, 0.0f });
		CHECK(frames.Right == frames.Left);
		CHECK_FALSE(sound->IsPlaying());
	}

	SECTION("stereo a side each")
	{
		const Scope<Sound> sound = CreateSound(CreateClip(Samples{ 0.5f, -0.5f, 0.25f, 0.75f, 1.0f, 1.0f }, 2));
		sound->Play();
		const StereoFrames frames = MixFrames(4);
		CHECK(frames.Left == Samples{ 0.0f, 0.5f, 0.25f, 0.0f });
		CHECK(frames.Right == Samples{ 0.0f, -0.5f, 0.75f, 0.0f });
	}

	SECTION("at another sample rate")
	{
		// At half the rate of the mix, every frame of the clip lasts two frames of the mix,
		// and the resampler goes in a straight line from one to the next.
		const Scope<Sound> sound = CreateSound(CreateConstantClip(0.5f, 4, TestSampleRate / 2));
		sound->Play();
		CHECK(MixFrames(10).Left == Samples{ 0.0f, 0.25f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.0f });
	}

	SECTION("together with others")
	{
		const Scope<Sound> first = CreateSound(CreateConstantClip(0.5f, 10));
		const Scope<Sound> second = CreateSound(CreateConstantClip(-0.125f, 10));
		first->Play();
		second->Play();
		CHECK(MixFrames(3).Left == Samples{ 0.0f, 0.375f, 0.375f });

		second->Stop();
		CHECK(MixFrames(2).Left == Samples{ 0.5f, 0.5f });
	}

	SECTION("of a clip without frames")
	{
		const Scope<Sound> sound = CreateSound(AudioClip::Create(CreateFloatWav({})));
		sound->Play();
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });
		CHECK_FALSE(sound->IsPlaying());
	}

	SECTION("of an MP3 file")
	{
		// 4 MPEG frames of silence, 4608 frames at 44100 Hz: about 5016 at the rate of the mix.
		const Scope<Sound> sound = CreateSound(AudioClip::Create(CreateSilentMp3(4)));
		sound->Play();
		CHECK(MixFrames(4800).Left == Samples(4800, 0.0f));
		CHECK(sound->IsPlaying());
		CHECK(MixFrames(400).Left == Samples(400, 0.0f));
		CHECK_FALSE(sound->IsPlaying());
	}

	SECTION("of a FLAC file")
	{
		const Buffer file = ReadAudioSample("16-44100-stereo.flac");
		const Scope<Sound> sound = CreateSound(AudioClip::Create(file.AsSpan()));
		sound->Play();

		// A second of it is heard, and no more than full scale: the file has 16-bit samples
		// and the resampler goes in straight lines between them.
		const StereoFrames frames = MixFrames(TestSampleRate);
		float loudest = 0.0f;
		bool finite = true;
		for (const Samples* channel : { &frames.Left, &frames.Right })
		{
			for (const float sample : *channel)
			{
				finite = finite && std::isfinite(sample);
				loudest = std::max(loudest, std::abs(sample));
			}
		}

		CHECK(finite);
		CHECK(loudest > 0.0f);
		CHECK(loudest <= 1.0f);
		CHECK(sound->IsPlaying());
	}
}

TEST_CASE("Sounds have a volume, a pan and a pitch", "[audio][sound]")
{
	const ScopedAudioEngine engine;
	const Samples samples = { 0.5f, -0.25f, 0.125f, 1.0f };
	const Scope<Sound> sound = CreateSound(CreateClip(samples));
	CHECK(sound->GetVolume() == 1.0f);
	CHECK(sound->GetPitch() == 1.0f);
	CHECK(sound->GetPan() == 0.0f);

	SECTION("a lower volume")
	{
		sound->SetVolume(0.5f);
		CHECK(sound->GetVolume() == 0.5f);
		sound->Play();
		CHECK(MixFrames(4).Left == Samples{ 0.0f, 0.25f, -0.125f, 0.0625f });
	}

	SECTION("no volume at all")
	{
		sound->SetVolume(0.0f);
		sound->Play();
		CHECK(MixFrames(3).Right == Samples{ 0.0f, 0.0f, 0.0f });
		CHECK(sound->IsPlaying());
	}

	SECTION("the highest volume")
	{
		sound->SetVolume(Sound::MaxVolume);
		sound->Play();
		CHECK(MixFrames(3).Left == Samples{ 0.0f, 5.0f, -2.5f });
	}

	SECTION("panned to the right")
	{
		// The other side gets quieter: half of the way to the right, half as loud.
		sound->SetPan(0.5f);
		CHECK(sound->GetPan() == 0.5f);
		sound->Play();
		const StereoFrames frames = MixFrames(3);
		CHECK(frames.Left == Samples{ 0.0f, 0.25f, -0.125f });
		CHECK(frames.Right == Samples{ 0.0f, 0.5f, -0.25f });
	}

	SECTION("panned to the left")
	{
		sound->SetPan(-0.75f);
		sound->Play();
		const StereoFrames frames = MixFrames(3);
		CHECK(frames.Left == Samples{ 0.0f, 0.5f, -0.25f });
		CHECK(frames.Right == Samples{ 0.0f, 0.125f, -0.0625f });
	}

	SECTION("panned all the way")
	{
		sound->SetPan(1.0f);
		sound->Play();
		const StereoFrames frames = MixFrames(3);
		CHECK(frames.Left == Samples{ 0.0f, 0.0f, 0.0f });
		CHECK(frames.Right == Samples{ 0.0f, 0.5f, -0.25f });
	}

	SECTION("a higher pitch")
	{
		// Twice as fast: every other frame, and half as many.
		const Scope<Sound> ramp = CreateSound(CreateClip(c_Ramp));
		ramp->SetPitch(2.0f);
		CHECK(ramp->GetPitch() == 2.0f);
		ramp->Play();
		CHECK(MixFrames(6).Left == Samples{ 0.0f, 0.25f, 0.5f, 0.75f, 0.0f, 0.0f });
	}

	SECTION("a lower pitch")
	{
		// Half as fast: every frame lasts two, with the middle in between.
		const Scope<Sound> slow = CreateSound(CreateClip(Samples{ 0.5f, 1.0f, 0.5f }));
		slow->SetPitch(0.5f);
		slow->Play();
		CHECK(MixFrames(8).Left == Samples{ 0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 0.75f, 0.0f, 0.0f });
	}

	SECTION("the lowest pitch")
	{
		// 16 times as slow, which miniaudio rounds down to 62 thousandths of a frame of the
		// clip per frame of the mix: the first frame of the clip is reached in steps of 31/500.
		const Scope<Sound> slow = CreateSound(CreateConstantClip(1.0f, 4));
		slow->SetPitch(Sound::MinPitch);
		slow->Play();
		CHECK(MixFrames(3).Left == Samples{ 0.0f, 31.0f / 500.0f, 62.0f / 500.0f });
	}

	SECTION("changes while it plays")
	{
		const Scope<Sound> steady = CreateSound(CreateConstantClip(0.5f, 100));
		steady->Play();
		CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.5f });

		steady->SetVolume(0.5f);
		CHECK(MixFrames(2).Left == Samples{ 0.25f, 0.25f });

		steady->SetPan(1.0f);
		const StereoFrames frames = MixFrames(2);
		CHECK(frames.Left == Samples{ 0.0f, 0.0f });
		CHECK(frames.Right == Samples{ 0.25f, 0.25f });
	}

	SECTION("only within their ranges")
	{
		sound->SetVolume(Sound::MaxVolume);
		sound->SetPitch(Sound::MinPitch);
		sound->SetPan(-1.0f);
		CHECK(sound->GetVolume() == Sound::MaxVolume);
		CHECK(sound->GetPitch() == Sound::MinPitch);
		CHECK(sound->GetPan() == -1.0f);

		CHECK_THROWS_AS(sound->SetVolume(-0.125f), AssertionException);
		CHECK_THROWS_AS(sound->SetVolume(Sound::MaxVolume + 0.5f), AssertionException);
		CHECK_THROWS_AS(sound->SetVolume(c_NotANumber), AssertionException);
		CHECK_THROWS_AS(sound->SetPitch(0.0f), AssertionException);
		CHECK_THROWS_AS(sound->SetPitch(-1.0f), AssertionException);
		CHECK_THROWS_AS(sound->SetPitch(Sound::MinPitch / 2.0f), AssertionException);
		CHECK_THROWS_AS(sound->SetPitch(Sound::MaxPitch * 2.0f), AssertionException);
		CHECK_THROWS_AS(sound->SetPitch(c_NotANumber), AssertionException);
		CHECK_THROWS_AS(sound->SetPan(-1.5f), AssertionException);
		CHECK_THROWS_AS(sound->SetPan(1.0625f), AssertionException);
		CHECK_THROWS_AS(sound->SetPan(c_NotANumber), AssertionException);

		CHECK(sound->GetVolume() == Sound::MaxVolume);
		CHECK(sound->GetPitch() == Sound::MinPitch);
		CHECK(sound->GetPan() == -1.0f);

		sound->SetPitch(Sound::MaxPitch);
		sound->SetPan(1.0f);
		CHECK(sound->GetPitch() == Sound::MaxPitch);
		CHECK(sound->GetPan() == 1.0f);
	}
}

TEST_CASE("Sounds play at the lowest pitch whatever the rates of their clips and the mix", "[audio][sound]")
{
	// The slowest a clip can play is at the lowest pitch, at the lowest rate of a clip, in a
	// mix at the highest rate: 8000 / 384000 / 16 = 1/768 of a frame of the clip per frame of
	// the mix. miniaudio rounds that down to 1/1000, the slowest it plays. Were it slower, it
	// would round down to nothing, and leave the sound at the speed it had.
	const ScopedAudioEngine engine(AudioEngine::MaxSampleRate);
	const Scope<Sound> sound = CreateSound(CreateConstantClip(1.0f, 4, AudioClip::MinSampleRate));
	sound->SetPitch(Sound::MinPitch);
	sound->Play();
	CHECK(MixFrames(3).Left == Samples{ 0.0f, 1.0f / 1000.0f, 2.0f / 1000.0f });
}

TEST_CASE("Sounds play, pause, resume and stop", "[audio][sound]")
{
	const ScopedAudioEngine engine;
	const Scope<Sound> sound = CreateSound(CreateClip(c_Ramp));

	sound->Play();
	CHECK(sound->IsPlaying());
	CHECK_FALSE(sound->IsPaused());
	CHECK(MixFrames(3).Left == Samples{ 0.0f, 0.125f, 0.25f });

	sound->Pause();
	CHECK(sound->IsPaused());
	CHECK_FALSE(sound->IsPlaying());
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

	// Pausing again changes nothing; resuming goes on where the sound was.
	sound->Pause();
	sound->Resume();
	CHECK(sound->IsPlaying());
	CHECK_FALSE(sound->IsPaused());
	CHECK(MixFrames(3).Left == Samples{ 0.375f, 0.5f, 0.625f });

	sound->Stop();
	CHECK_FALSE(sound->IsPlaying());
	CHECK_FALSE(sound->IsPaused());
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });

	// A stopped sound is not paused, and starts over when it plays.
	sound->Resume();
	CHECK_FALSE(sound->IsPlaying());
	sound->Play();
	CHECK(MixFrames(3).Left == Samples{ 0.0f, 0.125f, 0.25f });

	// So does one that plays, and one that is paused.
	sound->Play();
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.125f });
	sound->Pause();
	sound->Play();
	CHECK_FALSE(sound->IsPaused());
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.125f });

	// To the end, which a paused sound does not get to.
	CHECK(MixFrames(8).Left == Samples{ 0.25f, 0.375f, 0.5f, 0.625f, 0.75f, 0.875f, 0.0f, 0.0f });
	CHECK_FALSE(sound->IsPlaying());
	sound->Pause();
	CHECK_FALSE(sound->IsPaused());

	// A sound that has ended starts over too.
	sound->Play();
	CHECK(MixFrames(3).Left == Samples{ 0.0f, 0.125f, 0.25f });
}

TEST_CASE("Sounds that loop start over without a gap", "[audio][sound]")
{
	const ScopedAudioEngine engine;
	const Scope<Sound> sound = CreateSound(CreateClip(Samples{ 0.25f, 0.5f, 0.75f }));
	CHECK_FALSE(sound->IsLooping());

	sound->SetLooping(true);
	CHECK(sound->IsLooping());
	sound->Play();
	CHECK(MixFrames(8).Left == Samples{ 0.0f, 0.25f, 0.5f, 0.75f, 0.25f, 0.5f, 0.75f, 0.25f });
	CHECK(MixFrames(4096).Left.back() != 0.0f);
	CHECK(sound->IsPlaying());

	// Once it does not loop, the sound ends: after what miniaudio has read ahead of the mix,
	// at most 512 frames.
	sound->SetLooping(false);
	CHECK_FALSE(sound->IsLooping());
	MixFrames(1024);
	CHECK_FALSE(sound->IsPlaying());
	CHECK(MixFrames(2).Left == Samples{ 0.0f, 0.0f });
}

TEST_CASE("Sounds keep their settings when they start over", "[audio][sound]")
{
	const ScopedAudioEngine engine;
	const Scope<Sound> sound = CreateSound(CreateClip(c_Ramp));
	sound->SetVolume(0.5f);
	sound->SetPan(0.5f);
	sound->SetPitch(2.0f);
	sound->SetLooping(true);

	// Twice as fast, at half the volume and quieter on the left, and around again.
	const Samples right = { 0.0f, 0.125f, 0.25f, 0.375f, 0.5f, 0.125f };
	const Samples left = { 0.0f, 0.0625f, 0.125f, 0.1875f, 0.25f, 0.0625f };
	for (int round = 0; round < 2; round++)
	{
		sound->Play();
		const StereoFrames frames = MixFrames(6);
		CHECK(frames.Left == left);
		CHECK(frames.Right == right);
	}
}

TEST_CASE("Sounds need a clip", "[audio][sound]")
{
	const ScopedAudioEngine engine;
	CHECK_THROWS_AS(Sound::Create(nullptr), AssertionException);
}
