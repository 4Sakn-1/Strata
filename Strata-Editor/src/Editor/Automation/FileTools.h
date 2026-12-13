#pragma once

#include <cstddef>

namespace Strata {

	class EditorAutomation;

	/// The tools that list, read, write, import, rename, move and delete the asset files of the
	/// project, through EditorLayer: list_files, read_file, write_file, import_files,
	/// create_folder, rename_file, move_file, delete_file and refresh_files.
	class FileTools
	{
	public:
		/// The most entries that list_files gives back at once.
		static constexpr size_t MaxListedEntries = 2000;
		/// The largest file that read_file gives back: 1 MiB of text, or 4 MiB of other bytes
		/// in Base64.
		static constexpr size_t MaxTextSize = 1024 * 1024;
		static constexpr size_t MaxBinarySize = 4 * 1024 * 1024;

		/// Offers the tools through @p automation.
		static void Add(EditorAutomation& automation);
	};

}
