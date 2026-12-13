#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Core/Timestep.h"
#include "Strata/Core/UUID.h"
#include "Strata/Physics/PhysicsSettings.h"
#include "Strata/Scene/Components.h"
#include "Strata/Scene/Registry.h"

#include <glm/glm.hpp>

#include <string_view>
#include <unordered_map>
#include <vector>

namespace Strata {

	class Entity;
	class PhysicsWorld2D;
	class SceneAudio;
	class SceneScripts;

	/// The entities that make up one part of a game, a level or a menu for example, and the
	/// hierarchy they are arranged in.
	///
	/// The hierarchy has an order: that of the entities without a parent, the roots, and for
	/// every entity that of its children. Listing, drawing and saving go through the
	/// hierarchy from the first root to the last, visiting every entity before its children.
	///
	/// A scene is edited until it is started, and then runs: its scripts and its physics move
	/// its entities in every update, and its sounds play, until it is stopped.
	///
	/// A scene belongs to the main thread.
	class Scene
	{
	public:
		Scene();
		/// Stops the scene first when it runs.
		~Scene();

		Scene(const Scene&) = delete;
		Scene& operator=(const Scene&) = delete;

		/// Creates a scene with the same entities as another one: same identifiers, same
		/// components, same hierarchy. The copy does not run.
		static Ref<Scene> Copy(const Scene& other);

		/// Starts running the scene: its physics takes on its entities (see PhysicsWorld2D),
		/// the scripts of its entities start (see SceneScripts), and its sources start playing
		/// (see SceneAudio). With @p holdSounds, its sounds are held from the first one on (see
		/// SceneAudio::SetHeld), as those of a paused game are. Starting a scene that runs
		/// already is a mistake of the caller. Returns false and logs an error when the
		/// physics cannot start; the scene then does not run.
		bool OnRuntimeStart(const PhysicsSettings& settings = {}, bool holdSounds = false);
		/// Stops running the scene, which then does nothing, its scripts, which hear of it
		/// first, and its sounds. The entities stay where the physics left them.
		void OnRuntimeStop();
		/// Whether the scene runs: from an OnRuntimeStart that succeeded to OnRuntimeStop.
		bool IsRunning() const;
		/// Moves the running scene on by @p timestep, which has to be finite and not negative.
		/// The physics takes as many steps of its fixed length as fit into the time, and
		/// carries what is left over to the next update. It takes no more than
		/// PhysicsSettings::MaxStepsPerFrame steps, and skips the steps beyond them: a game
		/// whose frames take too long slows down instead of falling ever further behind. The
		/// scripts hear of every step and of the update (see SceneScripts), and the sounds
		/// follow what changed afterwards.
		void OnUpdateRuntime(Timestep timestep);
		/// The physics of the running scene, for forces and queries. Null when the scene does
		/// not run.
		PhysicsWorld2D* GetPhysicsWorld() { return m_Physics.get(); }
		/// The scripts of the running scene. Null when the scene does not run.
		SceneScripts* GetScripts() { return m_Scripts.get(); }
		/// The sounds of the running scene, for playing and stopping them. Null when the scene
		/// does not run.
		SceneAudio* GetAudio() { return m_Audio.get(); }

		/// Creates an entity without a parent, after all others.
		Entity CreateEntity(std::string_view name = "Entity");
		/// Creates an entity with a given identifier, as one that is being loaded has. The
		/// identifier has to be valid and new to the scene.
		Entity CreateEntityWithUUID(UUID uuid, std::string_view name = "Entity");

		/// Destroys an entity and everything below it in the hierarchy. Handles to these
		/// entities are not valid afterwards. In a running scene their scripts hear of it
		/// first, while everything is still there.
		void DestroyEntity(Entity entity);

		/// Copies an entity of this scene with everything below it, as CopyEntity does. The
		/// copy becomes the next sibling of the entity. Returns the copy.
		Entity DuplicateEntity(Entity entity);

		/// Copies an entity of this or of another scene, with everything below it, into this
		/// scene. The copy has no parent and comes after all other entities. The copies have
		/// identifiers of their own, and fields of their scripts that named entities that
		/// were copied along name the copies instead (see ScriptComponent). Returns the copy
		/// of @p source.
		Entity CopyEntity(Entity source);
		/// Like the function above, with the copy becoming the last child of @p parent, an
		/// entity of this scene. With no entity for a parent the copy has none.
		Entity CopyEntity(Entity source, Entity parent);

