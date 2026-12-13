#include "stpch.h"
#include "Strata/Scene/Entity.h"

namespace Strata {

	Entity::Entity(EntityHandle handle, Scene* scene)
		: m_EntityHandle(handle), m_Scene(scene)
	{
	}

	bool Entity::IsValid() const
	{
		return m_Scene && m_Scene->m_Registry.valid(m_EntityHandle);
	}

	UUID Entity::GetUUID() const
	{
		return GetComponent<IDComponent>().ID;
	}

	const std::string& Entity::GetName() const
	{
		return GetComponent<TagComponent>().Tag;
	}

	void Entity::SetName(std::string_view name) const
	{
		GetComponent<TagComponent>().Tag = name;
	}

	bool Entity::IsActive() const
	{
		return GetComponent<ActiveComponent>().Active;
	}

	void Entity::SetActive(bool active) const
	{
		GetComponent<ActiveComponent>().Active = active;
	}

	bool Entity::IsActiveInHierarchy() const
	{
		GetRegistry();
		return m_Scene->IsActiveInHierarchy(m_EntityHandle);
	}

	Entity Entity::GetParent() const
	{
		const EntityHandle parent = GetComponent<RelationshipComponent>().Parent;
		return parent != entt::null ? Entity(parent, m_Scene) : Entity();
	}

	void Entity::SetParent(Entity parent, bool keepWorldTransform) const
	{
		GetRegistry();

		const bool hasParent = parent != Entity();
		const bool usable = !hasParent || (parent.IsValid() && parent.m_Scene == m_Scene);
		ST_CORE_VERIFY(usable, "The parent of the entity '{0}' has to be an entity of the same scene", GetName());
		if (!usable)
			return;

		// Only an entity with children can be above another one. The others, which is most
		// of those that are given a parent, are spared the way up through the hierarchy.
		const bool loops = hasParent && (parent == *this || (GetChildCount() > 0 && m_Scene->IsDescendantOf(parent.m_EntityHandle, m_EntityHandle)));
		ST_CORE_VERIFY(!loops, "The entity '{0}' cannot become a child of itself or of an entity below it", GetName());
		if (loops)
			return;

		m_Scene->SetParent(m_EntityHandle, parent.m_EntityHandle, keepWorldTransform);
	}

	bool Entity::IsDescendantOf(Entity ancestor) const
	{
		GetRegistry();
		return ancestor.m_Scene == m_Scene && m_Scene->IsDescendantOf(m_EntityHandle, ancestor.m_EntityHandle);
	}

	size_t Entity::GetChildCount() const
	{
		return GetComponent<RelationshipComponent>().Children.size();
	}

	Entity Entity::GetChild(size_t index) const
	{
		const std::vector<EntityHandle>& children = GetComponent<RelationshipComponent>().Children;
		ST_CORE_VERIFY(index < children.size(), "The entity '{0}' has {1} children; there is none at {2}", GetName(), children.size(), index);
		if (index >= children.size())
			return {};

		return { children[index], m_Scene };
	}

	std::vector<Entity> Entity::GetChildren() const
	{
		std::vector<Entity> children;
		for (const EntityHandle child : GetComponent<RelationshipComponent>().Children)
			children.emplace_back(child, m_Scene);

		return children;
	}

	size_t Entity::GetSiblingIndex() const
	{
		GetRegistry();
		return m_Scene->GetSiblingIndex(m_EntityHandle);
	}

	void Entity::SetSiblingIndex(size_t index) const
	{
		GetRegistry();
		m_Scene->SetSiblingIndex(m_EntityHandle, index);
	}

	glm::mat4 Entity::GetWorldTransform() const
	{
		GetRegistry();
		return m_Scene->GetWorldTransform(m_EntityHandle);
	}

	bool Entity::SetWorldTransform(const glm::mat4& transform) const
	{
		GetRegistry();
		return m_Scene->SetWorldTransform(m_EntityHandle, transform);
	}

	Registry& Entity::GetRegistry() const
	{
		ST_CORE_VERIFY(IsValid(), "The entity does not exist: it has been destroyed, or the handle was never given one");
		return m_Scene->m_Registry;
	}

}
