#pragma once

#include "Strata/Core/Buffer.h"

#include <chrono>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace Strata {

	/// Helpers for reading and writing files on disk.
	///
	/// All functions report failure through their return value, or through the error code
	/// that they are given, and never throw. Text is UTF-8.
	/// Writes are atomic: data goes to a temporary file that replaces the target once complete,
	/// so an interrupted save cannot leave a truncated scene or project file behind.
	///
	/// Changes of files wait for other programs that have the files open for a moment (see
	/// RetryTime). The engine renames, copies and deletes files through these functions, not
	/// through std::filesystem.
	class FileSystem
	{
	public:
		/// How long a change of files is made again while another program keeps it from being
		/// made. Windows refuses to rename, replace or delete a file that another program has
		/// open without sharing it for that, and to rename a directory while any file below it
		/// is open, however it was opened. Virus scanners, search indexers and the clients of
		/// cloud storage open new and changed files for a moment, which the functions that
		/// change files wait for, up to this long. Changes that would replace a read-only file
		/// or a directory, which Windows refuses for good, are not waited for. Other systems
		/// make these changes while files are open.
		static constexpr std::chrono::milliseconds RetryTime{ 2000 };

		/// Reads a whole file. Returns no value when @p filepath is not a file or cannot be
		/// read; an empty file yields an empty buffer.
		static std::optional<Buffer> ReadFileBinary(const std::filesystem::path& filepath);
		/// Reads a whole file as UTF-8 text. A leading byte order mark is removed. Returns no
		/// value when @p filepath is not a file or cannot be read.
		static std::optional<std::string> ReadFileText(const std::filesystem::path& filepath);

		/// Atomically writes @p data to @p filepath, creating parent directories as needed.
		/// Logs an error when it fails.
		static bool WriteFileBinary(const std::filesystem::path& filepath, std::span<const uint8_t> data);
		/// Atomically writes UTF-8 @p text to @p filepath, creating parent directories as needed.
		/// Logs an error when it fails.
		static bool WriteFileText(const std::filesystem::path& filepath, std::string_view text);

		/// Whether anything, a file or a directory, is at @p path. False as well when that cannot
		/// be found out, such as below a directory that cannot be read.
		static bool Exists(const std::filesystem::path& path);
		/// Whether @p path is a directory. False when nothing is there or that cannot be found out.
		static bool IsDirectory(const std::filesystem::path& path);
		/// Whether @p path is a regular file, not a directory or a device. False when nothing is
		/// there or that cannot be found out.
		static bool IsFile(const std::filesystem::path& path);
		/// Creates a directory and all of its parents. Succeeds when it already exists. Logs an
		/// error when it fails.
		static bool CreateDirectories(const std::filesystem::path& path);
		/// Deletes a file or a directory with everything inside it. Succeeds when nothing
		/// existed. Logs an error when it fails.
		static bool Remove(const std::filesystem::path& path);
		/// Copies a file or a directory tree, overwriting existing files. Logs an error when it
		/// fails.
		static bool Copy(const std::filesystem::path& from, const std::filesystem::path& to);
		/// Moves or renames a file or directory, creating the parent directories of @p to as
		/// needed. Logs an error when it fails.
		static bool Move(const std::filesystem::path& from, const std::filesystem::path& to);

		/// Renames @p from to @p to as std::filesystem::rename does. Reports failures through
		/// @p error and logs nothing, for callers that say themselves what failed.
		static void Rename(const std::filesystem::path& from, const std::filesystem::path& to, std::error_code& error);
		/// Copies the file @p from to @p to, where nothing may be yet, as
		/// std::filesystem::copy_file does without options. Reports failures like Rename.
		static void CopyNewFile(const std::filesystem::path& from, const std::filesystem::path& to, std::error_code& error);
		/// Deletes the file, link or empty directory @p path as std::filesystem::remove does:
		/// nothing at the path is no failure. Reports failures like Rename.
		static void RemoveEntry(const std::filesystem::path& path, std::error_code& error);
		/// Deletes @p path with everything below it as std::filesystem::remove_all does:
		/// nothing at the path is no failure. Reports failures like Rename.
		static void RemoveTree(const std::filesystem::path& path, std::error_code& error);

		/// Lists the regular files below @p directory, sorted, as paths relative to it.
		static std::vector<std::filesystem::path> ListFiles(const std::filesystem::path& directory, bool recursive);

		/// Converts a path to a UTF-8 string with forward slashes.
		static std::string ToString(const std::filesystem::path& path);
		/// Converts a UTF-8 string to a path.
		static std::filesystem::path ToPath(std::string_view utf8);

		/// Full path of the running executable.
		static std::filesystem::path GetExecutablePath();
		/// Directory containing the running executable.
		static std::filesystem::path GetExecutableDirectory();

		/// The directory where applications keep files of the user that are their own, such
		/// as logs: the local application data of Windows, "~/Library/Application Support"
		/// on macOS, and on Linux "$XDG_DATA_HOME" or else "~/.local/share". Returns an empty
		/// path when the user has none. The directory may not exist yet.
		static std::filesystem::path GetUserDataDirectory();
	};

}
