#pragma once

#include "Strata/Core/UUID.h"
#include "Strata/Scene/Components.h"
#include "Strata/Scene/Scene.h"

#include <glm/glm.hpp>

#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata {

	/// One of the things a scene is made of: a name, a transform, a place in the hierarchy
	/// and the components it has been given.
	///
	/// An Entity is a handle. Copying it copies no entity, and it is left behind when its
	/// entity is destroyed: IsValid says so, and using the handle for anything else is then
	/// a mistake of the caller. A handle that was default constructed stands for "no
	/// entity", as the parent of an entity without one. Handles must not outlive their scene.
	class Entity
	{
	public:
		Entity() = default;
		Entity(EntityHandle handle, Scene* scene);

		/// Whether the entity exists.
		bool IsValid() const;
		/// The same as IsValid, for `if (entity)`.
		explicit operator bool() const { return IsValid(); }

		/// Adds a component the entity does not have yet. The arguments are the values of
		/// its members, in their order; without arguments the component has its defaults.
		template<OptionalComponent T, typename... Args>
		T& AddComponent(Args&&... args) const
		{
			Registry& registry = GetRegistry();
			ST_CORE_VERIFY(!registry.all_of<T>(m_EntityHandle), "The entity '{0}' has a {1} component already", GetName(), ComponentName<T>);
			return registry.emplace<T>(m_EntityHandle, std::forward<Args>(args)...);
		}

		/// Adds a component or, when the entity has one of the type, puts a new one in its
		/// place.
		template<OptionalComponent T, typename... Args>
		T& AddOrReplaceComponent(Args&&... args) const
		{
			return GetRegistry().emplace_or_replace<T>(m_EntityHandle, std::forward<Args>(args)...);
		}

		/// A component the entity has. The reference is good until components of the type
		/// are added to or removed from any entity of the scene.
		template<AnyComponent T>
		T& GetComponent() const
		{
			Registry& registry = GetRegistry();
			ST_CORE_VERIFY(registry.all_of<T>(m_EntityHandle), "The entity '{0}' has no {1} component", GetName(), ComponentName<T>);
			return registry.get<T>(m_EntityHandle);
		}

		/// Like GetComponent, for a component the entity may not have: null then.
		template<AnyComponent T>
		T* TryGetComponent() const
		{
			return GetRegistry().try_get<T>(m_EntityHandle);
		}

		/// Whether the entity has a component of the type.
		template<AnyComponent T>
		bool HasComponent() const
		{
			return GetRegistry().all_of<T>(m_EntityHandle);
		}

		/// Removes a component the entity has.
		template<OptionalComponent T>
		void RemoveComponent() const
		{
			Registry& registry = GetRegistry();
			ST_CORE_VERIFY(registry.all_of<T>(m_EntityHandle), "The entity '{0}' has no {1} component", GetName(), ComponentName<T>);
			registry.remove<T>(m_EntityHandle);
		}

		/// The identifier that names the entity in scene files and in references between
		/// entities. Saving and loading keep it; copies get identifiers of their own.
		UUID GetUUID() const;
		/// The name of the entity, which need not be unique. The reference is good as long as
		/// that of GetComponent would be.
		const std::string& GetName() const;
		/// Gives the entity a new name. Any text does, the empty one included.
		void SetName(std::string_view name) const;

		/// Whether the entity itself is switched on; see ActiveComponent.
		bool IsActive() const;
		/// Switches the entity itself on or off. The entities below it take part in the scene
		/// only while it is on (see IsActiveInHierarchy), and keep their own switches.
		void SetActive(bool active) const;
		/// Whether the entity takes part in its scene: it is active, and so is every entity
		/// above it in the hierarchy.
		bool IsActiveInHierarchy() const;

		/// The entity this one is a child of, or no entity.
		Entity GetParent() const;
		/// Makes the entity the last child of @p parent, or the last root when @p parent is
		/// no entity. It keeps its place when it has that parent already. The parent has to
		/// be an entity of the same scene and must not be the entity itself or one below it.
		///
		/// With @p keepWorldTransform the entity stays where it is in the world, as far as
		/// SetWorldTransform can arrange that; without, it keeps its transform and moves
		/// with its new surroundings.
		void SetParent(Entity parent, bool keepWorldTransform = true) const;
		/// Whether @p ancestor is somewhere above the entity in the hierarchy.
		bool IsDescendantOf(Entity ancestor) const;

		/// How many children the entity has, not counting the entities below them.
		size_t GetChildCount() const;
		/// The child at a place below GetChildCount.
		Entity GetChild(size_t index) const;
		/// The children of the entity, in their order. The list is a copy, which does not follow
		/// later changes of the hierarchy.
		std::vector<Entity> GetChildren() const;

		/// The place of the entity among the children of its parent, or among the roots.
		size_t GetSiblingIndex() const;
		/// Moves the entity to a place among its siblings, the others making room. A place
		/// past the end is the end.
		void SetSiblingIndex(size_t index) const;

		/// The matrix that takes the entity's own space to that of the world: its transform
		/// and those of all entities above it, combined.
		glm::mat4 GetWorldTransform() const;
		/// Changes the transform of the entity so that its world transform becomes
		/// @p transform. The entities above it stay as they are.
		///
		/// A transform holds a translation, a rotation and a scale, and below a parent that
		/// is turned and scaled unevenly those cannot produce every matrix: the entity then
		/// ends up at the right place with the nearest shape (see Math::DecomposeTransform).
		/// Returns false and changes nothing below a parent whose scale is zero, where no
		/// transform leads anywhere but to one line or point.
		bool SetWorldTransform(const glm::mat4& transform) const;

		bool operator==(const Entity& other) const { return m_EntityHandle == other.m_EntityHandle && m_Scene == other.m_Scene; }

		/// The handle of the entity in its scene, as GetAllEntitiesWith gives them: the null
		/// handle for no entity.
		operator EntityHandle() const { return m_EntityHandle; }
		/// The scene of the entity. Null for a handle that was default constructed.
		Scene* GetScene() const { return m_Scene; }
	private:
		// The registry of the scene, for an entity that exists: anything else is reported.
		Registry& GetRegistry() const;
	private:
		EntityHandle m_EntityHandle = entt::null;
		Scene* m_Scene = nullptr;

		friend class Scene;
	};

}

namespace std {

	/// Entities can be kept in unordered containers. The hash comes from the handle alone, so
	/// an entity is found after it was destroyed as before.
	template<>
	struct hash<Strata::Entity>
	{
		/// The hash of the handle of @p entity.
		size_t operator()(const Strata::Entity& entity) const
		{
			return hash<Strata::EntityHandle>()((Strata::EntityHandle)entity);
		}
	};

}
