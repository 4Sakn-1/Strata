#include "Editor/ContentBrowserPanel.h"

#include "Editor/AssetFiles.h"
#include "Editor/EditorLayer.h"
#include "Editor/EditorScene.h"
#include "Editor/UI.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetPath.h>
#include <Strata/Project/Project.h>

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cfloat>

namespace Strata {

	namespace {

		constexpr const char* c_MenuName = "##ContentMenu";
		constexpr const char* c_DeleteDialogTitle = "Delete Asset";
		constexpr const char* c_NewFolderName = "New Folder";

		// What the icon of an entry looks like, by what it is.
		ImU32 GetIconColor(const ProjectFiles::Entry& entry)
		{
			if (entry.IsFolder)
				return IM_COL32(220, 170, 70, 255);
			if (EditorScene::IsScenePath(entry.Path))
				return IM_COL32(120, 210, 110, 255);
			if (UI::HasExtension(entry.Path, AssetFiles::PrefabExtensions))
				return IM_COL32(90, 140, 240, 255);
			if (UI::HasExtension(entry.Path, AssetFiles::TextureExtensions))
				return IM_COL32(90, 190, 230, 255);
			if (UI::HasExtension(entry.Path, AssetFiles::ScriptExtensions))
				return IM_COL32(240, 205, 80, 255);
			if (UI::HasExtension(entry.Path, AssetFiles::AudioExtensions))
				return IM_COL32(210, 120, 210, 255);
			return IM_COL32(160, 160, 160, 255);
		}

		// An icon the size of the font in front of the name of an entry: a folder with a tab,
		// or a sheet in the color of the kind of the file.
		void DrawIcon(const ProjectFiles::Entry& entry)
		{
			const float size = ImGui::GetFontSize();
			const float margin = std::max(1.0f, size * 0.12f);
			const ImVec2 corner = ImGui::GetCursorScreenPos();
			ImDrawList& drawList = *ImGui::GetWindowDrawList();
			const ImU32 color = GetIconColor(entry);
			if (entry.IsFolder)
			{
				drawList.AddRectFilled(ImVec2(corner.x + margin, corner.y + margin), ImVec2(corner.x + size * 0.5f, corner.y + margin * 3.0f), color, margin);
				drawList.AddRectFilled(ImVec2(corner.x + margin, corner.y + margin * 2.0f), ImVec2(corner.x + size - margin, corner.y + size - margin), color, margin);
			}
			else
			{
				drawList.AddRectFilled(ImVec2(corner.x + margin * 2.0f, corner.y + margin), ImVec2(corner.x + size - margin * 2.0f, corner.y + size - margin), color, margin);
			}
			ImGui::Dummy(ImVec2(size, size));
			ImGui::SameLine();
		}

	}

	void ContentBrowserPanel::OnImGuiRender(EditorLayer& editor, bool& open)
	{
		if (!open)
			return;

		if (!ImGui::Begin(Title, &open))
		{
			ImGui::End();
			return;
		}

		const Ref<Project>& project = editor.GetProject();
		if (m_Project.expired() || m_Project.lock() != project)
		{
			m_Project = project;
			m_Folder.clear();
			m_Selection.clear();
			m_Renaming.clear();
			m_Deleting.clear();
			m_Listed = false;
		}
		if (!m_Listed || m_Generation != AssetManager::GetGeneration())
			List();

		std::function<void()> operation;
		DrawPath(editor, operation);
		ImGui::Separator();

		if (ImGui::BeginChild("##Entries"))
		{
			bool openMenu = false;
			for (const ProjectFiles::Entry& entry : m_Entries)
			{
				ImGui::PushID(entry.Path.c_str());
				DrawEntry(editor, entry, operation);
				if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && entry.Path != m_Renaming)
				{
					m_Selection = entry.Path;
					m_MenuPath = entry.Path;
					openMenu = true;
				}
				ImGui::PopID();
			}

			// Below the entries: a click selects nothing, the right button opens the menu of the
			// folder and a drop moves what is dropped into the folder.
			ImVec2 size = ImGui::GetContentRegionAvail();
			size.x = std::max(size.x, 1.0f);
			size.y = std::max(size.y, ImGui::GetTextLineHeightWithSpacing());
			ImGui::InvisibleButton("##Below", size);
			if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
				m_Selection.clear();
			if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
			{
				m_MenuPath.clear();
				openMenu = true;
			}
			AcceptMoves(editor, m_Folder, operation);

			if (openMenu)
				ImGui::OpenPopup(c_MenuName);
			DrawMenu(editor, operation);
		}
		ImGui::EndChild();

		DrawDeleteDialog(editor, operation);
		ImGui::End();

