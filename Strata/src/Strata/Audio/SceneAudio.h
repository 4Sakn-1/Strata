#pragma once

#include "Strata/Audio/AudioClip.h"
#include "Strata/Core/Base.h"
#include "Strata/Scene/Entity.h"

#include <cstddef>

namespace Strata {

	class Scene;

	/// The sounds of a running scene: those of its AudioSourceComponents, and one-shots that
	/// games play. Scene::OnRuntimeStart makes one, and Scene::OnUpdateRuntime updates it once
	/// in every frame.
	///
	/// The components are what counts. Every update takes on what changed in them: a source
	/// that is new to the running scene, or whose entity became active again, starts playing
	/// when it plays on start; the source of an entity that is destroyed or deactivated stops
	/// and is forgotten; the others follow their components, and spatial sources are placed
	/// relative to the listener (see AudioListenerComponent). Values in the components that
	/// cannot be used are limited to the constants of Sound, as the components say.
	///
	/// Nothing plays without an audio engine (see AudioEngine), and sources then never play.
	class SceneAudio
	{
	public:
		/// How many one-shots play at once at most. A new one beyond that ends the one that
		/// started first.
		static constexpr size_t MaxOneShots = 64;

		/// Makes the sounds of @p scene, which has to outlive them.
		static Scope<SceneAudio> Create(Scene& scene);
		~SceneAudio();

		SceneAudio(const SceneAudio&) = delete;
		SceneAudio& operator=(const SceneAudio&) = delete;

		/// Takes on what changed in the scene, and forgets the one-shots that have ended.
		void Update();

		/// Holds every sound of the scene where it is, as a game that is paused does, or lets
		/// those go on that the hold paused. Sounds that start while the scene holds them are
		/// held as they start. To the game, a source that the hold paused plays: Pause, Resume,
		/// IsPlaying and IsPaused act as they would without the hold, and a source it pauses
		/// itself stays paused when the hold ends.
		void SetHeld(bool held);
		/// Whether SetHeld holds the sounds of the scene.
		bool IsHeld() const;

		/// The functions below act on the source of an entity with an AudioSourceComponent:
		/// that has to be an entity of the scene. They take on the changes of the entity first,
		/// so that they act on a source that was added in the same frame. The source of an
		/// entity that is not active does not play.
		///
		/// Plays the clip of the source from its start, also when it plays already. A source
		/// without a clip, or with one that cannot be loaded, stays silent.
		void Play(Entity entity);
		/// Holds a source that plays where it is, for Resume to go on from there.
		void Pause(Entity entity);
		/// Goes on with a paused source.
		void Resume(Entity entity);
		/// Stops the source. Play starts it from the beginning again.
		void Stop(Entity entity);
		/// Whether the source plays: not while paused or stopped, nor once a clip that does not
		/// loop has ended.
		bool IsPlaying(Entity entity);
		/// Whether Pause holds the source. A source that only the hold of SetHeld paused is not.
		bool IsPaused(Entity entity);

		/// Plays @p clip once, by itself: it is heard at @p volume wherever the listener is,
		/// and cannot be stopped but by stopping the scene. The volume is between 0 and
		/// Sound::MaxVolume, the pitch between Sound::MinPitch and Sound::MaxPitch.
		void PlayOneShot(const Ref<AudioClip>& clip, float volume = 1.0f, float pitch = 1.0f);

		/// How many sounds the scene holds: one for every source that played since its entity
		/// took part last, and one for every one-shot that has not been forgotten yet.
		size_t GetSoundCount() const;
	private:
		struct Data;

		explicit SceneAudio(Scope<Data> data);
	private:
		Scope<Data> m_Data;
	};

}
