#include "Editor/EditorScene.h"

#include "Editor/ProjectFiles.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetPath.h>
#include <Strata/Asset/AssetSource.h>
#include <Strata/Core/Assert.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Log.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Texture.h>
#include <Strata/Scene/AssetReferences.h>
#include <Strata/Scene/Prefab.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_set>
#include <utility>

namespace Strata {

	namespace {

		// What the scene remembers as saved when no state of its history is in a file. Steps
		// count up from 1 and never reach it.
		constexpr uint64_t c_NoSavedStep = UINT64_MAX;

		// The places of entities among their siblings, found by going through each list of
		// siblings once: a change can hold a great many entities of one list.
		class SiblingPlaces
		{
		public:
			explicit SiblingPlaces(Scene& scene)
				: m_Scene(scene)
			{
			}

			size_t Get(Entity entity)
			{
				const Entity parent = entity.GetParent();
				const UUID key = parent ? parent.GetUUID() : UUID::Null();
				if (m_Listed.insert(key).second)
				{
					const std::vector<Entity> siblings = parent ? parent.GetChildren() : m_Scene.GetRootEntities();
					for (size_t i = 0; i < siblings.size(); i++)
						m_Places[siblings[i].GetUUID()] = i;
				}
				return m_Places.at(entity.GetUUID());
			}
		private:
			Scene& m_Scene;
			std::unordered_set<UUID> m_Listed;
			std::unordered_map<UUID, size_t> m_Places;
		};

	}

	EditorScene::EditorScene()
		: m_Scene(CreateRef<Scene>())
	{
		m_Scene->CreateEntity("Main Camera").AddComponent<CameraComponent>();
	}

	EditorScene::EditorScene(const Ref<Scene>& scene, std::string_view path)
		: m_Scene(scene), m_Path(path)
	{
		ST_VERIFY(m_Scene, "An EditorScene needs a scene");
	}

	Scope<EditorScene> EditorScene::Open(std::string_view path)
	{
		const Ref<Scene> scene = SceneSerializer::Load(path);
		if (!scene)
			return nullptr;

		// The scene could be loaded, so the asset source of the active project has its file.
		return CreateScope<EditorScene>(scene, AssetManager::GetSource()->GetCanonicalPath(path));
	}

	std::string EditorScene::GetName() const
	{
		return m_Path.empty() ? std::string("Untitled") : AssetPath::GetStem(m_Path);
	}

	bool EditorScene::Save()
	{
		if (m_Path.empty())
		{
			ST_ERROR("The scene '{0}' has no file yet: it has to be saved under a name first", GetName());
			return false;
		}

		return SaveAs(m_Path);
	}

	bool EditorScene::IsScenePath(std::string_view path)
	{
		const std::string normalized = AssetPath::Normalize(path);
		if (normalized.empty() || AssetPath::GetExtension(normalized) != SceneSerializer::FileExtension)
			return false;

		// The names of the folders and the file are those that SaveAs can write.
		const std::string_view parts = normalized;
		for (size_t start = 0; start <= parts.size();)
		{
			const size_t end = std::min(parts.find('/', start), parts.size());
			if (!ProjectFiles::IsValidName(parts.substr(start, end - start)))
				return false;
			start = end + 1;
		}
		return true;
	}

	bool EditorScene::SaveAs(std::string_view path)
	{
		if (m_Change)
			EndChange();

		const Ref<Project>& project = Project::GetActive();
		if (!project || project->IsPacked())
		{
			ST_ERROR("The scene '{0}' cannot be saved: no project is open that it could be saved into", GetName());
			return false;
		}

		const std::string normalized = AssetPath::Normalize(path);
		if (!IsScenePath(normalized))
		{
			ST_ERROR("The scene '{0}' cannot be saved as '{1}': that is not the asset path of a scene file, which ends in {2}", GetName(), path, SceneSerializer::FileExtension);
			return false;
		}

		// Into the folders and the file that are there, as the disk spells them: a file system
		// that tells case apart would otherwise get a second file of the same asset path.
		const std::string text = SceneSerializer::Serialize(*m_Scene);
		const std::string written = ProjectFiles::Write(normalized, std::span<const uint8_t>((const uint8_t*)text.data(), text.size()));
		if (written.empty())
			return false;

		m_Path = written;
		m_SavedStepID = GetCurrentStepID();
		return true;
	}

