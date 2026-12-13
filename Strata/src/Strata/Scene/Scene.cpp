#include "stpch.h"
#include "Strata/Scene/Scene.h"

#include "Strata/Audio/SceneAudio.h"
#include "Strata/Math/Math.h"
#include "Strata/Physics/PhysicsWorld2D.h"
#include "Strata/Scene/Entity.h"
#include "Strata/Scripting/SceneScripts.h"

#include <cmath>
#include <iterator>

namespace Strata {

	namespace {

		// Goes through the entities on a stack, the last one first, each followed by
		// everything below it in the order of the hierarchy, until @p visit returns true.
		// Returns the entity it stopped at, or null. Works without recursion: hierarchies
		// can be deeper than the call stack.
		template<typename Visitor>
		EntityHandle FindInHierarchy(const Registry& registry, std::vector<EntityHandle> pending, Visitor&& visit)
		{
			while (!pending.empty())
			{
				const EntityHandle entity = pending.back();
				pending.pop_back();

				if (visit(entity))
					return entity;

				const std::vector<EntityHandle>& children = registry.get<RelationshipComponent>(entity).Children;
				pending.insert(pending.end(), children.rbegin(), children.rend());
			}

			return entt::null;
		}

		// The first entity of the hierarchy with @p Component that @p isCandidate accepts, or
		// null. Scenes tend to have one candidate, which is the first without a search.
		template<typename Component, typename Predicate>
		EntityHandle FindFirstCandidate(Registry& registry, const std::vector<EntityHandle>& roots, Predicate&& isCandidate)
		{
			EntityHandle found = entt::null;
			size_t candidateCount = 0;
			for (const EntityHandle entity : registry.view<Component>())
			{
				if (isCandidate(entity))
				{
					found = entity;
					candidateCount++;
				}
			}

			if (candidateCount > 1)
				found = FindInHierarchy(registry, { roots.rbegin(), roots.rend() }, isCandidate);

			return found;
		}

		// Takes an entity off the list of siblings it is on.
		void RemoveSibling(std::vector<EntityHandle>& siblings, EntityHandle entity)
		{
			// From the back: what leaves a list again is mostly what joined it last, as when
			// entities are made and then put in their places one after the other.
			const auto found = std::find(siblings.rbegin(), siblings.rend(), entity);
			ST_CORE_ASSERT(found != siblings.rend(), "An entity is missing from the list of its siblings");
			if (found != siblings.rend())
				siblings.erase(std::next(found).base());
		}

		template<typename... Component>
		void CopyComponents(ComponentGroup<Component...>, const Registry& source, EntityHandle sourceEntity, Registry& destination, EntityHandle destinationEntity)
		{
			([&]()
			{
				// A copy first: the registries can be one and the same, and a component must
				// not be built from a reference into the storage that is making room for it.
				if (const Component* component = source.try_get<Component>(sourceEntity))
					destination.emplace_or_replace<Component>(destinationEntity, Component(*component));
			}(), ...);
		}

	}

	Scene::Scene() = default;

	Scene::~Scene()
	{
		if (IsRunning())
			OnRuntimeStop();
	}

	Ref<Scene> Scene::Copy(const Scene& other)
	{
		Ref<Scene> scene = CreateRef<Scene>();
		scene->m_AmbientColor = other.m_AmbientColor;

		for (const EntityHandle root : other.m_Roots)
			scene->CopyHierarchy(other.m_Registry, root, entt::null, true);

		return scene;
	}

	bool Scene::OnRuntimeStart(const PhysicsSettings& settings, bool holdSounds)
	{
		ST_PROFILE_FUNCTION();

		ST_CORE_VERIFY(!IsRunning(), "The scene runs already");
		if (IsRunning())
			return true;

		m_Physics = PhysicsWorld2D::Create(*this, settings);
		m_PhysicsTime = 0.0;
		if (!m_Physics)
			return false;

		m_Audio = SceneAudio::Create(*this);
		m_Audio->SetHeld(holdSounds);
		m_Scripts = SceneScripts::Create(*this);
		m_Scripts->Start();
		m_Audio->Update();
		return true;
	}

	void Scene::OnRuntimeStop()
	{
		// The scripts first: they may still use everything else as they end.
		if (m_Scripts)
			m_Scripts->Stop();

		m_Scripts.reset();
		m_Audio.reset();
		m_Physics.reset();
		m_PhysicsTime = 0.0;
	}

	bool Scene::IsRunning() const
	{
		return m_Physics != nullptr;
	}

