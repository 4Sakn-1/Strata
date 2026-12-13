#include "Editor/SceneHierarchyPanel.h"

#include "Editor/AssetFiles.h"
#include "Editor/EditorScene.h"
#include "Editor/Shortcuts.h"
#include "Editor/UI.h"

#include <Strata/Scene/Scene.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_set>

namespace Strata {

	namespace {

		// Where on a line a drop counts as one before or after its entity, as parts of its
		// height from the top and from the bottom. Between them it goes into the entity.
		constexpr float c_DropEdge = 0.25f;

		// How many of the frames that draw the list bring a line into sight: the first, and the
		// next, as the scrollbars that a change of the list brings come a frame later and can
		// cover the line.
		constexpr uint32_t c_RevealFrames = 2;

		// The entity that the payload of a drag of an entity names, if it is one of the scene.
		Entity GetDraggedEntity(Scene& scene, const ImGuiPayload& payload)
		{
			if (payload.DataSize != sizeof(uint64_t))
				return Entity();

			uint64_t id = 0;
			std::memcpy(&id, payload.Data, sizeof(id));
			return scene.FindEntity(UUID(id));
		}

		// The asset path of a prefab that is dragged, if the payload is one.
		std::string GetDraggedPrefab(const ImGuiPayload& payload)
		{
			std::string path((const char*)payload.Data, (size_t)payload.DataSize);
			return UI::HasExtension(path, AssetFiles::PrefabExtensions) ? path : std::string();
		}

	}

	void SceneHierarchyPanel::OnImGuiRender(EditorScene& editorScene, bool& open)
	{
		Scene& scene = *editorScene.GetScene();
		if (m_Scene != &scene)
		{
			m_Scene = &scene;
			m_Open.clear();
			m_LastSelection = UUID::Null();
			m_MenuEntity = UUID::Null();
			m_Reveal = {};
		}

		// An entity selected elsewhere is shown: what is above it opens, and the list brings
		// its line into sight. One that is no longer selected is not brought into sight.
		const Entity selected = editorScene.GetSelectedEntity();
		const UUID selection = selected ? selected.GetUUID() : UUID::Null();
		if (m_Reveal.Entity != selection)
			m_Reveal = {};
		if (selection != m_LastSelection && selected)
		{
			for (Entity parent = selected.GetParent(); parent; parent = parent.GetParent())
				m_Open.insert(parent.GetUUID());
			m_Reveal = { selection, 0.5f, c_RevealFrames };
		}
		m_LastSelection = selection;

		if (!open)
			return;

		// The keyboard navigation of ImGui would scroll a list wider than the window back to
		// its left edge with every arrow key, as the lines are as wide as the list, and only
		// moves a frame over the lines: the arrow keys move the selection instead.
		//
		// The window scrolls sideways when the list was wider than it in the last frame, as
		// ImGui decides on its scrollbars from the last frame as well. Were it always allowed
		// to, the area below the list, which is as wide as the window, would bring up the
		// horizontal scrollbar for a frame whenever the vertical one came and made the window
		// narrower than that area was.
		const bool wide = m_Wide;
		ImGuiWindowFlags flags = ImGuiWindowFlags_NoNavInputs;
		if (wide)
			flags |= ImGuiWindowFlags_HorizontalScrollbar;
		if (!ImGui::Begin(Title, &open, flags))
		{
			ImGui::End();
			return;
		}

		m_Rows = ListRows(scene, m_Open);

		// The list is as wide as its widest line, of which only those in sight are drawn.
		const float windowWidth = ImGui::GetContentRegionAvail().x;
		float listWidth = 0.0f;
		for (const Row& row : m_Rows)
			listWidth = std::max(listWidth, GetLineWidth(row));
		m_Wide = listWidth > windowWidth;

		// What changes the scene is done once the list is drawn, which goes through it.
		std::function<void()> operation;

		ImGuiListClipper clipper;
		clipper.Begin((int)m_Rows.size());
		const bool reveal = m_Reveal.Frames > 0;
		if (reveal)
		{
			const auto row = std::find_if(m_Rows.begin(), m_Rows.end(), [&](const Row& candidate)
			{
				return candidate.ID == m_Reveal.Entity;
			});
			if (row != m_Rows.end())
				clipper.IncludeItemByIndex((int)(row - m_Rows.begin()));
		}
		while (clipper.Step())
		{
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
				DrawRow(editorScene, m_Rows[(size_t)i], reveal && m_Rows[(size_t)i].ID == m_Reveal.Entity, operation);
		}
		clipper.End();
		if (reveal)
			m_Reveal.Frames--;

		if (ImGui::IsWindowFocused() && !ImGui::IsAnyItemActive())
			MoveSelection(editorScene);

		// Below the entities: a click selects none, the right button opens the menu of the
		// window and a drop puts what is dropped at the end of the roots. As wide as a list
		// that is wider than the window, it has the window scroll as far as the list reaches.
		// A list that is wider than the window while the window has no horizontal scrollbar
		// gets one in the next frame, which takes its height from the window: the area leaves
		// it that height already, as it would otherwise be higher than the window is then and
		// bring up the vertical scrollbar for a frame.
		ImVec2 size = ImGui::GetContentRegionAvail();
		size.x = std::max(m_Wide ? listWidth : size.x, 1.0f);
		if (m_Wide && !ImGui::GetCurrentWindow()->ScrollbarX)
			size.y -= ImGui::GetStyle().ScrollbarSize;
		size.y = std::max(size.y, ImGui::GetTextLineHeightWithSpacing());
		ImGui::InvisibleButton("##Below", size);
		if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
		{
			editorScene.SelectEntity(Entity());
			m_LastSelection = UUID::Null();
		}
		if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
		{
			m_MenuEntity = UUID::Null();
			ImGui::OpenPopup("##EntityMenu");
		}
		AcceptDrops(editorScene, nullptr, operation);

		DrawMenu(editorScene, operation);
		ImGui::End();

		if (operation)
			operation();
	}

