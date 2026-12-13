#include "stpch.h"
#include "Strata/Asset/AssetPack.h"

#include "Strata/Asset/AssetPath.h"
#include "Strata/Asset/AssetSource.h"
#include "Strata/Core/FileSystem.h"
#include "Strata/Core/UUID.h"
#include "Strata/Utils/Hash.h"

#include <fstream>
#include <map>

// Layout of an asset pack. All numbers are little-endian.
//
//   Header (40 bytes)
//     char[8]  "STRATAPK"
//     uint32   format version
//     uint32   number of files
//     uint64   offset of the file table
//     uint64   size of the file table in bytes
//     uint32   CRC-32 of the file table
//     uint32   reserved, zero
//   File contents, one after the other
//   File table, one record per file
//     uint16   length of the path in bytes
//     char[]   asset path, UTF-8
//     uint64   offset of the contents
//     uint64   size of the contents in bytes
//     uint32   CRC-32 of the contents

namespace Strata {

	namespace {

		constexpr char c_Magic[8] = { 'S', 'T', 'R', 'A', 'T', 'A', 'P', 'K' };
		constexpr uint32_t c_FormatVersion = 1;
		constexpr uint64_t c_HeaderSize = 40;
		constexpr size_t c_MaxPathLength = 1024;

		template<typename T>
		void AppendLittleEndian(std::vector<uint8_t>& output, T value)
		{
			for (size_t i = 0; i < sizeof(T); i++)
				output.push_back((uint8_t)((uint64_t)value >> (8 * i)));
		}

		// Reads little-endian values from a block of bytes without ever leaving it.
		class ByteReader
		{
		public:
			explicit ByteReader(std::span<const uint8_t> data)
				: m_Data(data)
			{
			}

			template<typename T>
			bool Read(T& value)
			{
				if (m_Data.size() - m_Position < sizeof(T))
					return false;

				uint64_t result = 0;
				for (size_t i = 0; i < sizeof(T); i++)
					result |= (uint64_t)m_Data[m_Position + i] << (8 * i);

				value = (T)result;
				m_Position += sizeof(T);
				return true;
			}

			bool ReadString(size_t length, std::string& value)
			{
				if (m_Data.size() - m_Position < length)
					return false;

				value.assign((const char*)m_Data.data() + m_Position, length);
				m_Position += length;
				return true;
			}

			bool IsAtEnd() const { return m_Position == m_Data.size(); }
		private:
			std::span<const uint8_t> m_Data;
			size_t m_Position = 0;
		};

		struct PackedFile
		{
			std::string Path;
			uint64_t Offset = 0;
			uint64_t Size = 0;
			uint32_t Crc = 0;
		};

		// Key (see AssetPath::ToKey) -> file
		using PackedFiles = std::map<std::string, PackedFile>;

		class PackAssetSource : public AssetSource
		{
		public:
			PackAssetSource(const std::filesystem::path& packFile, std::ifstream&& stream, PackedFiles&& files)
				: m_PackFile(packFile), m_Stream(std::move(stream)), m_Files(std::move(files))
			{
			}

			bool Exists(std::string_view path) const override
			{
				return m_Files.contains(AssetPath::ToKey(path));
			}

			std::string GetCanonicalPath(std::string_view path) const override
			{
				const auto it = m_Files.find(AssetPath::ToKey(path));
				return it != m_Files.end() ? it->second.Path : std::string();
			}

			std::optional<Buffer> Read(std::string_view path) const override
			{
				const auto it = m_Files.find(AssetPath::ToKey(path));
				if (it == m_Files.end())
				{
					ST_CORE_ERROR("Asset '{0}' does not exist in '{1}'", path, GetName());
					return std::nullopt;
				}

				const PackedFile& file = it->second;
				Buffer data(file.Size);
				if (file.Size > 0)
				{
					std::scoped_lock<std::mutex> lock(m_Mutex);
					m_Stream.clear();
					m_Stream.seekg((std::streamoff)file.Offset);
					m_Stream.read(data.As<char>(), (std::streamsize)file.Size);
					if ((uint64_t)m_Stream.gcount() != file.Size)
					{
						ST_CORE_ERROR("Could not read asset '{0}' from '{1}'", file.Path, GetName());
						return std::nullopt;
					}
				}

				if (Hash::Crc32(data.AsSpan()) != file.Crc)
				{
					ST_CORE_ERROR("Asset '{0}' in '{1}' is damaged: its checksum does not match", file.Path, GetName());
					return std::nullopt;
				}

				return data;
			}

