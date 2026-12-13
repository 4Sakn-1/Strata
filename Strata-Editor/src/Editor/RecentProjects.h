#pragma once

#include <cstddef>
#include <filesystem>
#include <vector>

namespace Strata {

	/// The project files that the editor opened last, newest first, which its menu File and
	/// its welcome window offer to open again. The list is kept in a file of its own (see
	/// EditorSpecification::RecentProjectsFile): it is read when the object is made, and
	/// written whenever it changes.
	class RecentProjects
	{
	public:
		/// How many projects the list holds at most. The oldest fall off its end.
		static constexpr size_t MaxCount = 10;
		/// The version of the file that this build writes, and the newest that it reads.
		static constexpr int Version = 1;

		/// A list kept in @p file, read from it now. A missing file is an empty list, and so
		/// is a file that cannot be read as such a list, after an error; the list replaces it
		/// when it changes. Entries of the file that are no paths are left out with a
		/// warning. An empty path keeps the list only while the object lives.
		explicit RecentProjects(std::filesystem::path file = {});

		/// Puts @p projectFile at the top of the list as an absolute path, and takes it from
		/// where it was in the list before. Returns false when the list cannot be saved,
		/// after an error; the list changes all the same.
		bool Add(const std::filesystem::path& projectFile);
		/// Takes @p projectFile off the list. Returns false when the list cannot be saved.
		bool Remove(const std::filesystem::path& projectFile);
		/// Empties the list. Returns false when the list cannot be saved.
		bool Clear();

		/// The project files, newest first, with absolute paths.
		const std::vector<std::filesystem::path>& GetProjectFiles() const { return m_ProjectFiles; }
		/// The file the list is kept in, or an empty path.
		const std::filesystem::path& GetFile() const { return m_File; }
	private:
		void Load();
		bool Save() const;
		// Where @p projectFile is in the list, or the end of it.
		std::vector<std::filesystem::path>::iterator Find(const std::filesystem::path& projectFile);
	private:
		std::filesystem::path m_File;
		std::vector<std::filesystem::path> m_ProjectFiles;
	};

}
