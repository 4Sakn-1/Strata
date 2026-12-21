#include "TestUtils.h"

#include <Strata/Asset/AssetPack.h>
#include <Strata/Asset/AssetSource.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Utils/Hash.h>

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <limits>
#include <thread>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// The layout of a pack, as documented in AssetPack.cpp.
	constexpr size_t c_VersionOffset = 8;
	constexpr size_t c_FileCountOffset = 12;
	constexpr size_t c_TableOffsetOffset = 16;
	constexpr size_t c_TableSizeOffset = 24;
	constexpr size_t c_HeaderSize = 40;

	std::span<const uint8_t> Bytes(std::string_view text)
	{
		return std::span<const uint8_t>((const uint8_t*)text.data(), text.size());
	}

	std::vector<uint8_t> CreatePattern(size_t size)
	{
		std::vector<uint8_t> data(size);
		for (size_t i = 0; i < size; i++)
			data[i] = (uint8_t)((i * 131) ^ (i >> 8));
		return data;
	}

	// Writes a pack with three small files and returns its path.
	std::filesystem::path WriteSamplePack(const std::filesystem::path& directory)
	{
		AssetPackWriter writer;
		REQUIRE(writer.AddData("Scenes/Main.stscene", Bytes("{ \"Scene\": true }")));
		REQUIRE(writer.AddData("Textures/Player.png", Bytes("player pixels")));
		REQUIRE(writer.AddData("Readme.txt", Bytes("readme")));

		const std::filesystem::path packFile = directory / "Game.stpak";
		REQUIRE(writer.Write(packFile));
		return packFile;
	}

	std::vector<uint8_t> ReadBytes(const std::filesystem::path& file)
	{
		const std::optional<Buffer> data = FileSystem::ReadFileBinary(file);
		REQUIRE(data.has_value());
		return std::vector<uint8_t>(data->Data(), data->Data() + data->Size());
	}

	uint64_t ReadUInt64(const std::vector<uint8_t>& bytes, size_t offset)
	{
		uint64_t value = 0;
		for (size_t i = 0; i < 8; i++)
			value |= (uint64_t)bytes[offset + i] << (8 * i);
		return value;
	}

	void AppendLittleEndian(std::vector<uint8_t>& bytes, uint64_t value, size_t size)
	{
		for (size_t i = 0; i < size; i++)
			bytes.push_back((uint8_t)(value >> (8 * i)));
	}

	// One record of a pack's file table.
	struct TableEntry
	{
		std::string Path;
		uint64_t Offset = 0;
		uint64_t Size = 0;
		uint32_t Crc = 0;
	};

	// Puts a pack together by hand, with correct checksums for whatever it is given. This is
	// how tests get packs the writer refuses to produce.
	std::vector<uint8_t> BuildPack(std::string_view contents, const std::vector<TableEntry>& entries)
	{
		std::vector<uint8_t> table;
		for (const TableEntry& entry : entries)
		{
			AppendLittleEndian(table, entry.Path.size(), 2);
			table.insert(table.end(), entry.Path.begin(), entry.Path.end());
			AppendLittleEndian(table, entry.Offset, 8);
			AppendLittleEndian(table, entry.Size, 8);
			AppendLittleEndian(table, entry.Crc, 4);
		}

		std::vector<uint8_t> pack = { 'S', 'T', 'R', 'A', 'T', 'A', 'P', 'K' };
		AppendLittleEndian(pack, 1, 4);
		AppendLittleEndian(pack, entries.size(), 4);
		AppendLittleEndian(pack, c_HeaderSize + contents.size(), 8);
		AppendLittleEndian(pack, table.size(), 8);
		AppendLittleEndian(pack, Hash::Crc32(table), 4);
		AppendLittleEndian(pack, 0, 4);
		pack.insert(pack.end(), contents.begin(), contents.end());
		pack.insert(pack.end(), table.begin(), table.end());
		return pack;
	}

	// An entry for the part of @p contents that starts at @p position.
	TableEntry MakeEntry(const std::string& path, std::string_view contents, size_t position, size_t size)
	{
		TableEntry entry;
		entry.Path = path;
		entry.Offset = c_HeaderSize + position;
		entry.Size = size;
		entry.Crc = Hash::Crc32(Bytes(contents.substr(position, size)));
		return entry;
	}

}