		if (operation)
			operation();
	}

	bool ContentBrowserPanel::SetFolder(std::string_view folder)
	{
		if (!ProjectFiles::IsFolder(folder))
			return false;

		m_Folder = ProjectFiles::GetCanonicalPath(folder);
		m_Selection.clear();
		m_Renaming.clear();
		m_Listed = false;
		return true;
	}

	void ContentBrowserPanel::BeginRename()
	{
		if (m_Selection.empty())
			return;

		m_Renaming = m_Selection;
		m_NewName = AssetPath::GetFileName(m_Selection);
		m_FocusRename = true;
	}

	void ContentBrowserPanel::List()
	{
		// A folder that went away leaves the asset directory to show.
		if (!ProjectFiles::IsFolder(m_Folder))
			m_Folder.clear();
		else
			m_Folder = ProjectFiles::GetCanonicalPath(m_Folder);

		m_Entries = ProjectFiles::List(m_Folder);
		const auto isListed = [this](const std::string& path)
		{
			return std::any_of(m_Entries.begin(), m_Entries.end(), [&](const ProjectFiles::Entry& entry) { return entry.Path == path; });
		};
		if (!isListed(m_Selection))
			m_Selection.clear();
		if (!isListed(m_Renaming))
			m_Renaming.clear();

		m_Generation = AssetManager::GetGeneration();
		m_Listed = true;
	}

	void ContentBrowserPanel::DrawPath(EditorLayer& editor, std::function<void()>& operation)
	{
		if (ImGui::Button("Assets"))
			operation = [this] { SetFolder({}); };
		AcceptMoves(editor, {}, operation);

		size_t start = 0;
		while (start < m_Folder.size())
		{
			const size_t end = std::min(m_Folder.find('/', start), m_Folder.size());
			const std::string path = m_Folder.substr(0, end);
			const std::string name = m_Folder.substr(start, end - start);

			ImGui::SameLine();
			ImGui::TextUnformatted("/");
			ImGui::SameLine();
			ImGui::PushID(path.c_str());
			if (ImGui::Button(name.c_str()))
				operation = [this, path] { SetFolder(path); };
			AcceptMoves(editor, path, operation);
			ImGui::PopID();

			start = end + 1;
		}
	}

	void ContentBrowserPanel::DrawEntry(EditorLayer& editor, const ProjectFiles::Entry& entry, std::function<void()>& operation)
	{
		if (entry.Path == m_Renaming)
		{
			DrawRenameField(editor, entry, operation);
			return;
		}

		DrawIcon(entry);
		if (ImGui::Selectable(entry.Name.c_str(), entry.Path == m_Selection, ImGuiSelectableFlags_AllowDoubleClick))
		{
			m_Selection = entry.Path;
			if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
			{
				if (entry.IsFolder)
					operation = [this, path = entry.Path] { SetFolder(path); };
				else if (EditorScene::IsScenePath(entry.Path))
					operation = [&editor, path = entry.Path] { editor.RequestOpenScene(path); };
			}
		}

		if (entry.IsFolder)
		{
			AcceptMoves(editor, entry.Path, operation);
		}
		else if (ImGui::BeginDragDropSource())
		{
			ImGui::SetDragDropPayload(UI::AssetPayload, entry.Path.data(), entry.Path.size());
			ImGui::TextUnformatted(entry.Name.c_str());
			ImGui::EndDragDropSource();
		}
	}

	void ContentBrowserPanel::DrawRenameField(EditorLayer& editor, const ProjectFiles::Entry& entry, std::function<void()>& operation)
	{
		DrawIcon(entry);
		if (m_FocusRename)
		{
			ImGui::SetKeyboardFocusHere();
			m_FocusRename = false;
		}
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputText("##Rename", &m_NewName, ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);

		// Enter and a click elsewhere take the name, Escape keeps the old one.
		if (!ImGui::IsItemDeactivated())
			return;

		m_Renaming.clear();
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || m_NewName == entry.Name)
			return;

		operation = [this, &editor, path = entry.Path, name = m_NewName]
		{
			const std::string renamed = editor.RenameAsset(path, name);
			if (!renamed.empty())
				m_Selection = renamed;
		};
	}

	void ContentBrowserPanel::DrawMenu(EditorLayer& editor, std::function<void()>& operation)
	{
		if (!ImGui::BeginPopup(c_MenuName))
			return;

		if (!m_MenuPath.empty())
		{
			if (EditorScene::IsScenePath(m_MenuPath) && ImGui::MenuItem("Open Scene"))
				operation = [&editor, path = m_MenuPath] { editor.RequestOpenScene(path); };
			if (ImGui::MenuItem("Rename"))
				BeginRename();
			if (ImGui::MenuItem("Delete..."))
			{
				m_Deleting = m_MenuPath;
				m_AskDelete = true;
			}
			ImGui::Separator();
		}

		if (ImGui::MenuItem(c_NewFolderName))
		{
			operation = [this, &editor]
			{
				const std::string folder = editor.CreateFolder(m_Folder, ProjectFiles::GetUniqueName(m_Folder, c_NewFolderName));
				m_Listed = false;
				if (folder.empty())
					return;

				m_Selection = folder;
				BeginRename();
			};
		}
		if (ImGui::MenuItem("Refresh"))
			operation = [] { AssetManager::Refresh(); };
		ImGui::EndPopup();
	}

	void ContentBrowserPanel::DrawDeleteDialog(EditorLayer& editor, std::function<void()>& operation)
	{
		if (m_AskDelete)
		{
			ImGui::OpenPopup(c_DeleteDialogTitle);
			m_AskDelete = false;
		}

		ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetWorkCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		if (!ImGui::BeginPopupModal(c_DeleteDialogTitle, nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize))
			return;

		const bool isFolder = ProjectFiles::IsFolder(m_Deleting);
		ImGui::Text("'%s' will be deleted%s.", m_Deleting.c_str(), isFolder ? ", with everything in it" : "");
		ImGui::TextUnformatted("This cannot be undone.");
		ImGui::Separator();
		if (ImGui::Button("Delete"))
		{
			operation = [&editor, path = m_Deleting] { editor.DeleteAsset(path); };
			m_Deleting.clear();
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			m_Deleting.clear();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	void ContentBrowserPanel::AcceptMoves(EditorLayer& editor, const std::string& folder, std::function<void()>& operation)
	{
		const std::string path = UI::AcceptAssetDrop({});
		if (path.empty())
			return;

		operation = [this, &editor, path, folder]
		{
			editor.MoveAsset(path, folder);
			m_Listed = false;
		};
	}

}
