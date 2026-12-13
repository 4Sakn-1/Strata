#include "Editor/EntitySnapshot.h"

#include <Strata/Core/Assert.h>
#include <Strata/Scene/AssetReferences.h>
#include <Strata/Scene/Scene.h>

#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

namespace Strata {

	namespace {

		template<typename... Component>
		void CaptureComponents(Entity entity, ComponentValues<ComponentGroup<Component...>>& values)
		{
			([&]()
			{
				std::optional<Component>& value = std::get<std::optional<Component>>(values.Values);
				if (const Component* component = entity.TryGetComponent<Component>())
					value = *component;
				else
					value.reset();
			}(), ...);
		}

		template<typename... Component>
		bool FollowAssets(ComponentValues<ComponentGroup<Component...>>& values, std::string_view from, std::string_view to)
		{
			bool changed = false;
			([&]()
			{
				if constexpr (RefersToAssets<Component>)
				{
					std::optional<Component>& value = std::get<std::optional<Component>>(values.Values);
					if (value && AssetReferences::Follow(*value, from, to))
						changed = true;
				}
			}(), ...);
			return changed;
		}

		template<typename... Component>
		void RestoreComponents(Entity entity, const ComponentValues<ComponentGroup<Component...>>& values)
		{
			([&]()
			{
				const std::optional<Component>& value = std::get<std::optional<Component>>(values.Values);
				if (value)
					entity.AddOrReplaceComponent<Component>(*value);
				else if (entity.HasComponent<Component>())
					entity.RemoveComponent<Component>();
			}(), ...);
		}

	}

	EntitySnapshot EntitySnapshot::Capture(Entity entity)
	{
		ST_VERIFY(entity.IsValid(), "Only an entity that exists has a state to capture");
		return Capture(entity, entity.GetSiblingIndex());
	}

	EntitySnapshot EntitySnapshot::Capture(Entity entity, size_t siblingIndex)
	{
		ST_VERIFY(entity.IsValid(), "Only an entity that exists has a state to capture");

		EntitySnapshot snapshot;
		snapshot.ID = entity.GetUUID();
		snapshot.Name = entity.GetName();
		snapshot.Active = entity.IsActive();
		snapshot.Transform = entity.GetComponent<TransformComponent>();
		if (const Entity parent = entity.GetParent())
			snapshot.Parent = parent.GetUUID();
		snapshot.SiblingIndex = siblingIndex;
		CaptureComponents(entity, snapshot.Components);
		return snapshot;
	}

	bool EntitySnapshot::FollowAsset(std::string_view from, std::string_view to)
	{
		return FollowAssets(Components, from, to);
	}

	void ApplyEntityChanges(Scene& scene, std::span<const EntityChange> changes, ChangeDirection direction)
	{
		// The entities that are to be there, with the states they are to have.
		std::vector<std::pair<Entity, const EntitySnapshot*>> kept;
		kept.reserve(changes.size());

		for (const EntityChange& change : changes)
		{
			const std::optional<EntitySnapshot>& state = direction == ChangeDirection::Undo ? change.Before : change.After;
			if (!state)
				continue;

			Entity entity = scene.FindEntity(change.ID);
			if (!entity)
				entity = scene.CreateEntityWithUUID(change.ID, state->Name);

			entity.SetName(state->Name);
			entity.SetActive(state->Active);
			entity.GetComponent<TransformComponent>() = state->Transform;
			RestoreComponents(entity, state->Components);
			kept.emplace_back(entity, &*state);
		}

		// Out of the hierarchy, and then into it under the parents they are to have. Once all
		// of them are roots, none is below another whose place changes, and none can end up
		// below itself on the way. Children go first, as the changes list them after their
		// parents: a parent is still a root when a child joins it, and nothing has to be
		// searched for above it.
		for (const auto& [entity, state] : kept)
			entity.SetParent(Entity(), false);

		for (auto it = kept.rbegin(); it != kept.rend(); ++it)
		{
			const auto& [entity, state] = *it;
			if (state->Parent != UUID::Null())
			{
				const Entity parent = scene.FindEntity(state->Parent);
				ST_ASSERT(parent, "The parent of the entity '{0}' is neither in the scene nor in the change", state->Name);
				entity.SetParent(parent, false);
			}

			// Behind all of its siblings that the change leaves where they are.
			entity.SetSiblingIndex(std::numeric_limits<size_t>::max());
		}

		for (const EntityChange& change : changes)
		{
			const std::optional<EntitySnapshot>& state = direction == ChangeDirection::Undo ? change.Before : change.After;
			if (state)
				continue;

			// Entities below one that goes are gone already.
			if (const Entity entity = scene.FindEntity(change.ID))
				scene.DestroyEntity(entity);
		}

		// Each list of siblings now holds the entities that stay where they are, in their order,
		// followed by those of the change. Put into their places from the first place to the
		// last, each of these finds the ones before it where they belong.
		std::stable_sort(kept.begin(), kept.end(), [](const auto& a, const auto& b)
		{
			return a.second->SiblingIndex < b.second->SiblingIndex;
		});
		for (const auto& [entity, state] : kept)
			entity.SetSiblingIndex(state->SiblingIndex);
	}

}
