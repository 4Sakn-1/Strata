#pragma once

#include "Strata/Core/Buffer.h"

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Strata {

	/// Writes an asset pack: a single file holding all the asset files of an exported game.
	///
	/// A pack is read back with AssetSource::OpenPack. Every file in it carries a checksum,
	/// so a damaged pack is noticed instead of feeding corrupt data to the game.
	class AssetPackWriter
	{
	public:
		/// Adds a file from disk under the asset path @p path. The file is read when the pack
		/// is written. Returns false and logs an error when the path is not a valid asset
		/// path or is already in the pack.
		bool AddFile(std::string_view path, const std::filesystem::path& file);

		/// Adds a file from memory under the asset path @p path. Fails like AddFile.
		bool AddData(std::string_view path, std::span<const uint8_t> data);

		/// Number of files added so far.
		size_t GetFileCount() const { return m_Entries.size(); }

		/// Writes the pack, replacing an existing file. The file appears under its name only
		/// once it is complete. Returns false and logs an error when a source file cannot be
		/// read or the pack cannot be written.
		bool Write(const std::filesystem::path& packFile) const;
	private:
		bool AddEntry(std::string_view path, const std::filesystem::path& file, Buffer data);
		bool WriteContents(const std::filesystem::path& file, const std::filesystem::path& packFile) const;
	private:
		/// A file of the pack: read from File when the pack is written, or held in Data.
		struct Entry
		{
			std::string Path;
			std::filesystem::path File; // Empty when the entry holds its data
			Buffer Data;
		};

		std::vector<Entry> m_Entries;
		// Key of a path (see AssetPath::ToKey) -> index of its entry
		std::unordered_map<std::string, size_t> m_Keys;
	};

}
