#include "stpch.h"
#include "Strata/Audio/SceneAudio.h"

#include "Strata/Audio/AudioEngine.h"
#include "Strata/Audio/Sound.h"
#include "Strata/Scene/Components.h"
#include "Strata/Scene/Scene.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <vector>

namespace Strata {

	namespace {

		// @p value within @p minimum and @p maximum, and @p fallback when it is not a number.
		float Limit(float value, float minimum, float maximum, float fallback)
		{
			return std::isnan(value) ? fallback : std::clamp(value, minimum, maximum);
		}

		float LimitVolume(float volume)
		{
			return Limit(volume, 0.0f, Sound::MaxVolume, 0.0f);
		}

		float LimitPitch(float pitch)
		{
			return Limit(pitch, Sound::MinPitch, Sound::MaxPitch, 1.0f);
		}

		float LimitDistance(float distance)
		{
			return Limit(distance, 0.0f, std::numeric_limits<float>::infinity(), 0.0f);
		}

		// Where the spatial sources of the scene are heard from.
		struct Listener
		{
			glm::vec2 Position = { 0.0f, 0.0f };
			// The direction of the listener's right: the X axis of its entity.
			glm::vec2 Right = { 1.0f, 0.0f };
			float PanDistance = AudioListenerComponent().PanDistance;
		};

		// How loud a spatial source is heard, and from where.
		struct Placement
		{
			float Gain = 1.0f;
			float Pan = 0.0f;
		};

		Placement Place(const glm::vec2& position, const AudioSourceComponent& source, const Listener& listener)
		{
			const glm::vec2 offset = position - listener.Position;
			const float distance = glm::length(offset);
			// A source whose distance cannot be worked out is not heard.
			if (!std::isfinite(distance))
				return { 0.0f, 0.0f };

			const float minDistance = LimitDistance(source.MinDistance);
			const float maxDistance = LimitDistance(source.MaxDistance);

			Placement placement;
			if (distance <= minDistance)
				placement.Gain = 1.0f;
			else if (distance >= maxDistance)
				placement.Gain = 0.0f;
			else
				placement.Gain = 1.0f - (distance - minDistance) / (maxDistance - minDistance);

			const float side = glm::dot(offset, listener.Right);
			if (listener.PanDistance > 0.0f)
				placement.Pan = std::clamp(side / listener.PanDistance, -1.0f, 1.0f);
			else
				placement.Pan = side > 0.0f ? 1.0f : (side < 0.0f ? -1.0f : 0.0f);

			return placement;
		}

	}

	struct SceneAudio::Data
	{
		// The source of an entity that takes part in the running scene.
		struct Source
		{
			// Made when the source first plays.
			Scope<Sound> Voice;
			// The clip of the component as the source last saw it. The file is loaded when
			// the source plays: clips of sources that never do are not.
			AssetRef<AudioClip> Clip;
			// The update the source was last seen in.
			uint64_t Seen = 0;
			// Whether the hold of the scene paused the voice, which goes on when it ends.
			bool Held = false;
		};

		struct OneShot
		{
			Scope<Sound> Voice;
			bool Held = false;
		};

		Scene* PlayedScene = nullptr;
		std::unordered_map<Entity, Source> Sources;
		// The one-shots, the one that started first first.
		std::vector<OneShot> OneShots;
		uint64_t UpdateCount = 0;
		// Whether the scene holds its sounds (see SetHeld).
		bool Held = false;

		Listener FindListener() const;
		// Whether the functions on sources can act on @p entity, which they report otherwise.
		bool IsUsable(Entity entity) const;
		// Takes on what changed in the source of @p entity, which has one, and plays it from
		// its start when @p play is set or when it is new and plays on start. Returns null,
		// having forgotten the source, when the entity does not take part in the scene.
		Source* Sync(Entity entity, const Listener& listener, bool play);
		// Takes on the changes of @p entity for the functions on sources. Returns null when
		// they cannot act on it, and when the audio engine does not run.
		Source* Prepare(Entity entity, bool play);
		// Plays a source from its start, held at once while the scene holds its sounds.
		void Start(Source& source, Entity entity, const Listener& listener);
		// Gives the voice of a source what its component says, placed for the listener.
		static void Apply(Sound& voice, Entity entity, const Listener& listener);
		// While the scene holds its sounds, pauses those that play, which began since.
		void HoldPlaying();
		// Whether a one-shot is over: neither playing nor held by the scene.
		static bool IsOver(const OneShot& oneShot);
	};