	std::vector<SceneHierarchyPanel::Row> SceneHierarchyPanel::ListRows(Scene& scene, const std::unordered_set<UUID>& open)
	{
		std::vector<Row> rows;

		// Without recursion: hierarchies can be deeper than the call stack.
		std::vector<Row> pending;
		const std::vector<Entity> roots = scene.GetRootEntities();
		for (auto root = roots.rbegin(); root != roots.rend(); ++root)
			pending.push_back({ *root });

		while (!pending.empty())
		{
			Row row = pending.back();
			pending.pop_back();

			row.ID = row.Handle.GetUUID();
			row.ActiveInHierarchy = row.ActiveInHierarchy && row.Handle.IsActive();
			const std::vector<Entity> children = row.Handle.GetChildren();
			row.HasChildren = !children.empty();
			rows.push_back(row);

			if (!row.HasChildren || !open.contains(row.ID))
				continue;

			for (auto child = children.rbegin(); child != children.rend(); ++child)
				pending.push_back({ *child, UUID::Null(), row.Depth + 1, false, row.ActiveInHierarchy });
		}

		return rows;
	}

	float SceneHierarchyPanel::GetLineWidth(const Row& row)
	{
		return (float)row.Depth * ImGui::GetStyle().IndentSpacing + ImGui::GetTreeNodeToLabelSpacing() + ImGui::CalcTextSize(row.Handle.GetName().c_str()).x;
	}