		/// The entity with an identifier. Returns an entity that is not valid when the scene
		/// has none.
		Entity FindEntity(UUID uuid);
		/// The first entity of the hierarchy with a name. Returns an entity that is not valid
		/// when the scene has none.
		Entity FindEntityByName(std::string_view name);
		/// The entity whose camera the scene is seen through: the first one in the hierarchy
		/// that is active and has a camera marked as primary. Returns an entity that is not
		/// valid when the scene has none.
		Entity GetPrimaryCameraEntity();
		/// The entity the scene is heard from: the first one in the hierarchy that is active
		/// and has an AudioListenerComponent or, without one, the primary camera entity.
		/// Returns an entity that is not valid when the scene has neither.
		Entity GetAudioListenerEntity();

		/// How many entities the scene holds, at every level of the hierarchy.
		size_t GetEntityCount() const { return m_EntityMap.size(); }
		/// The entities without a parent, in their order.
		std::vector<Entity> GetRootEntities();
		/// Every entity, in the order of the hierarchy: each root followed by everything below
		/// it, every entity before its children.
		std::vector<Entity> GetEntitiesInOrder();

		/// The handles of all entities that have every one of the given components, for
		/// going through them in no particular order: `for (EntityHandle handle : view)`.
		/// Entities must not be created or destroyed on the way.
		template<AnyComponent... Component>
		auto GetAllEntitiesWith()
		{
			return m_Registry.view<Component...>();
		}

		/// The light that reaches every lit sprite, whatever lights there are. White, the
		/// default, lights everything fully.
		const glm::vec3& GetAmbientColor() const { return m_AmbientColor; }
		/// Changes the light that reaches every lit sprite; see GetAmbientColor.
		void SetAmbientColor(const glm::vec3& color) { m_AmbientColor = color; }
	private:
		EntityHandle CreateHandle(UUID uuid, std::string_view name, EntityHandle parent);
		EntityHandle CopyHierarchy(const Registry& sourceRegistry, EntityHandle source, EntityHandle parent, bool keepIdentifiers);
		// Has the fields of the scripts of copies that name entities which were copied along
		// name the copies instead. @p copies maps the entities of @p sourceRegistry to theirs.
		void RenameReferences(const Registry& sourceRegistry, const std::unordered_map<EntityHandle, EntityHandle>& copies);
		UUID GenerateUUID() const;

		std::vector<EntityHandle>& GetSiblings(EntityHandle entity);
		const std::vector<EntityHandle>& GetSiblings(EntityHandle entity) const;
		void SetParent(EntityHandle entity, EntityHandle parent, bool keepWorldTransform);
		void SetSiblingIndex(EntityHandle entity, size_t index);
		size_t GetSiblingIndex(EntityHandle entity) const;
		bool IsDescendantOf(EntityHandle entity, EntityHandle ancestor) const;
		bool IsActiveInHierarchy(EntityHandle entity) const;

		glm::mat4 GetWorldTransform(EntityHandle entity) const;
		bool SetWorldTransform(EntityHandle entity, const glm::mat4& transform);

		// The entity and everything below it, in the order of the hierarchy.
		static void AppendHierarchy(const Registry& registry, EntityHandle root, std::vector<EntityHandle>& entities);
		// Every entity, in the order of the hierarchy.
		std::vector<EntityHandle> GetHierarchy() const;
	private:
		Registry m_Registry;
		std::unordered_map<UUID, EntityHandle> m_EntityMap;
		std::vector<EntityHandle> m_Roots;
		glm::vec3 m_AmbientColor = { 1.0f, 1.0f, 1.0f };

		// Last, so that the physics, the sounds and the scripts go before the entities they
		// refer to.
		Scope<PhysicsWorld2D> m_Physics;
		// Time the physics has yet to simulate, less than one of its steps.
		double m_PhysicsTime = 0.0;
		Scope<SceneAudio> m_Audio;
		Scope<SceneScripts> m_Scripts;

		friend class Entity;
		friend class SceneRenderer;
		friend class SceneSerializer;
	};

}