	void SceneAudio::Data::HoldPlaying()
	{
		if (!Held)
			return;

		for (auto& [entity, source] : Sources)
		{
			if (source.Voice && source.Voice->IsPlaying())
			{
				source.Voice->Pause();
				source.Held = true;
			}
		}
		for (OneShot& oneShot : OneShots)
		{
			if (oneShot.Voice->IsPlaying())
			{
				oneShot.Voice->Pause();
				oneShot.Held = true;
			}
		}
	}

	bool SceneAudio::Data::IsOver(const OneShot& oneShot)
	{
		return !oneShot.Voice->IsPlaying() && !oneShot.Held;
	}

	Listener SceneAudio::Data::FindListener() const
	{
		Listener listener;

		const Entity entity = PlayedScene->GetAudioListenerEntity();
		if (!entity)
			return listener;

		const glm::mat4 world = entity.GetWorldTransform();
		listener.Position = { world[3].x, world[3].y };

		const glm::vec2 axis = { world[0].x, world[0].y };
		const float length = glm::length(axis);
		if (length > 0.0f && std::isfinite(length))
			listener.Right = axis / length;

		if (const AudioListenerComponent* component = entity.TryGetComponent<AudioListenerComponent>())
			listener.PanDistance = LimitDistance(component->PanDistance);

		return listener;
	}

	bool SceneAudio::Data::IsUsable(Entity entity) const
	{
		const bool ofScene = entity.IsValid() && entity.GetScene() == PlayedScene;
		ST_CORE_VERIFY(ofScene, "Only the sources of entities of the scene can be played");
		if (!ofScene)
			return false;

		const bool hasSource = entity.HasComponent<AudioSourceComponent>();
		ST_CORE_VERIFY(hasSource, "The entity '{0}' has no {1} component", entity.GetName(), ComponentName<AudioSourceComponent>);
		return hasSource;
	}

	SceneAudio::Data::Source* SceneAudio::Data::Sync(Entity entity, const Listener& listener, bool play)
	{
		if (!entity.IsActiveInHierarchy())
		{
			Sources.erase(entity);
			return nullptr;
		}

		const auto [found, added] = Sources.try_emplace(entity);
		Source& source = found->second;
		source.Seen = UpdateCount;

		// A new clip stops the source.
		const AudioSourceComponent& component = entity.GetComponent<AudioSourceComponent>();
		if (component.Clip != source.Clip)
		{
			source.Voice.reset();
			source.Held = false;
			source.Clip = component.Clip;
		}

		if (play || (added && component.PlayOnStart))
		{
			// A source that is played anew is no longer held where it was.
			source.Held = false;
			Start(source, entity, listener);
		}
		else if (source.Voice)
			Apply(*source.Voice, entity, listener);

		return &source;
	}

	SceneAudio::Data::Source* SceneAudio::Data::Prepare(Entity entity, bool play)
	{
		if (!IsUsable(entity) || !AudioEngine::IsInitialized())
			return nullptr;

		return Sync(entity, FindListener(), play);
	}

	void SceneAudio::Data::Start(Source& source, Entity entity, const Listener& listener)
	{
		const Ref<AudioClip>& clip = source.Clip.Get();
		if (!clip)
			return;

		// The voice can have a clip the asset manager has forgotten since, and loaded anew.
		if (!source.Voice || source.Voice->GetClip() != clip)
		{
			source.Voice = Sound::Create(clip);
			if (!source.Voice)
				return;
		}

		// Placed before it starts, the source is heard where it is from its first frame on.
		Apply(*source.Voice, entity, listener);
		source.Voice->Play();
		if (Held)
		{
			source.Voice->Pause();
			source.Held = true;
		}
	}

	void SceneAudio::Data::Apply(Sound& voice, Entity entity, const Listener& listener)
	{
		const AudioSourceComponent& component = entity.GetComponent<AudioSourceComponent>();

		Placement placement;
		if (component.Spatial)
		{
			const glm::mat4 world = entity.GetWorldTransform();
			placement = Place({ world[3].x, world[3].y }, component, listener);
		}

		voice.SetVolume(LimitVolume(component.Volume) * placement.Gain);
		voice.SetPitch(LimitPitch(component.Pitch));
		voice.SetPan(placement.Pan);
		voice.SetLooping(component.Loop);
	}

	Scope<SceneAudio> SceneAudio::Create(Scene& scene)
	{
		Scope<Data> data = CreateScope<Data>();
		data->PlayedScene = &scene;
		return Scope<SceneAudio>(new SceneAudio(std::move(data)));
	}