	void SceneHierarchyPanel::DrawRow(EditorScene& scene, const Row& row, bool reveal, std::function<void()>& operation)
	{
		const bool wasOpen = m_Open.contains(row.ID);
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_NoTreePushOnOpen;
		if (row.ID == m_LastSelection)
			flags |= ImGuiTreeNodeFlags_Selected;
		if (!row.HasChildren)
			flags |= ImGuiTreeNodeFlags_Leaf;

		const float indent = (float)row.Depth * ImGui::GetStyle().IndentSpacing;
		if (indent > 0.0f)
			ImGui::Indent(indent);
		const float lineStart = ImGui::GetCursorScreenPos().x;
		if (!row.ActiveInHierarchy)
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));

		ImGui::SetNextItemOpen(wasOpen);
		const bool isOpen = ImGui::TreeNodeEx((const void*)(uintptr_t)(uint64_t)row.ID, flags, "%s", row.Handle.GetName().c_str());

		if (!row.ActiveInHierarchy)
			ImGui::PopStyleColor();
		if (indent > 0.0f)
			ImGui::Unindent(indent);

		if (reveal)
		{
			// The window shows the line whole: its height, and of its width the arrow and the
			// name. Sideways, the line then starts a level in, so that the arrow of its parent,
			// which says where it belongs, is in sight as well.
			const ImDrawList& drawList = *ImGui::GetWindowDrawList();
			const ImVec2 clipMin = drawList.GetClipRectMin();
			const ImVec2 clipMax = drawList.GetClipRectMax();
			if (ImGui::GetItemRectMin().y < clipMin.y || ImGui::GetItemRectMax().y > clipMax.y)
				ImGui::SetScrollHereY(m_Reveal.Place);

			const float lineEnd = lineStart - indent + GetLineWidth(row);
			if (lineStart < clipMin.x || lineEnd > clipMax.x)
				ImGui::SetScrollX((float)(row.Depth > 0 ? row.Depth - 1 : 0) * ImGui::GetStyle().IndentSpacing);
		}

		if (isOpen != wasOpen)
		{
			if (isOpen)
				m_Open.insert(row.ID);
			else
				m_Open.erase(row.ID);
		}
		else if (ImGui::IsItemClicked(ImGuiMouseButton_Left) || ImGui::IsItemClicked(ImGuiMouseButton_Right))
		{
			// Selected right away, so that the list does not scroll to what was clicked.
			scene.SelectEntity(row.Handle);
			m_LastSelection = row.ID;
		}

		if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
		{
			m_MenuEntity = row.ID;
			ImGui::OpenPopup("##EntityMenu");
		}

		if (ImGui::BeginDragDropSource())
		{
			const uint64_t id = row.ID;
			ImGui::SetDragDropPayload(UI::EntityPayload, &id, sizeof(id));
			ImGui::TextUnformatted(row.Handle.GetName().c_str());
			ImGui::EndDragDropSource();
		}

		AcceptDrops(scene, &row, operation);
	}

	void SceneHierarchyPanel::AcceptDrops(EditorScene& editorScene, const Row* row, std::function<void()>& operation)
	{
		if (!ImGui::BeginDragDropTarget())
			return;

		Scene& scene = *editorScene.GetScene();
		const Entity target = row ? row->Handle : Entity();
		const ImVec2 min = ImGui::GetItemRectMin();
		const ImVec2 max = ImGui::GetItemRectMax();

		// Where on the line the mouse is says where what is dropped goes. Below the entities,
		// everything goes to the end of the roots.
		DropPlace place = DropPlace::Into;
		if (row)
		{
			const float height = std::max(max.y - min.y, 1.0f);
			const float position = (ImGui::GetMousePos().y - min.y) / height;
			if (position < c_DropEdge)
				place = DropPlace::Before;
			else if (position > 1.0f - c_DropEdge)
				place = DropPlace::After;
		}

		const ImGuiDragDropFlags flags = ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect;
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(UI::EntityPayload, flags))
		{
			const Entity dragged = GetDraggedEntity(scene, *payload);
			const bool movable = dragged && dragged != target && !(target && target.IsDescendantOf(dragged));
			if (movable)
			{
				// The parent and the place among its children that the entity goes to. The
				// place is counted without the entity, which leaves its old one first.
				Entity parent = target;
				size_t index = std::numeric_limits<size_t>::max();
				if (place != DropPlace::Into && row)
				{
					if (place == DropPlace::After && row->HasChildren && m_Open.contains(row->ID))
					{
						index = 0;
					}
					else
					{
						parent = target.GetParent();
						index = target.GetSiblingIndex() + (place == DropPlace::After ? 1 : 0);
						if (dragged.GetParent() == parent && dragged.GetSiblingIndex() < target.GetSiblingIndex())
							index--;
					}
				}

				// Lines between the entities show where it goes, a frame around one what it
				// goes into: around what the window shows of it, as lines are as wide as the
				// list, which can be wider than the window.
				ImDrawList& drawList = *ImGui::GetWindowDrawList();
				const float left = std::max(min.x, drawList.GetClipRectMin().x);
				const float right = std::min(max.x, drawList.GetClipRectMax().x);
				const ImU32 color = ImGui::GetColorU32(ImGuiCol_DragDropTarget);
				if (place == DropPlace::Before)
					drawList.AddLine(ImVec2(left, min.y), ImVec2(right, min.y), color, 2.0f);
				else if (place == DropPlace::After)
					drawList.AddLine(ImVec2(left, max.y), ImVec2(right, max.y), color, 2.0f);
				else
					drawList.AddRect(ImVec2(left, min.y), ImVec2(right, max.y), color);

				if (payload->IsDelivery())
				{
					operation = [&editorScene, dragged, parent, index]
					{
						editorScene.MoveEntity(dragged, parent, index);
					};
				}
			}
		}

		// A prefab goes into the entity it is dropped on, or among the roots.
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(UI::AssetPayload, ImGuiDragDropFlags_AcceptPeekOnly))
		{
			const std::string prefab = GetDraggedPrefab(*payload);
			if (!prefab.empty() && ImGui::AcceptDragDropPayload(UI::AssetPayload))
			{
				operation = [&editorScene, prefab, target]
				{
					editorScene.InstantiatePrefab(prefab, target);
				};
			}
		}

		ImGui::EndDragDropTarget();
	}

	void SceneHierarchyPanel::MoveSelection(EditorScene& scene)
	{
		if (m_Rows.empty() || ImGui::GetIO().KeyMods != ImGuiMod_None)
			return;

		const size_t count = m_Rows.size();
		// As many lines as fit into the window, by which the page keys move.
		const ImDrawList& drawList = *ImGui::GetWindowDrawList();
		const float height = drawList.GetClipRectMax().y - drawList.GetClipRectMin().y;
		const size_t page = std::max((size_t)(height / ImGui::GetTextLineHeightWithSpacing()), (size_t)1);

		// How many lines the keys move down or up.
		size_t down = 0;
		size_t up = 0;
		bool right = false;
		bool left = false;
		if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
			down = 1;
		else if (ImGui::IsKeyPressed(ImGuiKey_PageDown))
			down = page;
		else if (ImGui::IsKeyPressed(ImGuiKey_End))
			down = count;
		else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
			up = 1;
		else if (ImGui::IsKeyPressed(ImGuiKey_PageUp))
			up = page;
		else if (ImGui::IsKeyPressed(ImGuiKey_Home))
			up = count;
		else if (ImGui::IsKeyPressed(ImGuiKey_RightArrow))
			right = true;
		else if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
			left = true;
		else
			return;

		// The line of the selection. A selection that a closed entity hides is taken to be on
		// the line of that entity: the deepest of the listed ones that it is below.
		std::unordered_set<UUID> path;
		for (Entity entity = scene.GetSelectedEntity(); entity; entity = entity.GetParent())
			path.insert(entity.GetUUID());
		size_t index = count;
		for (size_t line = 0; line < count; line++)
		{
			if (path.contains(m_Rows[line].ID) && (index == count || m_Rows[line].Depth > m_Rows[index].Depth))
				index = line;
		}
		const bool listed = index < count;
		// Whether the line is followed by those of the children of its entity.
		const bool showsChildren = listed && index + 1 < count && m_Rows[index + 1].Depth > m_Rows[index].Depth;

		// The line to select, and where it goes when the window does not show all of it: to
		// the edge it was moved toward. Without a selection, the keys that move down start
		// above the first line and those that move up below the last.
		size_t target = index;
		float place = 0.0f;
		if (down > 0)
		{
			target = listed ? std::min(index + down, count - 1) : std::min(down, count) - 1;
			place = 1.0f;
		}
		else if (up > 0)
		{
			target = listed ? index - std::min(index, up) : count - std::min(up, count);
		}
		else if (right && showsChildren)
		{
			target = index + 1;
			place = 1.0f;
		}
		else if (right && listed && m_Rows[index].HasChildren)
		{
			// The selection stays in sight, or comes into it when the entity hid it: the
			// horizontal scrollbar that the children of the entity can bring could cover it.
			m_Open.insert(m_Rows[index].ID);
			m_Reveal = { m_LastSelection, 1.0f, c_RevealFrames };
		}
		else if (left && showsChildren)
		{
			m_Open.erase(m_Rows[index].ID);
		}
		else if (left && listed && m_Rows[index].Depth > 0)
		{
			// The parent is the nearest line above that is a level higher.
			while (m_Rows[target].Depth >= m_Rows[index].Depth)
				target--;
		}

		if (target == index)
			return;

		const Row& row = m_Rows[target];
		scene.SelectEntity(row.Handle);
		m_LastSelection = row.ID;
		m_Reveal = { row.ID, place, c_RevealFrames };
	}

	void SceneHierarchyPanel::DrawMenu(EditorScene& editorScene, std::function<void()>& operation)
	{
		if (!ImGui::BeginPopup("##EntityMenu"))
			return;

		const Entity target = m_MenuEntity != UUID::Null() ? editorScene.GetScene()->FindEntity(m_MenuEntity) : Entity();
		if (ImGui::MenuItem(target ? "Create Child" : "Create Entity"))
		{
			operation = [&editorScene, target]
			{
				editorScene.CreateEntity("Entity", target);
			};
		}

		if (target)
		{
			if (ImGui::MenuItem("Duplicate", Shortcuts::GetText(Shortcuts::Duplicate).c_str()))
			{
				operation = [&editorScene, target]
				{
					editorScene.DuplicateEntity(target);
				};
			}
			if (ImGui::MenuItem("Delete", Shortcuts::GetText(Shortcuts::Delete).c_str()))
			{
				operation = [&editorScene, target]
				{
					editorScene.DestroyEntity(target);
				};
			}
		}

		ImGui::EndPopup();
	}

}
