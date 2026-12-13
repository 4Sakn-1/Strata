#pragma once

#include "Editor/ComponentTitles.h"
#include "Editor/EntitySnapshot.h"

#include <Strata/Core/Assert.h>
#include <Strata/Core/Base.h>
#include <Strata/Core/UUID.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Strata {

	class Scene;

	/// A scene opened in the editor: the scene, the file it is kept in, the entity that is
	/// selected and the history of its changes, which can be undone and redone.
	///
	/// Every change of the scene goes through it and becomes one step of the history. The
	/// functions below make one step each; changes that tools make to entities themselves,
	/// such as the properties panel to the components it shows, are recorded between
	/// BeginChange and EndChange. Only files that are renamed or moved take the references
	/// of the scene along without a step (see FollowAsset). Entities that are passed in have
	/// to be entities of the scene. The scene itself does not run: games play copies of it.
	class EditorScene
	{
	public:
		/// How many steps the history keeps. Older ones are forgotten.
		static constexpr size_t MaxHistory = 500;

		/// A new scene that is in no file yet, with a camera to look through it and no changes.
		EditorScene();
		/// A scene that was loaded from the file at the asset path @p path, without changes.
		EditorScene(const Ref<Scene>& scene, std::string_view path);

		EditorScene(const EditorScene&) = delete;
		EditorScene& operator=(const EditorScene&) = delete;

		/// Opens the scene file at an asset path of the active project. Returns null and logs
		/// an error when it cannot be loaded (see SceneSerializer::Load).
		static Scope<EditorScene> Open(std::string_view path);

		/// The scene that is edited. Change it through the functions below, or between
		/// BeginChange and EndChange, so that every change is a step of the history.
		const Ref<Scene>& GetScene() const { return m_Scene; }
		/// The asset path of the file of the scene, as the asset source spells it. Empty for a
		/// scene that has not been saved.
		const std::string& GetPath() const { return m_Path; }
		/// The name of the file of the scene without its extension, or "Untitled".
		std::string GetName() const;

		/// Writes the scene into its file. Returns false and logs an error when it has none
		/// yet, or as SaveAs does.
		bool Save();
		/// Whether @p path can be the asset path of a scene file: it is an asset path (see
		/// AssetPath::Normalize), it ends in SceneSerializer::FileExtension, and each of its
		/// parts is a name that the files of the assets can have (see ProjectFiles::IsValidName).
		static bool IsScenePath(std::string_view path);

		/// Writes the scene into the file at an asset path of the active project, which
		/// becomes its file. Returns false and logs an error when no project is active or it
		/// is an exported one, when the path is not that of a scene file (with the extension
		/// SceneSerializer::FileExtension, see IsScenePath) or when the file cannot be written.
		bool SaveAs(std::string_view path);
		/// Whether the scene has changes that its file does not have: the history is not where
		/// it was when the scene was last saved or opened. A new scene has changes once it is
		/// changed, and a scene whose file was deleted, or no longer holds it (OnFileOutdated),
		/// has them whatever it holds.
		bool HasUnsavedChanges() const;

		/// Says that the file of the scene is now at the asset path @p path, as the asset
		/// source spells it, with the same contents: changes stay as they are.
		void OnFileMoved(std::string_view path);
		/// Says that the file of the scene was deleted: the scene has no file, and what it holds
		/// is unsaved.
		void OnFileDeleted();
		/// Says that the file of the scene no longer holds the scene as it was saved: what the
		/// scene holds is unsaved. Calling it for a scene without a file is a mistake of the
		/// caller.
		void OnFileOutdated();
		/// Has the components of the scene, and those that its history keeps to undo and redo
		/// its steps, refer to the folder or file at @p to where they refer to the one at
		/// @p from, or to something in it (see AssetReferences). That is no step of the history
		/// and leaves the scene as saved as it was: its file is to follow the move as well.
		/// Returns whether anything referred to @p from.
		bool FollowAsset(std::string_view from, std::string_view to);

		/// The selected entity. Not valid when none is selected or when it no longer exists.
		Entity GetSelectedEntity() const;
		/// Selects an entity; one that is not valid selects none. Selecting is not a change.
		void SelectEntity(Entity entity);

		/// Creates an entity, the last child of @p parent or without one the last root, and
		/// selects it.
		Entity CreateEntity(std::string_view name = "Entity", Entity parent = Entity());
		/// Destroys an entity and everything below it.
		void DestroyEntity(Entity entity);
		/// Copies an entity and everything below it, as Scene::DuplicateEntity does: the copy
		/// comes right after the entity. Selects the copy and returns it.
		Entity DuplicateEntity(Entity entity);
		/// Moves an entity under @p parent, or among the roots without one, to the place
		/// @p index among its siblings there; a place past the end is the end. The entity stays
		/// where it is in the world (see Entity::SetParent). Returns false and changes nothing
		/// when @p parent is the entity or below it.
		bool MoveEntity(Entity entity, Entity parent, size_t index);
		/// Gives an entity a new name (see Entity::SetName).
		void RenameEntity(Entity entity, std::string_view name);
		/// Switches an entity on or off (see Entity::SetActive).
		void SetEntityActive(Entity entity, bool active);
		/// Adds a component that the entity does not have yet, with its defaults.
		template<OptionalComponent T>
		T& AddComponent(Entity entity)
		{
			VerifyEntity(entity, "AddComponent");
			ST_VERIFY(!entity.HasComponent<T>(), "The entity '{0}' has a {1} component already", entity.GetName(), ComponentName<T>);
			BeginStep(std::string("Add ") + ComponentTitle<T>, entity);
			T& component = entity.AddComponent<T>();
			EndChange();
			return component;
		}
		/// Removes a component that the entity has.
		template<OptionalComponent T>
		void RemoveComponent(Entity entity)
		{
			VerifyEntity(entity, "RemoveComponent");
			ST_VERIFY(entity.HasComponent<T>(), "The entity '{0}' has no {1} component", entity.GetName(), ComponentName<T>);
			BeginStep(std::string("Remove ") + ComponentTitle<T>, entity);
			entity.RemoveComponent<T>();
			EndChange();
		}
		/// The light that reaches every lit sprite (see Scene::SetAmbientColor).
		void SetAmbientColor(const glm::vec3& color);
		/// Puts a copy of the prefab at an asset path into the scene, as the last child of
		/// @p parent or the last root, and selects it. Returns an entity that is not valid,
		/// and changes nothing, when the prefab cannot be loaded; AssetManager says why.
		Entity InstantiatePrefab(std::string_view path, Entity parent = Entity());
		/// The same as the last root, with the copy of the root of the prefab at @p position in
		/// the world, which has to be finite.
		Entity InstantiatePrefab(std::string_view path, const glm::vec2& position);
		/// The same below @p parent, with the copy of the root at @p position in the space of
		/// the parent: X and Y of its translation are those of @p position.
		Entity InstantiatePrefab(std::string_view path, Entity parent, const glm::vec2& position);
		/// Creates an entity that draws the texture at an asset path, named after its file, as
		/// the last root at @p position in the world, which has to be finite, and selects it.
		/// When the texture can be loaded, the sprite has its shape, with its longer side one
		/// world unit long (see SpriteRendererComponent::PixelsPerUnit); otherwise AssetManager
		/// says why, and the sprite keeps PixelsPerUnit at 0: one unit wide and high.
		Entity CreateSprite(std::string_view texturePath, const glm::vec2& position);

		/// Starts a change that a tool makes to entities itself. It becomes one step of the
		/// history, named @p name, when EndChange finds that it changed anything. The entities
		/// it changes have to be recorded with one of the functions below before they change.
		/// Starting a change while one is open is a mistake of the caller.
		void BeginChange(std::string_view name);
		/// Records the state of an entity before the open change changes it. Only the first
		/// record of an entity counts.
		void Record(Entity entity);
		/// The same for an entity whose state before the change was taken already.
		void Record(const EntitySnapshot& before);
		/// Records an entity and everything below it.
		void RecordHierarchy(Entity root);
		/// Records an entity that the open change created, and everything below it, which it
		/// created along with it.
		void RecordCreated(Entity entity);
		/// Records the ambient color of the scene before the open change changes it.
		void RecordAmbientColor();
		/// Ends the open change. Ending a change when none is open is a mistake of the caller.
		void EndChange();
		/// Whether a change is open.
		bool IsChanging() const { return m_Change.has_value(); }

		/// Whether the history has a step that Undo can go back through.
		bool CanUndo() const { return !m_Undo.empty(); }
		/// Whether a step was undone that Redo can make again. A new step forgets the steps
		/// that were undone.
		bool CanRedo() const { return !m_Redo.empty(); }
		/// The names of the steps that Undo and Redo would go through. Empty when there is none.
		std::string_view GetUndoName() const;
		/// The name of the step that Redo would go through. Empty when there is none.
		std::string_view GetRedoName() const;
		/// Undoes the last step of the history, or redoes the last one undone. A change that
		/// is open ends first. Does nothing when there is no such step.
		void Undo();
		/// Makes the last step that was undone again, as Undo describes.
		void Redo();
	private:
		struct Step
		{
			std::string Name;
			std::vector<EntityChange> Entities;
			std::optional<glm::vec3> AmbientColorBefore;
			std::optional<glm::vec3> AmbientColorAfter;
			uint64_t ID = 0;
		};

		struct OpenChange
		{
			std::string Name;
			std::vector<EntityChange> Entities;
			// The place of every entity in Entities, by its identifier.
			std::unordered_map<UUID, size_t> Recorded;
			std::optional<glm::vec3> AmbientColorBefore;
		};

		// Ends a change that is open, then begins one that records @p entity.
		void BeginStep(std::string_view name, Entity entity);
		Entity Instantiate(std::string_view path, Entity parent, const std::optional<glm::vec2>& position);
		void VerifyEntity(Entity entity, const char* function) const;
		void Apply(const Step& step, ChangeDirection direction);
		// The identifier of the step that brought the scene into the state it is in.
		uint64_t GetCurrentStepID() const;
	private:
		Ref<Scene> m_Scene;
		std::string m_Path;
		UUID m_Selection = UUID::Null();

		std::optional<OpenChange> m_Change;
		std::vector<Step> m_Undo;
		std::vector<Step> m_Redo;
		uint64_t m_NextStepID = 1;
		// The step whose state the oldest step of m_Undo starts from: 0 for the state the
		// scene was opened in, otherwise one that was forgotten.
		uint64_t m_FirstStepID = 0;
		uint64_t m_SavedStepID = 0;
	};

}