			std::vector<std::string> List(std::string_view directory) const override
			{
				std::vector<std::string> result;

				std::string prefix;
				if (!AssetPath::ToKeyPrefix(directory, prefix))
					return result;

				for (auto it = m_Files.lower_bound(prefix); it != m_Files.end() && it->first.starts_with(prefix); ++it)
					result.push_back(it->second.Path);

				return result;
			}

			std::string GetName() const override
			{
				return FileSystem::ToString(m_PackFile);
			}
		private:
			std::filesystem::path m_PackFile;

			mutable std::mutex m_Mutex; // Guards the stream; the file table never changes
			mutable std::ifstream m_Stream;
			PackedFiles m_Files;
		};

		// Reads and checks the header and the file table of a pack. Returns an empty string
		// when the pack can be used and a description of the problem otherwise.
		std::string ReadFileTable(std::ifstream& stream, PackedFiles& files)
		{
			stream.seekg(0, std::ios::end);
			const std::streamoff end = stream.tellg();
			if (end < 0)
				return "its size cannot be determined";

			const uint64_t fileSize = (uint64_t)end;
			stream.seekg(0);

			uint8_t headerBytes[c_HeaderSize];
			stream.read((char*)headerBytes, (std::streamsize)c_HeaderSize);
			if ((uint64_t)stream.gcount() != c_HeaderSize)
				return "it is too small to be an asset pack";

			if (std::memcmp(headerBytes, c_Magic, sizeof(c_Magic)) != 0)
				return "it is not an asset pack";

			uint32_t version = 0, fileCount = 0, tableCrc = 0, reserved = 0;
			uint64_t tableOffset = 0, tableSize = 0;
			ByteReader header(std::span<const uint8_t>(headerBytes).subspan(sizeof(c_Magic)));
			header.Read(version);
			header.Read(fileCount);
			header.Read(tableOffset);
			header.Read(tableSize);
			header.Read(tableCrc);
			header.Read(reserved);

			if (version != c_FormatVersion)
				return fmt::format("it has format version {0}, but this build reads version {1}", version, c_FormatVersion);

			if (tableOffset < c_HeaderSize || tableOffset > fileSize || tableSize != fileSize - tableOffset)
				return "its file table is out of bounds";

			std::vector<uint8_t> table((size_t)tableSize);
			stream.seekg((std::streamoff)tableOffset);
			stream.read((char*)table.data(), (std::streamsize)tableSize);
			if ((uint64_t)stream.gcount() != tableSize)
				return "its file table cannot be read";

			if (Hash::Crc32(table) != tableCrc)
				return "the checksum of its file table does not match";

			ByteReader reader(table);
			for (uint32_t i = 0; i < fileCount; i++)
			{
				PackedFile file;
				uint16_t pathLength = 0;
				if (!reader.Read(pathLength) || !reader.ReadString(pathLength, file.Path)
					|| !reader.Read(file.Offset) || !reader.Read(file.Size) || !reader.Read(file.Crc))
				{
					return "its file table is incomplete";
				}

				if (file.Offset < c_HeaderSize || file.Offset > tableOffset || file.Size > tableOffset - file.Offset)
					return fmt::format("the file '{0}' is out of bounds", file.Path);

				std::string key = AssetPath::ToKey(file.Path);
				if (key.empty() || AssetPath::Normalize(file.Path) != file.Path)
					return fmt::format("'{0}' is not a valid asset path", file.Path);

				if (!files.emplace(std::move(key), std::move(file)).second)
					return "it contains the same file twice";
			}

			if (!reader.IsAtEnd())
				return "its file table has unexpected data at the end";

			return {};
		}

	}

	bool AssetPackWriter::AddFile(std::string_view path, const std::filesystem::path& file)
	{
		return AddEntry(path, file, Buffer());
	}

	bool AssetPackWriter::AddData(std::string_view path, std::span<const uint8_t> data)
	{
		return AddEntry(path, {}, Buffer::Copy(data));
	}