	void Scene::OnUpdateRuntime(Timestep timestep)
	{
		ST_PROFILE_FUNCTION();

		const float seconds = timestep.GetSeconds();
		const bool timeValid = std::isfinite(seconds) && seconds >= 0.0f;
		ST_CORE_VERIFY(IsRunning(), "Only a scene that runs can be updated");
		ST_CORE_VERIFY(timeValid, "A scene cannot move on by {0} seconds", seconds);
		if (!IsRunning() || !timeValid)
			return;

		m_Scripts->BeginUpdate(seconds);

		const double step = m_Physics->GetFixedTimestep();
		const uint32_t maxSteps = m_Physics->GetSettings().MaxStepsPerFrame;
		m_PhysicsTime += seconds;
		for (uint32_t steps = 0; steps < maxSteps && m_PhysicsTime >= step; steps++)
		{
			m_Scripts->FixedUpdate((float)step);
			m_Physics->Step();
			m_Scripts->OnPhysicsStep();
			m_PhysicsTime -= step;
		}
		if (m_PhysicsTime >= step)
			m_PhysicsTime = std::fmod(m_PhysicsTime, step);

		m_Scripts->Update(seconds);
		m_Audio->Update();
	}

	Entity Scene::CreateEntity(std::string_view name)
	{
		return { CreateHandle(GenerateUUID(), name, entt::null), this };
	}

	Entity Scene::CreateEntityWithUUID(UUID uuid, std::string_view name)
	{
		ST_CORE_VERIFY(uuid.IsValid(), "An entity cannot have the null identifier");
		ST_CORE_VERIFY(!m_EntityMap.contains(uuid), "The scene has an entity with the identifier {0} already", uuid.ToString());
		if (!uuid.IsValid() || m_EntityMap.contains(uuid))
			return CreateEntity(name);

		return { CreateHandle(uuid, name, entt::null), this };
	}

	void Scene::DestroyEntity(Entity entity)
	{
		const bool usable = entity.IsValid() && entity.m_Scene == this;
		ST_CORE_VERIFY(usable, "Only an entity of the scene can be destroyed");
		if (!usable)
			return;

		// What the scripts do as they end can change the hierarchy: what is below the entity
		// is found afterwards.
		if (m_Scripts)
			m_Scripts->OnDestroyEntity(entity);

		std::vector<EntityHandle> entities;
		AppendHierarchy(m_Registry, entity, entities);

		RemoveSibling(GetSiblings(entity), entity);

		// Children before their parents, the way they would go one by one.
		for (auto it = entities.rbegin(); it != entities.rend(); ++it)
		{
			m_EntityMap.erase(m_Registry.get<IDComponent>(*it).ID);
			m_Registry.destroy(*it);
		}
	}

	Entity Scene::DuplicateEntity(Entity entity)
	{
		const bool usable = entity.IsValid() && entity.m_Scene == this;
		ST_CORE_VERIFY(usable, "Only an entity of the scene can be duplicated");
		if (!usable)
			return {};

		const EntityHandle parent = m_Registry.get<RelationshipComponent>(entity).Parent;
		const EntityHandle copy = CopyHierarchy(m_Registry, entity, parent, false);
		SetSiblingIndex(copy, GetSiblingIndex(entity) + 1);
		return { copy, this };
	}

	Entity Scene::CopyEntity(Entity source)
	{
		return CopyEntity(source, Entity());
	}

	Entity Scene::CopyEntity(Entity source, Entity parent)
	{
		ST_CORE_VERIFY(source.IsValid(), "Only an entity that exists can be copied");
		if (!source.IsValid())
			return {};

		const bool usable = parent == Entity() || (parent.IsValid() && parent.m_Scene == this);
		ST_CORE_VERIFY(usable, "The parent of a copy has to be an entity of the scene the copy is made in");
		if (!usable)
			return {};

		return { CopyHierarchy(source.m_Scene->m_Registry, source, parent, false), this };
	}

	Entity Scene::FindEntity(UUID uuid)
	{
		const auto found = m_EntityMap.find(uuid);
		return found != m_EntityMap.end() ? Entity(found->second, this) : Entity();
	}

	Entity Scene::FindEntityByName(std::string_view name)
	{
		const EntityHandle found = FindInHierarchy(m_Registry, { m_Roots.rbegin(), m_Roots.rend() }, [&](EntityHandle entity)
		{
			return m_Registry.get<TagComponent>(entity).Tag == name;
		});

		return found != entt::null ? Entity(found, this) : Entity();
	}

