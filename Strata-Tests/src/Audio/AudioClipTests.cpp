#include "AudioTestUtils.h"
#include "TestUtils.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Audio/AudioClip.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// What a sound file says about the sound in it, read without miniaudio.
	struct SoundInfo
	{
		uint32_t ChannelCount = 0;
		uint32_t SampleRate = 0;
		uint64_t FrameCount = 0;
	};

	uint64_t ReadLittleEndian(std::span<const uint8_t> bytes)
	{
		uint64_t value = 0;
		for (size_t i = bytes.size(); i > 0; i--)
			value = (value << 8) | bytes[i - 1];

		return value;
	}

	// The STREAMINFO block, which comes first in every FLAC file. After "fLaC", the header of
	// the block and the sizes of blocks and frames, 64 bits hold the sample rate (20 bits),
	// the channels less one (3), the bits per sample less one (5) and the frames (36).
	SoundInfo ReadFlacInfo(std::span<const uint8_t> file)
	{
		REQUIRE(file.size() >= 26);
		REQUIRE(std::memcmp(file.data(), "fLaC", 4) == 0);

		uint64_t bits = 0;
		for (size_t i = 18; i < 26; i++)
			bits = (bits << 8) | file[i];

		SoundInfo info;
		info.SampleRate = (uint32_t)(bits >> 44);
		info.ChannelCount = (uint32_t)((bits >> 41) & 0x7) + 1;
		info.FrameCount = bits & 0xFFFFFFFFFull;
		return info;
	}

	// The pages of an Ogg Vorbis file. The first holds the identification header, with the
	// channels and the sample rate; the position after the last one is the number of frames.
	SoundInfo ReadVorbisInfo(std::span<const uint8_t> file)
	{
		SoundInfo info;
		size_t page = 0;
		while (page < file.size())
		{
			// "OggS", the version, the type, the position (64 bits), the serial number, the
			// sequence number, the checksum and the number of segments: 27 bytes. Then the
			// size of every segment, then the segments.
			REQUIRE(page + 27 <= file.size());
			REQUIRE(std::memcmp(&file[page], "OggS", 4) == 0);

			const size_t segmentCount = file[page + 26];
			const size_t body = page + 27 + segmentCount;
			REQUIRE(body <= file.size());

			size_t bodySize = 0;
			for (size_t i = 0; i < segmentCount; i++)
				bodySize += file[page + 27 + i];

			if (page == 0)
			{
				// 1, "vorbis", the version (32 bits), the channels (8) and the rate (32).
				REQUIRE(body + 16 <= file.size());
				REQUIRE(std::memcmp(&file[body], "\x01vorbis", 7) == 0);
				info.ChannelCount = file[body + 11];
				info.SampleRate = (uint32_t)ReadLittleEndian(file.subspan(body + 12, 4));
			}

			info.FrameCount = ReadLittleEndian(file.subspan(page + 6, 8));
			page = body + bodySize;
		}

		REQUIRE(page == file.size());
		return info;
	}

	// Checks that @p data is refused with one error.
	void CheckRefused(std::span<const uint8_t> data)
	{
		const ScopedErrorCounter errors;
		CHECK(AudioClip::Create(data, "Refused") == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	std::span<const uint8_t> AsBytes(std::string_view text)
	{
		return { (const uint8_t*)text.data(), text.size() };
	}

}

TEST_CASE("Audio clips read WAV files", "[audio][clip]")
{
	SECTION("of float samples")
	{
		const std::vector<float> samples = { 0.5f, -0.25f, 0.125f, 1.0f, -1.0f };
		const std::vector<uint8_t> file = CreateFloatWav(samples);

		const Ref<AudioClip> clip = AudioClip::Create(file, "Beep.wav");
		REQUIRE(clip);
		CHECK(clip->GetName() == "Beep.wav");
		CHECK(clip->GetChannelCount() == 1);
		CHECK(clip->GetSampleRate() == TestSampleRate);
		CHECK(clip->GetFrameCount() == 5);

		// The clip keeps a copy of the file.
		REQUIRE(clip->GetData().Size() == file.size());
		CHECK(std::memcmp(clip->GetData().Data(), file.data(), file.size()) == 0);
	}

	SECTION("of 16-bit samples, in stereo")
	{
		const std::vector<int16_t> samples(2 * 11025, -1234);
		const Ref<AudioClip> clip = AudioClip::Create(CreatePcm16Wav(samples, 2, 22050));
		REQUIRE(clip);
		CHECK(clip->GetName() == "AudioClip");
		CHECK(clip->GetChannelCount() == 2);
		CHECK(clip->GetSampleRate() == 22050);
		CHECK(clip->GetFrameCount() == 11025);
		CHECK(clip->GetDuration() == 0.5f);
	}

	SECTION("without frames")
	{
		const Ref<AudioClip> clip = AudioClip::Create(CreateFloatWav({}));
		REQUIRE(clip);
		CHECK(clip->GetFrameCount() == 0);
		CHECK(clip->GetDuration() == 0.0f);
	}

	SECTION("at the lowest and the highest sample rate")
	{
		const std::vector<float> samples(AudioClip::MinSampleRate / 2, 0.25f);

		const Ref<AudioClip> slow = AudioClip::Create(CreateFloatWav(samples, 1, AudioClip::MinSampleRate));
		REQUIRE(slow);
		CHECK(slow->GetSampleRate() == AudioClip::MinSampleRate);
		CHECK(slow->GetDuration() == 0.5f);

		const Ref<AudioClip> fast = AudioClip::Create(CreateFloatWav(samples, 1, AudioClip::MaxSampleRate));
		REQUIRE(fast);
		CHECK(fast->GetSampleRate() == AudioClip::MaxSampleRate);
	}
}

TEST_CASE("Audio clips read MP3, FLAC and Ogg Vorbis files", "[audio][clip]")
{
	SECTION("MP3")
	{
		const Ref<AudioClip> clip = AudioClip::Create(CreateSilentMp3(20), "Silence.mp3");
		REQUIRE(clip);
		CHECK(clip->GetChannelCount() == 1);
		CHECK(clip->GetSampleRate() == 44100);
		CHECK(clip->GetFrameCount() == 20 * 1152);
	}

	SECTION("FLAC")
	{
		const Buffer file = ReadAudioSample("16-44100-stereo.flac");
		const SoundInfo info = ReadFlacInfo(file.AsSpan());
		CHECK(info.ChannelCount == 2);
		CHECK(info.SampleRate == 44100);

		const Ref<AudioClip> clip = AudioClip::Create(file.AsSpan(), "Sample.flac");
		REQUIRE(clip);
		CHECK(clip->GetChannelCount() == info.ChannelCount);
		CHECK(clip->GetSampleRate() == info.SampleRate);
		CHECK(clip->GetFrameCount() == info.FrameCount);
		CHECK(clip->GetFrameCount() > 0);
	}

	SECTION("Ogg Vorbis")
	{
		const Buffer file = ReadAudioSample("48000-stereo.ogg");
		const SoundInfo info = ReadVorbisInfo(file.AsSpan());
		CHECK(info.ChannelCount == 2);
		CHECK(info.SampleRate == 48000);

		const Ref<AudioClip> clip = AudioClip::Create(file.AsSpan(), "Sample.ogg");
		REQUIRE(clip);
		CHECK(clip->GetChannelCount() == info.ChannelCount);
		CHECK(clip->GetSampleRate() == info.SampleRate);
		CHECK(clip->GetFrameCount() == info.FrameCount);
		CHECK(clip->GetFrameCount() > 0);
	}
}

TEST_CASE("Audio clips refuse what is not a sound they can play", "[audio][clip]")
{
	const std::vector<float> samples = { 0.5f, 0.25f };

	SECTION("nothing")
	{
		CheckRefused({});
	}

	SECTION("text")
	{
		CheckRefused(AsBytes("RIFF? This is a list of sounds, not a sound."));
	}

	SECTION("a file that breaks off in its header")
	{
		const std::vector<uint8_t> file = CreateFloatWav(samples);
		CheckRefused(std::span(file).first(20));
	}

	SECTION("a format that is not supported")
	{
		// Ogg, like Vorbis files, but with Opus inside.
		const Buffer file = ReadAudioSample("48000-stereo.opus");
		CheckRefused(file.AsSpan());
	}

	SECTION("a sound without channels")
	{
		CheckRefused(CreateFloatWav(samples, 0));
	}

	SECTION("sample rates out of range")
	{
		CheckRefused(CreateFloatWav(samples, 1, 0));
		CheckRefused(CreateFloatWav(samples, 1, AudioClip::MinSampleRate - 1));
		CheckRefused(CreateFloatWav(samples, 1, AudioClip::MaxSampleRate + 1));
	}
}

TEST_CASE("Audio clips are assets", "[audio][clip][asset]")
{
	const ScopedAssetDirectory assets("AudioClipAssets");
	const std::vector<float> samples = { 0.5f, 0.25f, 0.125f };
	assets.WriteFile("Audio/Beep.wav", CreateFloatWav(samples));
	assets.WriteFile("Audio/Notes.txt", "A list of sounds, not a sound");

	const Ref<AudioClip> clip = AssetManager::Get<AudioClip>("Audio/Beep.wav");
	REQUIRE(clip);
	CHECK(clip->GetName() == "Audio/Beep.wav");
	CHECK(clip->GetFrameCount() == 3);
	CHECK(AssetManager::Get<AudioClip>("audio/BEEP.wav") == clip);

	const ScopedErrorCounter errors;
	CHECK(AssetManager::Get<AudioClip>("Audio/Notes.txt") == nullptr);
	CHECK(AssetManager::Get<AudioClip>("Audio/Missing.wav") == nullptr);
	CHECK(errors.GetErrorCount() == 2);

	// What could not be loaded is not tried again.
	CHECK(AssetManager::Get<AudioClip>("Audio/Notes.txt") == nullptr);
	CHECK(errors.GetErrorCount() == 2);
}
