#pragma once

#include <Strata/Core/UUID.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>

namespace Strata {

	class Scene;

	/// One value, or none, for each type of a group of components.
	template<typename Group>
	struct ComponentValues;

	template<typename... Component>
	struct ComponentValues<ComponentGroup<Component...>>
	{
		std::tuple<std::optional<Component>...> Values;

		bool operator==(const ComponentValues&) const = default;
	};

	/// What the editor keeps of an entity to undo and redo a change of it: everything the
	/// entity is but its children, which are entities of their own.
	struct EntitySnapshot
	{
		UUID ID = UUID::Null();
		std::string Name;
		bool Active = true;
		TransformComponent Transform;
		/// The parent, or the null identifier for a root, and the place of the entity among
		/// the children of its parent or among the roots.
		UUID Parent = UUID::Null();
		size_t SiblingIndex = 0;
		/// The optional components the entity has.
		ComponentValues<OptionalComponents> Components;

		/// The state an entity is in.
		static EntitySnapshot Capture(Entity entity);
		/// The same for an entity whose place among its siblings is known already, which
		/// saves looking for it among them.
		static EntitySnapshot Capture(Entity entity, size_t siblingIndex);

		/// Has the components refer to the folder or file at @p to where they refer to the one
		/// at @p from, or to something in it (see AssetReferences). Returns whether any changed.
		bool FollowAsset(std::string_view from, std::string_view to);

		bool operator==(const EntitySnapshot&) const = default;
	};

	/// What a change did to one entity: its state before and after, none where the entity did
	/// not exist.
	struct EntityChange
	{
		UUID ID = UUID::Null();
		std::optional<EntitySnapshot> Before;
		std::optional<EntitySnapshot> After;
	};

	/// The way a change is gone through.
	enum class ChangeDirection
	{
		Undo = 0, ///< Back to the states before it.
		Redo      ///< On to the states after it.
	};

	/// Brings the entities of a change into their states before or after it: the entities that
	/// are to have no state are destroyed, and the others made or changed and put into their
	/// places. The changes have to describe the whole of one change, which left the scene as it
	/// is now: every entity it made, destroyed, moved or changed otherwise, and every entity
	/// below one that it destroyed. Hierarchies of any depth are gone through without recursion.
	void ApplyEntityChanges(Scene& scene, std::span<const EntityChange> changes, ChangeDirection direction);

}