	SceneAudio::SceneAudio(Scope<Data> data)
		: m_Data(std::move(data))
	{
	}

	SceneAudio::~SceneAudio() = default;

	void SceneAudio::Update()
	{
		ST_PROFILE_FUNCTION();

		if (!AudioEngine::IsInitialized())
			return;

		Data& data = *m_Data;
		data.UpdateCount++;

		const Listener listener = data.FindListener();
		for (const EntityHandle handle : data.PlayedScene->GetAllEntitiesWith<AudioSourceComponent>())
			data.Sync(Entity(handle, data.PlayedScene), listener, false);

		// The sources that were not seen belong to entities that were destroyed, or lost them.
		std::erase_if(data.Sources, [&](const auto& entry) { return entry.second.Seen != data.UpdateCount; });

		std::erase_if(data.OneShots, Data::IsOver);
		data.HoldPlaying();
	}

	void SceneAudio::SetHeld(bool held)
	{
		Data& data = *m_Data;
		if (held == data.Held)
			return;

		data.Held = held;
		if (held)
		{
			data.HoldPlaying();
			return;
		}

		for (auto& [entity, source] : data.Sources)
		{
			if (source.Held && source.Voice)
				source.Voice->Resume();
			source.Held = false;
		}
		for (Data::OneShot& oneShot : data.OneShots)
		{
			if (oneShot.Held)
				oneShot.Voice->Resume();
			oneShot.Held = false;
		}
	}

	bool SceneAudio::IsHeld() const
	{
		return m_Data->Held;
	}

	void SceneAudio::Play(Entity entity)
	{
		m_Data->Prepare(entity, true);
	}

	void SceneAudio::Pause(Entity entity)
	{
		Data::Source* source = m_Data->Prepare(entity, false);
		if (source && source->Voice)
		{
			source->Voice->Pause();
			// Paused by the game, it stays so when the hold ends.
			source->Held = false;
		}
	}

	void SceneAudio::Resume(Entity entity)
	{
		Data::Source* source = m_Data->Prepare(entity, false);
		if (!source || !source->Voice)
			return;

		// A source that the hold paused goes on when the hold ends, which it does already.
		if (source->Held)
			return;
		source->Voice->Resume();
		m_Data->HoldPlaying();
	}

	void SceneAudio::Stop(Entity entity)
	{
		Data::Source* source = m_Data->Prepare(entity, false);
		if (source && source->Voice)
		{
			source->Voice->Stop();
			source->Held = false;
		}
	}

	bool SceneAudio::IsPlaying(Entity entity)
	{
		// A source that the hold paused plays, as far as the game can tell.
		const Data::Source* source = m_Data->Prepare(entity, false);
		return source && source->Voice && (source->Voice->IsPlaying() || source->Held);
	}

	bool SceneAudio::IsPaused(Entity entity)
	{
		const Data::Source* source = m_Data->Prepare(entity, false);
		return source && source->Voice && source->Voice->IsPaused() && !source->Held;
	}

	void SceneAudio::PlayOneShot(const Ref<AudioClip>& clip, float volume, float pitch)
	{
		const bool volumeValid = volume >= 0.0f && volume <= Sound::MaxVolume;
		const bool pitchValid = pitch >= Sound::MinPitch && pitch <= Sound::MaxPitch;
		ST_CORE_VERIFY(clip, "A one-shot needs a clip to play");
		ST_CORE_VERIFY(volumeValid, "A one-shot cannot have a volume of {0}", volume);
		ST_CORE_VERIFY(pitchValid, "A one-shot cannot have a pitch of {0}", pitch);
		if (!clip || !volumeValid || !pitchValid || !AudioEngine::IsInitialized())
			return;

		Scope<Sound> sound = Sound::Create(clip);
		if (!sound)
			return;

		sound->SetVolume(volume);
		sound->SetPitch(pitch);
		sound->Play();

		std::vector<Data::OneShot>& oneShots = m_Data->OneShots;
		std::erase_if(oneShots, Data::IsOver);
		if (oneShots.size() >= MaxOneShots)
			oneShots.erase(oneShots.begin());

		oneShots.push_back({ std::move(sound), false });
		m_Data->HoldPlaying();
	}

	size_t SceneAudio::GetSoundCount() const
	{
		size_t count = m_Data->OneShots.size();
		for (const auto& [entity, source] : m_Data->Sources)
		{
			if (source.Voice)
				count++;
		}

		return count;
	}

}