TEST_CASE("An asset pack gives back the files written to it", "[asset][assetpack]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path directory = CreateCleanDirectory("AssetPack-RoundTrip");

	const std::vector<uint8_t> large = CreatePattern(3 * 1024 * 1024 + 17);
	const std::string unicodePath = "Mes Textures/H\xC3\xA9ros.png";
	REQUIRE(FileSystem::WriteFileBinary(directory / "Source" / "Large.bin", large));
	REQUIRE(FileSystem::WriteFileText(directory / "Source" / "Empty.txt", ""));

	AssetPackWriter writer;
	CHECK(writer.GetFileCount() == 0);
	REQUIRE(writer.AddFile("Data/Large.bin", directory / "Source" / "Large.bin"));
	REQUIRE(writer.AddFile("Data\\Empty.txt", directory / "Source" / "Empty.txt"));
	REQUIRE(writer.AddData("./Scenes/Main.stscene", Bytes("{}")));
	REQUIRE(writer.AddData(unicodePath, Bytes("hero")));
	REQUIRE(writer.AddData("Nothing.bin", {}));
	CHECK(writer.GetFileCount() == 5);

	const std::filesystem::path packFile = directory / "Output" / "Game.stpak";
	REQUIRE(writer.Write(packFile));
	CHECK(FileSystem::IsFile(packFile));

	const Ref<AssetSource> pack = AssetSource::OpenPack(packFile);
	REQUIRE(pack);
	CHECK(pack->GetName() == FileSystem::ToString(packFile));

	SECTION("files are listed by their normalized paths")
	{
		const std::vector<std::string> expected = {
			"Data/Empty.txt",
			"Data/Large.bin",
			unicodePath,
			"Nothing.bin",
			"Scenes/Main.stscene"
		};
		CHECK(pack->List() == expected);
		CHECK(pack->List(".") == expected);
		CHECK(pack->List("data") == std::vector<std::string>{ "Data/Empty.txt", "Data/Large.bin" });
		CHECK(pack->List("Dat").empty());
		CHECK(pack->List("..").empty());
		CHECK(pack->List("Nothing.bin").empty());
	}

	SECTION("contents are identical")
	{
		const std::optional<Buffer> largeData = pack->Read("Data/Large.bin");
		REQUIRE(largeData.has_value());
		REQUIRE(largeData->Size() == large.size());
		CHECK(std::memcmp(largeData->Data(), large.data(), large.size()) == 0);

		CHECK(pack->ReadText("Scenes/Main.stscene") == "{}");
		CHECK(pack->ReadText(unicodePath) == "hero");
	}

	SECTION("lookups ignore case and the kind of slash, as a directory does")
	{
		CHECK(pack->Exists("scenes\\MAIN.stscene"));
		CHECK(pack->GetCanonicalPath("scenes\\MAIN.stscene") == "Scenes/Main.stscene");
		CHECK(pack->ReadText("SCENES/main.STSCENE") == "{}");
		CHECK_FALSE(pack->Exists("Scenes"));
		CHECK_FALSE(pack->Exists("Scenes/Missing.stscene"));
		CHECK(pack->GetCanonicalPath("Scenes/Missing.stscene").empty());
	}

	SECTION("empty files exist and are empty")
	{
		for (const char* path : { "Data/Empty.txt", "Nothing.bin" })
		{
			CAPTURE(path);
			CHECK(pack->Exists(path));

			const std::optional<Buffer> data = pack->Read(path);
			REQUIRE(data.has_value());
			CHECK(data->Empty());
		}
	}

	SECTION("refreshing changes nothing")
	{
		pack->Refresh();
		CHECK(pack->List().size() == 5);
	}

	SECTION("files are as they are now, which they always are")
	{
		CHECK(pack->ExistsNow("data\\large.BIN"));
		CHECK(pack->ExistsNow("Nothing.bin"));
		CHECK_FALSE(pack->ExistsNow("Data"));
		CHECK_FALSE(pack->ExistsNow("Scenes/Missing.stscene"));
		CHECK_FALSE(pack->ExistsNow("../Game.stpak"));

		const std::optional<Buffer> largeData = pack->ReadNow("Data/Large.bin");
		REQUIRE(largeData.has_value());
		REQUIRE(largeData->Size() == large.size());
		CHECK(std::memcmp(largeData->Data(), large.data(), large.size()) == 0);
		CHECK(pack->ReadNow("Nothing.bin").value().Empty());

		// A file that is not there is no error.
		CHECK_FALSE(pack->ReadNow("Scenes/Missing.stscene").has_value());
		CHECK_FALSE(pack->ReadNow("").has_value());
	}

	CHECK(errors.GetErrorCount() == 0);

	SECTION("reading a missing file is an error")
	{
		CHECK_FALSE(pack->Read("Scenes/Missing.stscene").has_value());
		CHECK(errors.GetErrorCount() == 1);

		CHECK_FALSE(pack->ReadText("../Game.stpak").has_value());
		CHECK(errors.GetErrorCount() == 2);
	}
}

