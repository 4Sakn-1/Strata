#include "stpch.h"
#include "Strata/Scene/Prefab.h"

#include "Strata/Core/FileSystem.h"
#include "Strata/Scene/SceneSerializer.h"

namespace Strata {

	Prefab::Prefab()
		: m_Scene(CreateScope<Scene>())
	{
	}

	Ref<Prefab> Prefab::Create(Entity entity)
	{
		ST_CORE_VERIFY(entity.IsValid(), "A prefab can only be made of an entity that exists");
		if (!entity.IsValid())
			return nullptr;

		Ref<Prefab> prefab(new Prefab());
		prefab->m_Root = prefab->m_Scene->CopyEntity(entity);
		return prefab;
	}

	Ref<Prefab> Prefab::Deserialize(std::string_view text, std::string_view name)
	{
		Ref<Prefab> prefab(new Prefab());
		prefab->m_Root = SceneSerializer::DeserializePrefab(*prefab->m_Scene, text, name);
		if (prefab->m_Root == entt::null)
			return nullptr;

		return prefab;
	}

	std::string Prefab::Serialize() const
	{
		return SceneSerializer::SerializePrefab(*m_Scene, m_Root);
	}

	bool Prefab::Save(const std::filesystem::path& file) const
	{
		return FileSystem::WriteFileText(file, Serialize());
	}

	Entity Prefab::Instantiate(Scene& scene, Entity parent) const
	{
		return scene.CopyEntity(Entity(m_Root, m_Scene.get()), parent);
	}

	const std::string& Prefab::GetName() const
	{
		return Entity(m_Root, m_Scene.get()).GetName();
	}

	size_t Prefab::GetEntityCount() const
	{
		return m_Scene->GetEntityCount();
	}

}