	bool EditorScene::HasUnsavedChanges() const
	{
		return m_Change.has_value() || GetCurrentStepID() != m_SavedStepID;
	}

	void EditorScene::OnFileMoved(std::string_view path)
	{
		ST_VERIFY(!m_Path.empty(), "EditorScene::OnFileMoved: the scene '{0}' has no file", GetName());
		ST_VERIFY(IsScenePath(path), "EditorScene::OnFileMoved: '{0}' is not the path of a scene file", path);
		m_Path = path;
	}

	void EditorScene::OnFileDeleted()
	{
		m_Path.clear();
		// No state of the history is in a file now.
		m_SavedStepID = c_NoSavedStep;
	}

	void EditorScene::OnFileOutdated()
	{
		ST_VERIFY(!m_Path.empty(), "EditorScene::OnFileOutdated: the scene '{0}' has no file", GetName());
		m_SavedStepID = c_NoSavedStep;
	}

	bool EditorScene::FollowAsset(std::string_view from, std::string_view to)
	{
		bool changed = AssetReferences::Follow(*m_Scene, from, to) > 0;
		const auto follow = [&](std::vector<EntityChange>& changes)
		{
			for (EntityChange& change : changes)
			{
				if (change.Before && change.Before->FollowAsset(from, to))
					changed = true;
				if (change.After && change.After->FollowAsset(from, to))
					changed = true;
			}
		};
		for (Step& step : m_Undo)
			follow(step.Entities);
		for (Step& step : m_Redo)
			follow(step.Entities);
		if (m_Change)
			follow(m_Change->Entities);
		return changed;
	}

	Entity EditorScene::GetSelectedEntity() const
	{
		if (m_Selection == UUID::Null())
			return Entity();

		return m_Scene->FindEntity(m_Selection);
	}

	void EditorScene::SelectEntity(Entity entity)
	{
		if (!entity)
		{
			m_Selection = UUID::Null();
			return;
		}

		VerifyEntity(entity, "SelectEntity");
		m_Selection = entity.GetUUID();
	}

	Entity EditorScene::CreateEntity(std::string_view name, Entity parent)
	{
		if (parent)
			VerifyEntity(parent, "CreateEntity");

		if (m_Change)
			EndChange();

		BeginChange(fmt::format("Create {0}", name));
		const Entity entity = m_Scene->CreateEntity(name);
		if (parent)
			entity.SetParent(parent, false);
		RecordCreated(entity);
		EndChange();

		SelectEntity(entity);
		return entity;
	}

	void EditorScene::DestroyEntity(Entity entity)
	{
		VerifyEntity(entity, "DestroyEntity");
		if (m_Change)
			EndChange();

		BeginChange(fmt::format("Delete {0}", entity.GetName()));
		RecordHierarchy(entity);
		m_Scene->DestroyEntity(entity);
		EndChange();
	}

	Entity EditorScene::DuplicateEntity(Entity entity)
	{
		VerifyEntity(entity, "DuplicateEntity");
		if (m_Change)
			EndChange();

		BeginChange(fmt::format("Duplicate {0}", entity.GetName()));
		const Entity copy = m_Scene->DuplicateEntity(entity);
		RecordCreated(copy);
		EndChange();

		SelectEntity(copy);
		return copy;
	}

	bool EditorScene::MoveEntity(Entity entity, Entity parent, size_t index)
	{
		VerifyEntity(entity, "MoveEntity");
		if (parent)
		{
			VerifyEntity(parent, "MoveEntity");
			if (parent == entity || parent.IsDescendantOf(entity))
				return false;
		}

		BeginStep(fmt::format("Move {0}", entity.GetName()), entity);
		entity.SetParent(parent, true);
		entity.SetSiblingIndex(index);
		EndChange();
		return true;
	}

	void EditorScene::RenameEntity(Entity entity, std::string_view name)
	{
		BeginStep(fmt::format("Rename {0}", entity.GetName()), entity);
		entity.SetName(name);
		EndChange();
	}

	void EditorScene::SetEntityActive(Entity entity, bool active)
	{
		BeginStep(fmt::format("{0} {1}", active ? "Activate" : "Deactivate", entity.GetName()), entity);
		entity.SetActive(active);
		EndChange();
	}

