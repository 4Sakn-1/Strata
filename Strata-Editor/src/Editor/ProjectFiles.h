#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	/// The folders and files of the asset directory of the active project, as the editor
	/// shows and changes them. Folders and files are named by asset paths (see AssetPath), and
	/// the empty path is the asset directory itself. Names that differ only in case name the
	/// same file, as they do for asset sources.
	///
	/// The import settings of a file (see AssetMetadata) go wherever the file goes and are not
	/// listed themselves. Neither are the files and folders that asset sources do not read:
	/// those whose names start with a dot, Python's __pycache__ and names that cannot be asset
	/// paths.
	///
	/// The functions that import, write, rename, move and delete files have AssetManager look
	/// at the asset directory again (AssetManager::Refresh), which also forgets loaded assets;
	/// a new folder holds no files to look at. Write replaces the contents of the file that it
	/// names, and nothing else replaces anything. They do not change what refers to the files,
	/// such as scenes. Calling any function while no project is active, or an exported one, is
	/// a mistake of the caller.
	class ProjectFiles
	{
	public:
		/// A folder or a file.
		struct Entry
		{
			std::string Name;
			/// The asset path, as the disk spells it.
			std::string Path;
			bool IsFolder = false;
		};

		/// What the Write of several files writes into one of them.
		struct FileContents
		{
			/// The asset path of the file.
			std::string Path;
			/// The bytes that the file is to hold.
			std::string Data;
		};

		/// The folders and files directly inside the folder @p folder: the folders first, then
		/// the files, each in the order of their names without regard to case. Empty when
		/// there is no such folder.
		static std::vector<Entry> List(std::string_view folder);
		/// Whether @p path names a folder. The empty path does: it is the asset directory.
		static bool IsFolder(std::string_view path);
		/// The asset path of a folder or file as the disk spells it ("Textures/Player.png" for
		/// "textures\player.PNG"). Empty when there is none.
		static std::string GetCanonicalPath(std::string_view path);

		/// Whether @p name can be the name of a folder or a file that is listed: one part of
		/// an asset path that does not start with a dot, is not __pycache__ and does not name
		/// import settings.
		static bool IsValidName(std::string_view name);
		/// A name for something new in the folder @p folder: @p name when nothing there has it,
		/// import settings included, otherwise @p name with the first free number from 2 on
		/// before its extension ("Box 2.png").
		static std::string GetUniqueName(std::string_view folder, std::string_view name);

		/// Creates a folder named @p name in the folder @p parent. Returns its asset path, or
		/// an empty string after logging an error when @p parent is no folder, @p name is no
		/// valid name, something has that name already or the folder cannot be created.
		static std::string CreateFolder(std::string_view parent, std::string_view name);
		/// Gives the folder or file at @p path the name @p name, which may differ from the old
		/// one only in case. Returns the new asset path, or an empty string after logging an
		/// error when there is nothing at @p path, it is the asset directory, @p name is no
		/// valid name, something else has that name or the disk refuses.
		static std::string Rename(std::string_view path, std::string_view name);
		/// Moves the folder or file at @p path into the folder @p folder, under the name it
		/// has. Returns the new asset path, or an empty string after logging an error when
		/// either is missing, @p path is the asset directory, @p folder is @p path or inside
		/// it, something in @p folder has that name or the disk refuses.
		static std::string Move(std::string_view path, std::string_view folder);
		/// Copies the file or directory @p source of the computer into the folder @p folder,
		/// with the import settings next to a file, under its name or, when that is taken,
		/// the name GetUniqueName gives. Returns the asset path of the copy, or an empty
		/// string after logging an error when @p source is neither a file nor a directory,
		/// its name is no valid name, @p folder is no folder, the asset directory is inside
		/// @p source or the copy cannot be made, which leaves no part of it behind.
		static std::string Import(const std::filesystem::path& source, std::string_view folder);
		/// Writes @p contents into the file at @p path, in place of what it held, with the
		/// folders on its way that are not there yet. A file whose name differs only in case
		/// is the same file. Returns the asset path of the file as the disk spells it, or an
		/// empty string after logging an error when @p path is no asset path whose parts are
		/// all valid names, something other than a folder is on its way, a folder is at its
		/// place, import settings of a file that is gone are where those of a new file would
		/// be, or the file cannot be written, which leaves no new folder behind.
		static std::string Write(std::string_view path, std::span<const uint8_t> contents);
		/// Writes several files as the Write of one file does, one after another, and has
		/// AssetManager look at the asset directory again only once, after the last. Returns
		/// the asset paths of the files as the disk spells them, in the order of @p files,
		/// with an empty string for each that could not be written, for which an error was
		/// logged.
		static std::vector<std::string> Write(std::span<const FileContents> files);
		/// Deletes the file at @p path, or the folder there with everything in it, for good.
		/// Returns false after logging an error when there is nothing at @p path, it is the
		/// asset directory or the disk refuses.
		static bool Remove(std::string_view path);
	private:
		// The Write of one file, without a look at the asset directory.
		static std::string WriteFile(std::string_view path, std::span<const uint8_t> contents);
	};

}