	Entity Scene::GetPrimaryCameraEntity()
	{
		const EntityHandle found = FindFirstCandidate<CameraComponent>(m_Registry, m_Roots, [&](EntityHandle entity)
		{
			const CameraComponent* camera = m_Registry.try_get<CameraComponent>(entity);
			return camera && camera->Primary && IsActiveInHierarchy(entity);
		});

		return found != entt::null ? Entity(found, this) : Entity();
	}

	Entity Scene::GetAudioListenerEntity()
	{
		const EntityHandle found = FindFirstCandidate<AudioListenerComponent>(m_Registry, m_Roots, [&](EntityHandle entity)
		{
			return m_Registry.all_of<AudioListenerComponent>(entity) && IsActiveInHierarchy(entity);
		});

		return found != entt::null ? Entity(found, this) : GetPrimaryCameraEntity();
	}

	std::vector<Entity> Scene::GetRootEntities()
	{
		std::vector<Entity> roots;
		roots.reserve(m_Roots.size());
		for (const EntityHandle root : m_Roots)
			roots.emplace_back(root, this);

		return roots;
	}

	std::vector<Entity> Scene::GetEntitiesInOrder()
	{
		std::vector<Entity> entities;
		entities.reserve(m_EntityMap.size());
		for (const EntityHandle entity : GetHierarchy())
			entities.emplace_back(entity, this);

		return entities;
	}

	EntityHandle Scene::CreateHandle(UUID uuid, std::string_view name, EntityHandle parent)
	{
		const EntityHandle entity = m_Registry.create();
		m_Registry.emplace<IDComponent>(entity, uuid);
		m_Registry.emplace<TagComponent>(entity, std::string(name));
		m_Registry.emplace<ActiveComponent>(entity);
		m_Registry.emplace<TransformComponent>(entity);
		m_Registry.emplace<RelationshipComponent>(entity).Parent = parent;

		m_EntityMap[uuid] = entity;
		GetSiblings(entity).push_back(entity);
		return entity;
	}

	EntityHandle Scene::CopyHierarchy(const Registry& sourceRegistry, EntityHandle source, EntityHandle parent, bool keepIdentifiers)
	{
		// The whole list before the first copy is made: the copies may end up below the
		// entity they are copies of.
		std::vector<EntityHandle> sources;
		AppendHierarchy(sourceRegistry, source, sources);

		std::unordered_map<EntityHandle, EntityHandle> copies;
		copies.reserve(sources.size());

		for (const EntityHandle sourceEntity : sources)
		{
			// Parents come before their children, so the copy of the parent is there already.
			const EntityHandle copyParent = sourceEntity == source ? parent : copies.at(sourceRegistry.get<RelationshipComponent>(sourceEntity).Parent);
			const UUID uuid = keepIdentifiers ? sourceRegistry.get<IDComponent>(sourceEntity).ID : GenerateUUID();
			ST_CORE_ASSERT(!m_EntityMap.contains(uuid), "Entities that keep their identifiers can only be copied into a scene without them");

			const std::string name = sourceRegistry.get<TagComponent>(sourceEntity).Tag;
			const EntityHandle copy = CreateHandle(uuid, name, copyParent);
			m_Registry.get<ActiveComponent>(copy) = ActiveComponent(sourceRegistry.get<ActiveComponent>(sourceEntity));
			m_Registry.get<TransformComponent>(copy) = TransformComponent(sourceRegistry.get<TransformComponent>(sourceEntity));
			CopyComponents(OptionalComponents(), sourceRegistry, sourceEntity, m_Registry, copy);

			copies[sourceEntity] = copy;
		}

		if (!keepIdentifiers)
			RenameReferences(sourceRegistry, copies);

		return copies.at(source);
	}

	void Scene::RenameReferences(const Registry& sourceRegistry, const std::unordered_map<EntityHandle, EntityHandle>& copies)
	{
		std::unordered_map<UUID, UUID> identifiers;
		for (const auto& [source, copy] : copies)
		{
			ScriptComponent* script = m_Registry.try_get<ScriptComponent>(copy);
			if (!script)
				continue;

			for (auto& field : script->Fields)
			{
				UUID* entity = std::get_if<UUID>(&field.second);
				if (!entity || !entity->IsValid())
					continue;

				// The table is made when the first reference turns up: most copies have none.
				if (identifiers.empty())
				{
					identifiers.reserve(copies.size());
					for (const auto& [original, duplicate] : copies)
						identifiers[sourceRegistry.get<IDComponent>(original).ID] = m_Registry.get<IDComponent>(duplicate).ID;
				}

				const auto found = identifiers.find(*entity);
				if (found != identifiers.end())
					*entity = found->second;
			}
		}
	}