	void EditorScene::SetAmbientColor(const glm::vec3& color)
	{
		if (m_Change)
			EndChange();

		BeginChange("Change Ambient Color");
		RecordAmbientColor();
		m_Scene->SetAmbientColor(color);
		EndChange();
	}

	Entity EditorScene::InstantiatePrefab(std::string_view path, Entity parent)
	{
		if (parent)
			VerifyEntity(parent, "InstantiatePrefab");

		return Instantiate(path, parent, std::nullopt);
	}

	Entity EditorScene::InstantiatePrefab(std::string_view path, const glm::vec2& position)
	{
		return InstantiatePrefab(path, Entity(), position);
	}

	Entity EditorScene::InstantiatePrefab(std::string_view path, Entity parent, const glm::vec2& position)
	{
		ST_VERIFY(std::isfinite(position.x) && std::isfinite(position.y), "EditorScene::InstantiatePrefab needs a finite position");
		if (parent)
			VerifyEntity(parent, "InstantiatePrefab");

		return Instantiate(path, parent, position);
	}

	Entity EditorScene::CreateSprite(std::string_view texturePath, const glm::vec2& position)
	{
		ST_VERIFY(std::isfinite(position.x) && std::isfinite(position.y), "EditorScene::CreateSprite needs a finite position");
		const std::string stem = AssetPath::GetStem(texturePath);
		const std::string name = stem.empty() ? std::string("Sprite") : stem;
		const Ref<Texture2D> texture = AssetManager::Get<Texture2D>(texturePath);

		if (m_Change)
			EndChange();

		BeginChange(fmt::format("Create {0}", name));
		const Entity entity = m_Scene->CreateEntity(name);
		glm::vec3& translation = entity.GetComponent<TransformComponent>().Translation;
		translation.x = position.x;
		translation.y = position.y;
		SpriteRendererComponent& sprite = entity.AddComponent<SpriteRendererComponent>();
		sprite.Texture = AssetRef<Texture2D>(texturePath);
		if (texture)
			sprite.PixelsPerUnit = (float)std::max(texture->GetWidth(), texture->GetHeight());
		RecordCreated(entity);
		EndChange();

		SelectEntity(entity);
		return entity;
	}

	void EditorScene::BeginChange(std::string_view name)
	{
		ST_VERIFY(!m_Change, "EditorScene::BeginChange cannot start a change while another one is open");
		m_Change.emplace();
		m_Change->Name = name;
	}

	void EditorScene::Record(Entity entity)
	{
		VerifyEntity(entity, "Record");
		ST_VERIFY(m_Change, "EditorScene::Record needs a change that is open");
		if (!m_Change->Recorded.contains(entity.GetUUID()))
			Record(EntitySnapshot::Capture(entity));
	}

	void EditorScene::Record(const EntitySnapshot& before)
	{
		ST_VERIFY(m_Change, "EditorScene::Record needs a change that is open");
		if (!m_Change->Recorded.try_emplace(before.ID, m_Change->Entities.size()).second)
			return;

		EntityChange& change = m_Change->Entities.emplace_back();
		change.ID = before.ID;
		change.Before = before;
	}

	void EditorScene::RecordHierarchy(Entity root)
	{
		VerifyEntity(root, "RecordHierarchy");
		ST_VERIFY(m_Change, "EditorScene::RecordHierarchy needs a change that is open");

		// In the order of the hierarchy, without recursion: each entity with its place among
		// its siblings, which the walk knows.
		std::vector<std::pair<Entity, size_t>> pending = { { root, root.GetSiblingIndex() } };
		while (!pending.empty())
		{
			const auto [entity, index] = pending.back();
			pending.pop_back();

			if (!m_Change->Recorded.contains(entity.GetUUID()))
				Record(EntitySnapshot::Capture(entity, index));

			for (size_t child = entity.GetChildCount(); child > 0; child--)
				pending.emplace_back(entity.GetChild(child - 1), child - 1);
		}
	}

	void EditorScene::RecordCreated(Entity entity)
	{
		VerifyEntity(entity, "RecordCreated");
		ST_VERIFY(m_Change, "EditorScene::RecordCreated needs a change that is open");

		std::vector<Entity> pending = { entity };
		while (!pending.empty())
		{
			const Entity created = pending.back();
			pending.pop_back();

			if (m_Change->Recorded.try_emplace(created.GetUUID(), m_Change->Entities.size()).second)
				m_Change->Entities.emplace_back().ID = created.GetUUID();

			for (size_t child = created.GetChildCount(); child > 0; child--)
				pending.push_back(created.GetChild(child - 1));
		}
	}

