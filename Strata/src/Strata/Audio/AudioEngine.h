#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Core/Timestep.h"

#include <cstdint>
#include <span>

namespace Strata {

	/// How AudioEngine::Init sets up audio.
	struct AudioEngineSpecification
	{
		/// Play through the default audio device of the system. Without a device, sounds are
		/// mixed in silence as far as AudioEngine::Advance and AudioEngine::Mix take them,
		/// which makes runs that are timed by their frames repeatable: tests, headless tools
		/// and recordings.
		bool UseDevice = true;
		/// Frames per second of the mix without a device, between AudioEngine::MinSampleRate
		/// and AudioEngine::MaxSampleRate. With a device, the device decides.
		uint32_t SampleRate = 48000;
	};

	/// Mixes the sounds that play (see Sound) and hands the mix to the audio device of the
	/// system. The application starts it and shuts it down; without it, nothing plays.
	///
	/// The mix is stereo. With a device it is made on a thread of the device; everything here
	/// belongs to the main thread. The functions other than Init, Shutdown, IsInitialized and
	/// HasDevice are for while the engine runs: calling them otherwise is a mistake of the
	/// caller.
	class AudioEngine
	{
	public:
		/// Channels of the mix: left, then right.
		static constexpr uint32_t ChannelCount = 2;
		/// The range of frames per second a mix without a device can have.
		static constexpr uint32_t MinSampleRate = 8000;
		static constexpr uint32_t MaxSampleRate = 384000;

		/// Starts audio. A device that cannot be opened is reported with a warning, and the
		/// engine then mixes without one. Starting it while it runs, and a sample rate out of
		/// range, are mistakes of the caller. Returns false and logs an error when the engine
		/// cannot be made at all.
		static bool Init(const AudioEngineSpecification& specification = {});
		/// Stops audio and closes the device. Sounds that still exist stop, and play through
		/// the engine that runs when they are played again; what they need of this one goes
		/// when they do. Does nothing when the engine does not run.
		static void Shutdown();
		/// Whether the engine runs: from an Init that succeeded to Shutdown.
		static bool IsInitialized();

		/// Whether the mix goes to a device. False while the engine does not run.
		static bool HasDevice();
		/// Frames per second of the mix.
		static uint32_t GetSampleRate();

		/// The volume of everything that plays: 0 is silent, 1 leaves the sounds as they are.
		/// Between 0 and Sound::MaxVolume.
		static void SetVolume(float volume);
		/// The volume that SetVolume set, 1 whenever the engine starts.
		static float GetVolume();

		/// Without a device: mixes as much as @p timestep takes and drops it, so that sounds
		/// go on as a device would play them. What is left of a frame is carried over to the
		/// next call. The time has to be finite and not negative. Does nothing with a device.
		static void Advance(Timestep timestep);
		/// Without a device: mixes the frames that come next into @p output, ChannelCount
		/// samples to a frame. Its size has to be a multiple of ChannelCount. The mix of a
		/// device cannot be taken: calling this with one is a mistake of the caller.
		static void Mix(std::span<float> output);
	private:
		// The miniaudio engine, or null while the engine does not run. Every sound holds on to
		// the one it plays through, so that it lasts as long as they do.
		static const Ref<void>& GetNativeEngine();

		friend class Sound;
	};

}
