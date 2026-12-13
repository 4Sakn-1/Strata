#pragma once

#include "Strata/Audio/AudioClip.h"
#include "Strata/Core/Base.h"

namespace Strata {

	/// One voice that plays an AudioClip, decoding it as it goes. Its volume, pitch and pan
	/// can change while it plays. SceneAudio plays the sources of running scenes with sounds,
	/// and tools that play clips by themselves can use them directly.
	///
	/// A sound plays through the AudioEngine that runs when it is played. When that engine
	/// shuts down, the sound stops. Everything here belongs to the main thread.
	class Sound
	{
	public:
		/// The loudest a sound can be made: ten times as loud as its clip.
		static constexpr float MaxVolume = 10.0f;
		/// The range of pitches: four octaves either way.
		static constexpr float MinPitch = 1.0f / 16.0f;
		static constexpr float MaxPitch = 16.0f;

		/// Readies @p clip for playing, stopped at its start. The audio engine has to run.
		/// Returns null and logs an error when the clip cannot be decoded.
		static Scope<Sound> Create(const Ref<AudioClip>& clip);
		~Sound();

		Sound(const Sound&) = delete;
		Sound& operator=(const Sound&) = delete;

		/// Plays the clip from its start, also when it plays already. Does nothing while the
		/// audio engine does not run.
		void Play();
		/// Holds a sound that plays where it is, for Resume to go on from there.
		void Pause();
		/// Goes on with a paused sound.
		void Resume();
		/// Stops playing. The next Play starts from the beginning.
		void Stop();

		/// Whether the clip is being played: not before Play, not while paused or stopped, and
		/// not once a clip that does not loop has ended.
		bool IsPlaying() const;
		/// Whether Pause holds the sound.
		bool IsPaused() const;

		/// How loud the sound is: 0 is silent, 1 as loud as its clip. Between 0 and MaxVolume.
		void SetVolume(float volume);
		/// The volume that SetVolume set, 1 for a new sound.
		float GetVolume() const;
		/// How fast the clip is played, which raises or lowers its pitch along: 2 is twice as
		/// fast and an octave higher. Between MinPitch and MaxPitch. miniaudio plays a pitch as
		/// the frames of the clip per frame of the mix, rounded down to thousandths: at the rate
		/// of the mix, the lowest pitch plays at 0.062.
		void SetPitch(float pitch);
		/// The pitch that SetPitch set, 1 for a new sound: as it was given, not as miniaudio rounds it.
		float GetPitch() const;
		/// Where the sound is heard from: -1 is the left only, 0 both sides alike, 1 the right
		/// only. In between, the other side is quieter. Between -1 and 1.
		void SetPan(float pan);
		/// The pan that SetPan set, 0 for a new sound.
		float GetPan() const;
		/// Whether the clip starts over, without a gap, when it ends.
		void SetLooping(bool looping);
		/// Whether the clip starts over when it ends. Off for a new sound.
		bool IsLooping() const;

		/// The clip the sound plays, which it holds on to.
		const Ref<AudioClip>& GetClip() const;
	private:
		struct Data;

		explicit Sound(Scope<Data> data);
	private:
		Scope<Data> m_Data;
	};

}