	void EditorScene::RecordAmbientColor()
	{
		ST_VERIFY(m_Change, "EditorScene::RecordAmbientColor needs a change that is open");
		if (!m_Change->AmbientColorBefore)
			m_Change->AmbientColorBefore = m_Scene->GetAmbientColor();
	}

	void EditorScene::EndChange()
	{
		ST_VERIFY(m_Change, "EditorScene::EndChange needs a change that is open");
		OpenChange change = std::move(*m_Change);
		m_Change.reset();

		Step step;
		step.Name = std::move(change.Name);

		SiblingPlaces places(*m_Scene);
		for (EntityChange& entityChange : change.Entities)
		{
			if (const Entity entity = m_Scene->FindEntity(entityChange.ID))
				entityChange.After = EntitySnapshot::Capture(entity, places.Get(entity));

			if (entityChange.Before != entityChange.After)
				step.Entities.push_back(std::move(entityChange));
		}

		if (change.AmbientColorBefore && *change.AmbientColorBefore != m_Scene->GetAmbientColor())
		{
			step.AmbientColorBefore = change.AmbientColorBefore;
			step.AmbientColorAfter = m_Scene->GetAmbientColor();
		}

		if (step.Entities.empty() && !step.AmbientColorAfter)
			return;

		step.ID = m_NextStepID++;
		m_Undo.push_back(std::move(step));
		m_Redo.clear();

		if (m_Undo.size() > MaxHistory)
		{
			m_FirstStepID = m_Undo.front().ID;
			m_Undo.erase(m_Undo.begin());
		}
	}

	std::string_view EditorScene::GetUndoName() const
	{
		return m_Undo.empty() ? std::string_view() : std::string_view(m_Undo.back().Name);
	}

	std::string_view EditorScene::GetRedoName() const
	{
		return m_Redo.empty() ? std::string_view() : std::string_view(m_Redo.back().Name);
	}

	void EditorScene::Undo()
	{
		if (m_Change)
			EndChange();

		if (m_Undo.empty())
			return;

		Step step = std::move(m_Undo.back());
		m_Undo.pop_back();
		Apply(step, ChangeDirection::Undo);
		m_Redo.push_back(std::move(step));
	}

	void EditorScene::Redo()
	{
		if (m_Change)
			EndChange();

		if (m_Redo.empty())
			return;

		Step step = std::move(m_Redo.back());
		m_Redo.pop_back();
		Apply(step, ChangeDirection::Redo);
		m_Undo.push_back(std::move(step));
	}

	Entity EditorScene::Instantiate(std::string_view path, Entity parent, const std::optional<glm::vec2>& position)
	{
		const Ref<Prefab> prefab = AssetManager::Get<Prefab>(path);
		if (!prefab)
			return Entity();

		if (m_Change)
			EndChange();

		BeginChange(fmt::format("Instantiate {0}", prefab->GetName()));
		const Entity instance = prefab->Instantiate(*m_Scene, parent);
		if (position)
		{
			glm::vec3& translation = instance.GetComponent<TransformComponent>().Translation;
			translation.x = position->x;
			translation.y = position->y;
		}
		RecordCreated(instance);
		EndChange();

		SelectEntity(instance);
		return instance;
	}

	void EditorScene::BeginStep(std::string_view name, Entity entity)
	{
		VerifyEntity(entity, "BeginStep");
		if (m_Change)
			EndChange();

		BeginChange(name);
		Record(entity);
	}

	void EditorScene::VerifyEntity(Entity entity, const char* function) const
	{
		ST_VERIFY(entity.IsValid() && entity.GetScene() == m_Scene.get(), "EditorScene::{0} needs an entity of its scene", function);
	}

	void EditorScene::Apply(const Step& step, ChangeDirection direction)
	{
		ApplyEntityChanges(*m_Scene, step.Entities, direction);
		if (step.AmbientColorAfter)
			m_Scene->SetAmbientColor(direction == ChangeDirection::Undo ? *step.AmbientColorBefore : *step.AmbientColorAfter);
	}

	uint64_t EditorScene::GetCurrentStepID() const
	{
		return m_Undo.empty() ? m_FirstStepID : m_Undo.back().ID;
	}

}
