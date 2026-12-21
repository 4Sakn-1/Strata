#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Core/Buffer.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	/// A place asset files are read from: a directory while a game is being made, an asset
	/// pack once it has been exported. Code that loads assets does not know the difference.
	///
	/// Files are named by asset paths (see AssetPath), so lookups ignore the case of ASCII
	/// letters and accept either kind of slash. All functions may be called from any thread.
	class AssetSource
	{
	public:
		virtual ~AssetSource() = default;

		/// Whether a file exists.
		virtual bool Exists(std::string_view path) const = 0;

		/// The path as the source spells it ("Textures/Player.png" for "textures\player.PNG").
		/// Empty when the file does not exist.
		virtual std::string GetCanonicalPath(std::string_view path) const = 0;

		/// Reads a whole file. Returns no value and logs an error when the file does not
		/// exist or cannot be read. An empty file yields an empty buffer.
		virtual std::optional<Buffer> Read(std::string_view path) const = 0;

		/// Reads a whole file as UTF-8 text. A leading byte order mark is removed. Fails like
		/// Read.
		std::optional<std::string> ReadText(std::string_view path) const;

		/// Whether a file exists now. Unlike Exists, a directory looks at the disk instead of
		/// at what it listed when it was opened or last refreshed, so a file that another
		/// program wrote since is found and one it removed is not. The file found is the one
		/// that a refresh would list, also of files whose paths differ only by case (see
		/// OpenDirectory). Logs nothing.
		virtual bool ExistsNow(std::string_view path) const { return Exists(path); }

		/// Reads a whole file as it is now, looked up like ExistsNow. Returns no value without
		/// logging anything when the file does not exist; returns no value and logs an error
		/// when it exists but cannot be read. An empty file yields an empty buffer.
		virtual std::optional<Buffer> ReadNow(std::string_view path) const;

		/// The canonical paths of all files in @p directory and the directories below it,
		/// sorted without regard to case. An empty @p directory lists every file. Nothing is
		/// listed for a directory that does not exist.
		virtual std::vector<std::string> List(std::string_view directory = {}) const = 0;

		/// Looks for files that were added or removed since the source was opened or last
		/// refreshed. Sources that cannot change do nothing.
		virtual void Refresh() {}

		/// What the source is, for log messages: the directory or the pack file.
		virtual std::string GetName() const = 0;

		/// Reads the files below @p directory. Hidden files and directories (names starting
		/// with a dot) and Python's __pycache__ directories are not assets, and neither are
		/// files whose names are not valid asset paths. Of files whose paths differ only by
		/// case, which a case-sensitive file system can hold, the source keeps the one whose
		/// path comes first byte by byte ("Data/a.json" before "data/a.json") and logs an
		/// error for each of the others, whenever it lists them. Returns null and logs an
		/// error when the directory does not exist.
		static Ref<AssetSource> OpenDirectory(const std::filesystem::path& directory);

		/// Reads the files stored in an asset pack written by AssetPackWriter. Returns null
		/// and logs an error when the file is missing or damaged.
		static Ref<AssetSource> OpenPack(const std::filesystem::path& packFile);
	};

}