TEST_CASE("An empty asset pack is valid", "[asset][assetpack]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path packFile = CreateCleanDirectory("AssetPack-Empty") / "Empty.stpak";

	REQUIRE(AssetPackWriter().Write(packFile));
	CHECK(ReadBytes(packFile).size() == c_HeaderSize);

	const Ref<AssetSource> pack = AssetSource::OpenPack(packFile);
	REQUIRE(pack);
	CHECK(pack->List().empty());
	CHECK_FALSE(pack->Exists("Anything"));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("An asset pack holds thousands of files", "[asset][assetpack]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path directory = CreateCleanDirectory("AssetPack-Many");
	const size_t fileCount = 5000;
	constexpr size_t groupCount = 50;

	const auto pathOf = [](size_t index)
	{
		return "Files/Group" + std::to_string(index % groupCount) + "/File" + std::to_string(index) + ".txt";
	};

	AssetPackWriter writer;
	for (size_t i = 0; i < fileCount; i++)
	{
		const std::string contents = "contents of file " + std::to_string(i);
		REQUIRE(writer.AddData(pathOf(i), Bytes(contents)));
	}

	CHECK(writer.GetFileCount() == fileCount);

	// Each of them is still told apart from the others, however it is spelled.
	CHECK_FALSE(writer.AddData("files/group7/FILE4007.TXT", Bytes("again")));
	CHECK(errors.GetErrorCount() == 1);
	CHECK(writer.GetFileCount() == fileCount);

	const std::filesystem::path packFile = directory / "Many.stpak";
	REQUIRE(writer.Write(packFile));

	const Ref<AssetSource> source = AssetSource::OpenPack(packFile);
	REQUIRE(source);
	CHECK(source->List().size() == fileCount);
	CHECK(source->List("Files/Group7").size() == fileCount / groupCount);

	for (const size_t index : { size_t(0), size_t(1), size_t(2499), size_t(4007), size_t(4999) })
	{
		const std::optional<std::string> text = source->ReadText(pathOf(index));
		REQUIRE(text);
		CHECK(*text == "contents of file " + std::to_string(index));
	}

	CHECK(errors.GetErrorCount() == 1);
}

TEST_CASE("The asset pack format does not change", "[asset][assetpack]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path packFile = CreateCleanDirectory("AssetPack-Format") / "Game.stpak";

	AssetPackWriter writer;
	REQUIRE(writer.AddData("Scenes/Main.stscene", Bytes("{}")));
	REQUIRE(writer.AddData("Readme.txt", Bytes("readme")));
	REQUIRE(writer.Write(packFile));

	// Packs are part of released games: the same input has to give the same bytes in every
	// version of the engine and on every platform.
	const std::string contents = "{}readme";
	const std::vector<uint8_t> expected = BuildPack(contents, {
		MakeEntry("Scenes/Main.stscene", contents, 0, 2),
		MakeEntry("Readme.txt", contents, 2, 6)
	});
	CHECK(ReadBytes(packFile) == expected);

	// And the hand-made pack reads like the written one.
	REQUIRE(FileSystem::WriteFileBinary(packFile, expected));
	const Ref<AssetSource> pack = AssetSource::OpenPack(packFile);
	REQUIRE(pack);
	CHECK(pack->ReadText("Scenes/Main.stscene") == "{}");
	CHECK(pack->ReadText("Readme.txt") == "readme");
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("The asset pack writer rejects what it cannot store", "[asset][assetpack]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path directory = CreateCleanDirectory("AssetPack-Writer");
	AssetPackWriter writer;

	SECTION("invalid paths")
	{
		CHECK_FALSE(writer.AddData("", Bytes("x")));
		CHECK_FALSE(writer.AddData("../Outside.txt", Bytes("x")));
		CHECK_FALSE(writer.AddData("/Absolute.txt", Bytes("x")));
		CHECK_FALSE(writer.AddData("Bad*Name.txt", Bytes("x")));
		CHECK_FALSE(writer.AddData(std::string(2000, 'a'), Bytes("x")));
		CHECK_FALSE(writer.AddFile("..", directory / "Whatever.png"));
		CHECK(errors.GetErrorCount() == 6);
		CHECK(writer.GetFileCount() == 0);
	}

	SECTION("the same path twice")
	{
		REQUIRE(writer.AddData("Textures/Player.png", Bytes("first")));
		CHECK_FALSE(writer.AddData("textures\\PLAYER.png", Bytes("second")));
		CHECK_FALSE(writer.AddFile("Textures/Player.png", directory / "Whatever.png"));
		CHECK(errors.GetErrorCount() == 2);
		CHECK(writer.GetFileCount() == 1);
	}

	SECTION("a source file that cannot be read")
	{
		REQUIRE(writer.AddData("Good.txt", Bytes("good")));
		REQUIRE(writer.AddFile("Missing.txt", directory / "DoesNotExist.txt"));

		CHECK_FALSE(writer.Write(directory / "Broken.stpak"));
		CHECK(errors.GetErrorCount() == 1);

		// Nothing is left behind: neither a pack nor a temporary file.
		CHECK(FileSystem::ListFiles(directory, true).empty());
	}

	SECTION("a pack file that cannot be created")
	{
		REQUIRE(writer.AddData("Good.txt", Bytes("good")));
		REQUIRE(FileSystem::WriteFileText(directory / "File.txt", "x"));
		REQUIRE(FileSystem::WriteFileText(directory / "Folder" / "Inside.txt", "x"));

		// Below a file.
		CHECK_FALSE(writer.Write(directory / "File.txt" / "Game.stpak"));
		CHECK(errors.GetErrorCount() == 1);

		// In place of a directory.
		CHECK_FALSE(writer.Write(directory / "Folder"));
		CHECK(errors.GetErrorCount() == 2);

		CHECK(FileSystem::ListFiles(directory, true).size() == 2);
	}
}

TEST_CASE("Writing an asset pack replaces an existing one", "[asset][assetpack]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path directory = CreateCleanDirectory("AssetPack-Replace");
	const std::filesystem::path packFile = WriteSamplePack(directory);

	AssetPackWriter writer;
	REQUIRE(writer.AddData("Only.txt", Bytes("only")));
	REQUIRE(writer.Write(packFile));

	const Ref<AssetSource> pack = AssetSource::OpenPack(packFile);
	REQUIRE(pack);
	CHECK(pack->List() == std::vector<std::string>{ "Only.txt" });

	// The temporary file the pack was written to is gone.
	CHECK(FileSystem::ListFiles(directory, true).size() == 1);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Damaged asset packs are refused", "[asset][assetpack]")
{
	const std::filesystem::path directory = CreateCleanDirectory("AssetPack-Damaged");
	const std::filesystem::path packFile = WriteSamplePack(directory);
	std::vector<uint8_t> bytes = ReadBytes(packFile);
	REQUIRE(bytes.size() > c_HeaderSize);

	const size_t tableOffset = (size_t)ReadUInt64(bytes, c_TableOffsetOffset);
	const size_t tableSize = (size_t)ReadUInt64(bytes, c_TableSizeOffset);
	REQUIRE(tableOffset + tableSize == bytes.size());

	const std::filesystem::path damagedFile = directory / "Damaged.stpak";
	const ScopedErrorCounter errors;

	SECTION("a missing file")
	{
		CHECK(AssetSource::OpenPack(directory / "DoesNotExist.stpak") == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("a directory")
	{
		CHECK(AssetSource::OpenPack(directory) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("an empty file")
	{
		REQUIRE(FileSystem::WriteFileBinary(damagedFile, {}));
		CHECK(AssetSource::OpenPack(damagedFile) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("a file that is not a pack")
	{
		REQUIRE(FileSystem::WriteFileBinary(damagedFile, CreatePattern(4096)));
		CHECK(AssetSource::OpenPack(damagedFile) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("a pack from a newer version of the format")
	{
		bytes[c_VersionOffset] = 2;
		REQUIRE(FileSystem::WriteFileBinary(damagedFile, bytes));
		CHECK(AssetSource::OpenPack(damagedFile) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("a pack cut off at any point")
	{
		// Every length short of the whole file must be refused: nothing may be read past the end.
		for (const size_t length : { (size_t)1, (size_t)8, c_HeaderSize - 1, c_HeaderSize, tableOffset, tableOffset + 1, bytes.size() - 1 })
		{
			CAPTURE(length);
			REQUIRE(FileSystem::WriteFileBinary(damagedFile, std::span<const uint8_t>(bytes.data(), length)));
			CHECK(AssetSource::OpenPack(damagedFile) == nullptr);
		}
		CHECK(errors.GetErrorCount() == 7);
	}

	SECTION("a pack with extra bytes at the end")
	{
		bytes.push_back(0);
		REQUIRE(FileSystem::WriteFileBinary(damagedFile, bytes));
		CHECK(AssetSource::OpenPack(damagedFile) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("a changed file table")
	{
		// Any single changed byte of the table is caught by its checksum.
		for (size_t i = 0; i < tableSize; i++)
		{
			CAPTURE(i);
			std::vector<uint8_t> damaged = bytes;
			damaged[tableOffset + i] ^= 0x01;
			REQUIRE(FileSystem::WriteFileBinary(damagedFile, damaged));
			CHECK(AssetSource::OpenPack(damagedFile) == nullptr);
		}
		CHECK(errors.GetErrorCount() == tableSize);
	}

	SECTION("a wrong number of files")
	{
		bytes[c_FileCountOffset] = 2;
		REQUIRE(FileSystem::WriteFileBinary(damagedFile, bytes));
		CHECK(AssetSource::OpenPack(damagedFile) == nullptr);

		bytes[c_FileCountOffset] = 200;
		REQUIRE(FileSystem::WriteFileBinary(damagedFile, bytes));
		CHECK(AssetSource::OpenPack(damagedFile) == nullptr);
		CHECK(errors.GetErrorCount() == 2);
	}

	SECTION("a file table that points outside the pack")
	{
		bytes[c_TableOffsetOffset + 7] = 0x7F;
		REQUIRE(FileSystem::WriteFileBinary(damagedFile, bytes));
		CHECK(AssetSource::OpenPack(damagedFile) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("changed file contents are caught when the file is read")
	{
		// The first file's contents start right after the header.
		bytes[c_HeaderSize] ^= 0x80;
		REQUIRE(FileSystem::WriteFileBinary(damagedFile, bytes));

		const Ref<AssetSource> pack = AssetSource::OpenPack(damagedFile);
		REQUIRE(pack);
		CHECK(errors.GetErrorCount() == 0);

		CHECK_FALSE(pack->Read("Scenes/Main.stscene").has_value());
		CHECK(errors.GetErrorCount() == 1);

		// Such a file exists, but it cannot be read.
		CHECK(pack->ExistsNow("Scenes/Main.stscene"));
		CHECK_FALSE(pack->ReadNow("Scenes/Main.stscene").has_value());
		CHECK(errors.GetErrorCount() == 2);

		// The other files are intact.
		CHECK(pack->ReadText("Textures/Player.png") == "player pixels");
		CHECK(pack->ReadText("Readme.txt") == "readme");
		CHECK(errors.GetErrorCount() == 2);
	}

	SECTION("a pack that shrinks while it is open")
	{
		// Large files, so that what is read below cannot come from a buffer filled earlier.
		AssetPackWriter writer;
		for (const char* path : { "A.bin", "B.bin", "C.bin" })
			REQUIRE(writer.AddData(path, CreatePattern(256 * 1024)));
		REQUIRE(writer.Write(damagedFile));

		const Ref<AssetSource> pack = AssetSource::OpenPack(damagedFile);
		REQUIRE(pack);

		std::error_code error;
		std::filesystem::resize_file(damagedFile, c_HeaderSize, error);
		REQUIRE_FALSE(error);

		CHECK_FALSE(pack->Read("B.bin").has_value());
		CHECK(errors.GetErrorCount() == 1);
	}
}

TEST_CASE("Asset packs with valid checksums and invalid tables are refused", "[asset][assetpack]")
{
	const std::filesystem::path packFile = CreateCleanDirectory("AssetPack-Invalid") / "Invalid.stpak";
	const std::string contents = "player pixels";
	const ScopedErrorCounter errors;

	SECTION("the pack built here is valid to begin with")
	{
		REQUIRE(FileSystem::WriteFileBinary(packFile, BuildPack(contents, { MakeEntry("Player.png", contents, 0, contents.size()) })));

		const Ref<AssetSource> pack = AssetSource::OpenPack(packFile);
		REQUIRE(pack);
		CHECK(pack->ReadText("Player.png") == contents);
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("paths that are not normalized asset paths")
	{
		const std::string paths[] = {
			"",
			"../Outside.png",
			"/Player.png",
			"Textures\\Player.png",
			"Textures//Player.png",
			"./Player.png",
			"Textures/",
			"Pla*yer.png",
			"NUL"
		};

		for (const std::string& path : paths)
		{
			CAPTURE(path);
			REQUIRE(FileSystem::WriteFileBinary(packFile, BuildPack(contents, { MakeEntry(path, contents, 0, contents.size()) })));
			CHECK(AssetSource::OpenPack(packFile) == nullptr);
		}
		CHECK(errors.GetErrorCount() == std::size(paths));
	}

	SECTION("the same file twice")
	{
		REQUIRE(FileSystem::WriteFileBinary(packFile, BuildPack(contents, {
			MakeEntry("Player.png", contents, 0, 6),
			MakeEntry("PLAYER.png", contents, 6, 7)
		})));
		CHECK(AssetSource::OpenPack(packFile) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("contents outside the part of the pack that holds them")
	{
		TableEntry entries[4];
		for (TableEntry& entry : entries)
			entry = MakeEntry("Player.png", contents, 0, contents.size());

		entries[0].Offset = 0;                                      // Inside the header
		entries[1].Offset = c_HeaderSize + contents.size() + 1;     // Inside the file table
		entries[2].Size = contents.size() + 1;                      // Reaching into the file table
		entries[3].Size = std::numeric_limits<uint64_t>::max();     // Wrapping around

		for (const TableEntry& entry : entries)
		{
			CAPTURE(entry.Offset, entry.Size);
			REQUIRE(FileSystem::WriteFileBinary(packFile, BuildPack(contents, { entry })));
			CHECK(AssetSource::OpenPack(packFile) == nullptr);
		}
		CHECK(errors.GetErrorCount() == std::size(entries));
	}
}

TEST_CASE("An asset pack can be read from several threads", "[asset][assetpack]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path directory = CreateCleanDirectory("AssetPack-Threads");

	const int fileCount = 16;
	std::vector<std::vector<uint8_t>> contents;
	AssetPackWriter writer;
	for (int i = 0; i < fileCount; i++)
	{
		contents.push_back(CreatePattern(10000 + (size_t)i * 977));
		contents.back()[0] = (uint8_t)i;
		REQUIRE(writer.AddData("File" + std::to_string(i) + ".bin", contents.back()));
	}

	const std::filesystem::path packFile = directory / "Threads.stpak";
	REQUIRE(writer.Write(packFile));
	const Ref<AssetSource> pack = AssetSource::OpenPack(packFile);
	REQUIRE(pack);

	std::atomic<int> mismatches = 0;
	std::vector<std::thread> threads;
	for (int thread = 0; thread < 8; thread++)
	{
		threads.emplace_back([&, thread]()
		{
			for (int iteration = 0; iteration < 200; iteration++)
			{
				const int index = (thread * 7 + iteration) % fileCount;
				const std::optional<Buffer> data = pack->Read("File" + std::to_string(index) + ".bin");
				const std::vector<uint8_t>& expected = contents[(size_t)index];
				if (!data || data->Size() != expected.size() || std::memcmp(data->Data(), expected.data(), expected.size()) != 0)
					mismatches++;
			}
		});
	}

	for (std::thread& thread : threads)
		thread.join();

	CHECK(mismatches.load() == 0);
	CHECK(errors.GetErrorCount() == 0);
}