	bool AssetPackWriter::AddEntry(std::string_view path, const std::filesystem::path& file, Buffer data)
	{
		std::string normalizedPath = AssetPath::Normalize(path);
		if (normalizedPath.empty() || normalizedPath.size() > c_MaxPathLength)
		{
			ST_CORE_ERROR("Cannot add '{0}' to an asset pack: it is not a valid asset path", path);
			return false;
		}

		const auto [existing, inserted] = m_Keys.emplace(AssetPath::ToKey(normalizedPath), m_Entries.size());
		if (!inserted)
		{
			ST_CORE_ERROR("Cannot add '{0}' to an asset pack: '{1}' is already in it", path, m_Entries[existing->second].Path);
			return false;
		}

		Entry& entry = m_Entries.emplace_back();
		entry.Path = std::move(normalizedPath);
		entry.File = file;
		entry.Data = std::move(data);
		return true;
	}

	bool AssetPackWriter::Write(const std::filesystem::path& packFile) const
	{
		if (packFile.has_parent_path() && !FileSystem::CreateDirectories(packFile.parent_path()))
			return false;

		// The pack gets its name only when it is complete, so a file with that name is never
		// half written. A sibling file keeps the rename on one volume.
		std::filesystem::path temporaryFile = packFile;
		temporaryFile += "." + UUID().ToString() + ".tmp";

		if (WriteContents(temporaryFile, packFile) && FileSystem::Move(temporaryFile, packFile))
			return true;

		FileSystem::Remove(temporaryFile);
		return false;
	}

	bool AssetPackWriter::WriteContents(const std::filesystem::path& file, const std::filesystem::path& packFile) const
	{
		std::ofstream stream(file, std::ios::binary | std::ios::trunc);
		if (!stream)
		{
			ST_CORE_ERROR("Could not create the asset pack '{0}'", packFile);
			return false;
		}

		// The header is written last, when the position of the file table is known.
		std::vector<uint8_t> header((size_t)c_HeaderSize, 0);
		stream.write((const char*)header.data(), (std::streamsize)header.size());

		std::vector<uint8_t> table;
		uint64_t offset = c_HeaderSize;
		for (const Entry& entry : m_Entries)
		{
			std::optional<Buffer> fileData;
			std::span<const uint8_t> data = entry.Data.AsSpan();
			if (!entry.File.empty())
			{
				fileData = FileSystem::ReadFileBinary(entry.File);
				if (!fileData)
				{
					ST_CORE_ERROR("Could not read '{0}' for the asset pack '{1}'", entry.File, packFile);
					return false;
				}

				data = fileData->AsSpan();
			}

			if (!data.empty())
				stream.write((const char*)data.data(), (std::streamsize)data.size());

			AppendLittleEndian(table, (uint16_t)entry.Path.size());
			table.insert(table.end(), entry.Path.begin(), entry.Path.end());
			AppendLittleEndian(table, offset);
			AppendLittleEndian(table, (uint64_t)data.size());
			AppendLittleEndian(table, Hash::Crc32(data));

			offset += data.size();
		}

		if (!table.empty())
			stream.write((const char*)table.data(), (std::streamsize)table.size());

		header.clear();
		header.insert(header.end(), std::begin(c_Magic), std::end(c_Magic));
		AppendLittleEndian(header, c_FormatVersion);
		AppendLittleEndian(header, (uint32_t)m_Entries.size());
		AppendLittleEndian(header, offset);
		AppendLittleEndian(header, (uint64_t)table.size());
		AppendLittleEndian(header, Hash::Crc32(table));
		AppendLittleEndian(header, (uint32_t)0);

		stream.seekp(0);
		stream.write((const char*)header.data(), (std::streamsize)header.size());
		stream.flush();
		if (!stream)
		{
			ST_CORE_ERROR("Could not write the asset pack '{0}'", packFile);
			return false;
		}

		return true;
	}

	Ref<AssetSource> AssetSource::OpenPack(const std::filesystem::path& packFile)
	{
		// Some platforms open a directory like a file.
		std::ifstream stream;
		if (FileSystem::IsFile(packFile))
			stream.open(packFile, std::ios::binary);

		if (!stream.is_open())
		{
			ST_CORE_ERROR("Could not open the asset pack '{0}'", packFile);
			return nullptr;
		}

		PackedFiles files;
		const std::string problem = ReadFileTable(stream, files);
		if (!problem.empty())
		{
			ST_CORE_ERROR("Cannot use the asset pack '{0}': {1}", packFile, problem);
			return nullptr;
		}

		return CreateRef<PackAssetSource>(packFile, std::move(stream), std::move(files));
	}

}
