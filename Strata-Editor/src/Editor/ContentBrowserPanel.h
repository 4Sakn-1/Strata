#pragma once

#include "Editor/ProjectFiles.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	class EditorLayer;
	class Project;

	/// The window of the editor that shows the folders and files of the assets of the project,
	/// one folder at a time, under a path of the folders above it. Files are dragged from it
	/// onto fields, the view and the hierarchy, and onto folders and the path to move them
	/// there. A double click opens a folder or a scene. The menu of the right mouse button
	/// creates folders, renames, deletes after asking, and looks at the files again
	/// (AssetManager::Refresh): files that other programs add show up then.
	class ContentBrowserPanel
	{
	public:
		/// The title of the window.
		static constexpr const char* Title = "Content";

		/// Draws the window for the open project of @p editor while @p open is true; its close
		/// button sets it to false. The panel starts at the asset directory of every project.
		void OnImGuiRender(EditorLayer& editor, bool& open);

		/// The asset path of the folder that is shown, as the disk spells it: empty for the
		/// asset directory.
		const std::string& GetFolder() const { return m_Folder; }
		/// Shows the folder at @p folder. Returns false, and stays where it is, when there is
		/// no such folder.
		bool SetFolder(std::string_view folder);
		/// The asset path of the selected folder or file, or an empty string.
		const std::string& GetSelection() const { return m_Selection; }
		/// Starts giving the selected folder or file another name in the list. Nothing
		/// happens while nothing is selected.
		void BeginRename();
	private:
		void List();
		void DrawPath(EditorLayer& editor, std::function<void()>& operation);
		void DrawEntry(EditorLayer& editor, const ProjectFiles::Entry& entry, std::function<void()>& operation);
		void DrawRenameField(EditorLayer& editor, const ProjectFiles::Entry& entry, std::function<void()>& operation);
		void DrawMenu(EditorLayer& editor, std::function<void()>& operation);
		void DrawDeleteDialog(EditorLayer& editor, std::function<void()>& operation);
		// Takes asset files dropped on the last item into the folder @p folder.
		void AcceptMoves(EditorLayer& editor, const std::string& folder, std::function<void()>& operation);
	private:
		// The project that the panel showed last: what it keeps belongs to that one. Held
		// weakly, so that another project is never taken for it.
		std::weak_ptr<Project> m_Project;
		std::string m_Folder;
		std::vector<ProjectFiles::Entry> m_Entries;
		// The generation of AssetManager that the list was made for: it is made again when the
		// files may have changed.
		uint64_t m_Generation = 0;
		bool m_Listed = false;

		std::string m_Selection;
		// The path of the entry of the menu of the right mouse button: empty for the folder.
		std::string m_MenuPath;
		// The path of the entry that is being renamed, and its name as it is typed.
		std::string m_Renaming;
		std::string m_NewName;
		bool m_FocusRename = false;
		// What waits for the user to say whether it is deleted.
		std::string m_Deleting;
		bool m_AskDelete = false;
	};

}
