#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	/// A list of the directories and files of a directory of the computer, drawn into the
	/// window of ImGui that is open, such as a dialog. The user goes from directory to
	/// directory, up with a button or anywhere by typing a path, and selects a file or a
	/// directory.
	class FileBrowser
	{
	public:
		/// What the user selects.
		enum class Mode
		{
			File = 0, ///< A file with one of the extensions of the browser.
			Directory ///< A directory. Files are not listed.
		};

		/// A browser that lists files with one of @p extensions (with the dot, in lower case;
		/// none lists every file), or only directories, starting in the current directory.
		explicit FileBrowser(Mode mode, std::vector<std::string> extensions = {});

		/// Goes to @p directory. Returns false, and stays where it is, when that is not a
		/// directory.
		bool SetDirectory(const std::filesystem::path& directory);
		/// The directory the browser shows, as an absolute path. Empty when the current
		/// directory could not be found at first and none was set since.
		const std::filesystem::path& GetDirectory() const { return m_Directory; }

		/// What the user selected, with the whole path: a file, or in Mode::Directory a
		/// directory, which is the one the browser shows until the user selects one in it.
		/// Empty when nothing is selected.
		std::filesystem::path GetSelection() const;

		/// Draws the browser, @p height pixels high. Returns true in the frame in which the
		/// user chose the selection by double-clicking it.
		bool Draw(float height);
	private:
		struct Entry
		{
			std::string Name;
			bool IsDirectory = false;
		};

		// Lists the directory again: what is in it, and whether it can be read.
		void Refresh();
	private:
		Mode m_Mode;
		std::vector<std::string> m_Extensions;
		std::filesystem::path m_Directory;
		std::vector<Entry> m_Entries;
		// The name of the selected entry, empty for none.
		std::string m_Selected;
		// What the field of the path holds while it is not being edited: the directory.
		std::string m_PathText;
		bool m_Readable = true;
	};

}
