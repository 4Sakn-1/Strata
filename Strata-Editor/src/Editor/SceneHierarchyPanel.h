#pragma once

#include <Strata/Core/UUID.h>
#include <Strata/Scene/Entity.h>

#include <cstdint>
#include <functional>
#include <unordered_set>
#include <vector>

namespace Strata {

	class EditorScene;
	class Scene;

	/// The window of the editor that lists the entities of the scene in the order of its
	/// hierarchy, each below its parent. The user selects entities there with the mouse or
	/// the keys of lists, opens and closes them with the arrow keys, moves them in the
	/// hierarchy by dragging them onto others, and creates, copies and deletes them with the
	/// menu of the right mouse button. Prefabs dropped on it are put into the scene. An entity
	/// that is selected elsewhere is shown: the entities above it open and the list scrolls to
	/// it. A list wider than the window, as that of a deep hierarchy is, scrolls sideways.
	class SceneHierarchyPanel
	{
	public:
		/// A line of the list: an entity and how it is shown.
		struct Row
		{
			Entity Handle;
			UUID ID = UUID::Null();
			/// How many entities are above it.
			uint32_t Depth = 0;
			bool HasChildren = false;
			/// Whether it and everything above it is active. Lines of entities that are not
			/// are dimmed.
			bool ActiveInHierarchy = true;
		};

		/// The title of the window.
		static constexpr const char* Title = "Hierarchy";

		/// Draws the window while @p open is true; its close button sets it to false.
		void OnImGuiRender(EditorScene& scene, bool& open);

		/// The lines that the panel lists for @p scene when the entities that @p open names
		/// are open: the roots, and below every entity that is listed and open its children,
		/// in the order of the hierarchy. Hierarchies of any depth are gone through without
		/// recursion.
		static std::vector<Row> ListRows(Scene& scene, const std::unordered_set<UUID>& open);
	private:

		// What a drop on a line asks for.
		enum class DropPlace
		{
			Before = 0,
			Into,
			After
		};

		// A line that the list brings into sight.
		struct Reveal
		{
			UUID Entity = UUID::Null();
			// Where the line goes when the window does not show all of it, from the top of the
			// window (0) to its bottom (1).
			float Place = 0.5f;
			// How many more frames bring it into sight, from the next that draws the list on.
			uint32_t Frames = 0;
		};

		// How wide the line of a row is: its indent, its arrow and its name.
		static float GetLineWidth(const Row& row);

		void DrawRow(EditorScene& scene, const Row& row, bool reveal, std::function<void()>& operation);
		void AcceptDrops(EditorScene& scene, const Row* row, std::function<void()>& operation);
		void DrawMenu(EditorScene& scene, std::function<void()>& operation);
		// Moves the selection with the keys of lists: Up and Down by a line, Page Up and Page
		// Down by as many as fit into the window, Home and End to the first and the last.
		// Right opens the selected entity and then goes to its first child; Left closes it and
		// then goes to its parent. A selection that a closed entity hides is taken to be on
		// the line of that entity.
		void MoveSelection(EditorScene& scene);
	private:
		// The scene the panel showed last: what it keeps belongs to that one.
		const Scene* m_Scene = nullptr;
		// The entities whose children are listed.
		std::unordered_set<UUID> m_Open;
		std::vector<Row> m_Rows;
		// Whether the list was wider than the window in the last frame, which has the window
		// scroll sideways in this one.
		bool m_Wide = false;
		// The selection that the panel last saw: another one is revealed.
		UUID m_LastSelection = UUID::Null();
		// The line of the selection, which the list brings into sight when the selection
		// changes and when the keys open the entity of the line.
		Reveal m_Reveal;
		// The entity of the menu of the right mouse button; none for the menu of the window.
		UUID m_MenuEntity = UUID::Null();
	};

}