	UUID Scene::GenerateUUID() const
	{
		UUID uuid;
		while (m_EntityMap.contains(uuid))
			uuid = UUID();

		return uuid;
	}

	std::vector<EntityHandle>& Scene::GetSiblings(EntityHandle entity)
	{
		const EntityHandle parent = m_Registry.get<RelationshipComponent>(entity).Parent;
		return parent != entt::null ? m_Registry.get<RelationshipComponent>(parent).Children : m_Roots;
	}

	const std::vector<EntityHandle>& Scene::GetSiblings(EntityHandle entity) const
	{
		const EntityHandle parent = m_Registry.get<RelationshipComponent>(entity).Parent;
		return parent != entt::null ? m_Registry.get<RelationshipComponent>(parent).Children : m_Roots;
	}

	void Scene::SetParent(EntityHandle entity, EntityHandle parent, bool keepWorldTransform)
	{
		if (m_Registry.get<RelationshipComponent>(entity).Parent == parent)
			return;

		const glm::mat4 worldTransform = keepWorldTransform ? GetWorldTransform(entity) : glm::mat4(1.0f);

		RemoveSibling(GetSiblings(entity), entity);
		m_Registry.get<RelationshipComponent>(entity).Parent = parent;
		GetSiblings(entity).push_back(entity);

		if (keepWorldTransform)
			SetWorldTransform(entity, worldTransform);
	}

	void Scene::SetSiblingIndex(EntityHandle entity, size_t index)
	{
		std::vector<EntityHandle>& siblings = GetSiblings(entity);
		RemoveSibling(siblings, entity);
		siblings.insert(siblings.begin() + (ptrdiff_t)std::min(index, siblings.size()), entity);
	}

	size_t Scene::GetSiblingIndex(EntityHandle entity) const
	{
		const std::vector<EntityHandle>& siblings = GetSiblings(entity);
		return (size_t)(std::find(siblings.begin(), siblings.end(), entity) - siblings.begin());
	}

	bool Scene::IsDescendantOf(EntityHandle entity, EntityHandle ancestor) const
	{
		for (EntityHandle parent = m_Registry.get<RelationshipComponent>(entity).Parent; parent != entt::null; parent = m_Registry.get<RelationshipComponent>(parent).Parent)
		{
			if (parent == ancestor)
				return true;
		}

		return false;
	}

	bool Scene::IsActiveInHierarchy(EntityHandle entity) const
	{
		for (EntityHandle current = entity; current != entt::null; current = m_Registry.get<RelationshipComponent>(current).Parent)
		{
			if (!m_Registry.get<ActiveComponent>(current).Active)
				return false;
		}

		return true;
	}

	glm::mat4 Scene::GetWorldTransform(EntityHandle entity) const
	{
		glm::mat4 transform = m_Registry.get<TransformComponent>(entity).GetTransform();
		for (EntityHandle parent = m_Registry.get<RelationshipComponent>(entity).Parent; parent != entt::null; parent = m_Registry.get<RelationshipComponent>(parent).Parent)
			transform = m_Registry.get<TransformComponent>(parent).GetTransform() * transform;

		return transform;
	}

	bool Scene::SetWorldTransform(EntityHandle entity, const glm::mat4& transform)
	{
		glm::mat4 localTransform = transform;

		const EntityHandle parent = m_Registry.get<RelationshipComponent>(entity).Parent;
		if (parent != entt::null)
		{
			glm::mat4 parentInverse(1.0f);
			if (!Math::InverseTransform(GetWorldTransform(parent), parentInverse))
				return false;

			localTransform = parentInverse * transform;
		}

		TransformComponent& component = m_Registry.get<TransformComponent>(entity);
		Math::DecomposeTransform(localTransform, component.Translation, component.Rotation, component.Scale);
		return true;
	}

	void Scene::AppendHierarchy(const Registry& registry, EntityHandle root, std::vector<EntityHandle>& entities)
	{
		FindInHierarchy(registry, { root }, [&](EntityHandle entity)
		{
			entities.push_back(entity);
			return false;
		});
	}

	std::vector<EntityHandle> Scene::GetHierarchy() const
	{
		std::vector<EntityHandle> entities;
		entities.reserve(m_EntityMap.size());

		FindInHierarchy(m_Registry, { m_Roots.rbegin(), m_Roots.rend() }, [&](EntityHandle entity)
		{
			entities.push_back(entity);
			return false;
		});

		return entities;
	}

}
