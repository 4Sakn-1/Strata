#include "TestUtils.h"

#include <Strata/Asset/AssetSource.h>
#include <Strata/Core/FileSystem.h>

#include <catch2/catch_test_macros.hpp>

#include <fstream>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// A small asset directory with the kinds of files and folders a project has.
	std::filesystem::path CreateAssetDirectory(const std::string& name)
	{
		const std::filesystem::path directory = CreateCleanDirectory(name);
		REQUIRE(FileSystem::WriteFileText(directory / "Scenes" / "Main.stscene", "{}"));
		REQUIRE(FileSystem::WriteFileText(directory / "Textures" / "Player.png", "player"));
		REQUIRE(FileSystem::WriteFileText(directory / "Textures" / "Enemies" / "Bat.png", "bat"));
		REQUIRE(FileSystem::WriteFileText(directory / "Textures2" / "Other.png", "other"));
		REQUIRE(FileSystem::WriteFileText(directory / "Readme.txt", "readme"));
		return directory;
	}

	// Creates a file without going through the engine, which refuses some of the names
	// tests want to try. Returns false when the file system refuses the name as well.
	bool CreateRawFile(const std::filesystem::path& file)
	{
		std::ofstream stream(file, std::ios::binary);
		stream << "x";
		return stream.good();
	}

}

TEST_CASE("A directory asset source lists the files below it", "[asset][assetsource]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path directory = CreateAssetDirectory("AssetSource-List");

	const Ref<AssetSource> source = AssetSource::OpenDirectory(directory);
	REQUIRE(source);
	CHECK(source->GetName() == FileSystem::ToString(directory));

	const std::vector<std::string> everything = {
		"Readme.txt",
		"Scenes/Main.stscene",
		"Textures/Enemies/Bat.png",
		"Textures/Player.png",
		"Textures2/Other.png"
	};

	SECTION("everything")
	{
		CHECK(source->List() == everything);
		CHECK(source->List("") == everything);
		CHECK(source->List(".") == everything);
		CHECK(source->List("Textures/..") == everything);
	}

	SECTION("one directory")
	{
		const std::vector<std::string> expected = { "Textures/Enemies/Bat.png", "Textures/Player.png" };
		CHECK(source->List("Textures") == expected);
		CHECK(source->List("textures/") == expected);
		CHECK(source->List("TEXTURES\\Enemies") == std::vector<std::string>{ "Textures/Enemies/Bat.png" });

		// A directory is not a name prefix: "Textures" does not include "Textures2".
		CHECK(source->List("Textures2") == std::vector<std::string>{ "Textures2/Other.png" });
		CHECK(source->List("Text").empty());
	}

	SECTION("nothing for what is not a directory of the source")
	{
		CHECK(source->List("Missing").empty());
		CHECK(source->List("Readme.txt").empty());
		CHECK(source->List("..").empty());
		CHECK(source->List("../AssetSource-List").empty());
		CHECK(source->List("/Textures").empty());
		CHECK(source->List("Text*").empty());
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("A directory asset source lists files in an order that ignores case", "[asset][assetsource]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path directory = CreateCleanDirectory("AssetSource-Order");
	REQUIRE(FileSystem::WriteFileText(directory / "cherry.txt", "c"));
	REQUIRE(FileSystem::WriteFileText(directory / "Banana.txt", "b"));
	REQUIRE(FileSystem::WriteFileText(directory / "apple.txt", "a"));
	REQUIRE(FileSystem::WriteFileText(directory / "Zebra" / "a.txt", "z"));
	REQUIRE(FileSystem::WriteFileText(directory / "aardvark" / "B.txt", "a"));

	const Ref<AssetSource> source = AssetSource::OpenDirectory(directory);
	REQUIRE(source);

	const std::vector<std::string> expected = { "aardvark/B.txt", "apple.txt", "Banana.txt", "cherry.txt", "Zebra/a.txt" };
	CHECK(source->List() == expected);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("A directory asset source finds files whatever the spelling", "[asset][assetsource]")
{
	const ScopedErrorCounter errors;
	const Ref<AssetSource> source = AssetSource::OpenDirectory(CreateAssetDirectory("AssetSource-Lookup"));
	REQUIRE(source);

	CHECK(source->Exists("Textures/Player.png"));
	CHECK(source->Exists("textures/player.PNG"));
	CHECK(source->Exists("Textures\\Player.png"));
	CHECK(source->Exists("./Textures/Enemies/../Player.png"));
	CHECK_FALSE(source->Exists("Textures/Missing.png"));
	CHECK_FALSE(source->Exists("Textures"));
	CHECK_FALSE(source->Exists(""));
	CHECK_FALSE(source->Exists("../AssetSource-Lookup/Readme.txt"));

	CHECK(source->GetCanonicalPath("textures\\enemies\\BAT.png") == "Textures/Enemies/Bat.png");
	CHECK(source->GetCanonicalPath("Textures/Missing.png").empty());

	CHECK(source->ReadText("textures/player.png") == "player");
	CHECK(source->ReadText("Textures\\Enemies\\Bat.png") == "bat");

	const std::optional<Buffer> data = source->Read("TEXTURES/PLAYER.PNG");
	REQUIRE(data.has_value());
	CHECK(data->AsStringView() == "player");
	CHECK(errors.GetErrorCount() == 0);

	SECTION("reading a missing file is an error")
	{
		CHECK_FALSE(source->Read("Textures/Missing.png").has_value());
		CHECK(errors.GetErrorCount() == 1);

		CHECK_FALSE(source->ReadText("Textures/Missing.png").has_value());
		CHECK(errors.GetErrorCount() == 2);

		CHECK_FALSE(source->Read("").has_value());
		CHECK(errors.GetErrorCount() == 3);

		// A directory is not a file.
		CHECK_FALSE(source->Read("Textures").has_value());
		CHECK(errors.GetErrorCount() == 4);

		// Files outside the directory cannot be reached.
		CHECK_FALSE(source->Read("../AssetSource-Lookup/Readme.txt").has_value());
		CHECK(errors.GetErrorCount() == 5);
	}
}

TEST_CASE("A directory asset source reads empty files and text with a byte order mark", "[asset][assetsource]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path directory = CreateCleanDirectory("AssetSource-Contents");
	REQUIRE(FileSystem::WriteFileText(directory / "Scripts" / "__init__.py", ""));
	REQUIRE(FileSystem::WriteFileText(directory / "Marked.json", "\xEF\xBB\xBF{}"));

	const Ref<AssetSource> source = AssetSource::OpenDirectory(directory);
	REQUIRE(source);

	// An empty file is not a failed read.
	const std::optional<Buffer> empty = source->Read("Scripts/__init__.py");
	REQUIRE(empty.has_value());
	CHECK(empty->Empty());
	CHECK(source->ReadText("Scripts/__init__.py") == "");

	// The mark is part of the bytes, but not of the text.
	CHECK(source->Read("Marked.json").value().Size() == 5);
	CHECK(source->ReadText("Marked.json") == "{}");

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("A directory asset source ignores files that are not assets", "[asset][assetsource]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path directory = CreateAssetDirectory("AssetSource-Ignored");
	REQUIRE(FileSystem::WriteFileText(directory / ".DS_Store", "x"));
	REQUIRE(FileSystem::WriteFileText(directory / ".strata" / "Cache.bin", "x"));
	REQUIRE(FileSystem::WriteFileText(directory / "Scripts" / "player.py", "x"));
	REQUIRE(FileSystem::WriteFileText(directory / "Scripts" / "__pycache__" / "player.cpython-314.pyc", "x"));
	REQUIRE(FileSystem::CreateDirectories(directory / "EmptyFolder"));

	const Ref<AssetSource> source = AssetSource::OpenDirectory(directory);
	REQUIRE(source);

	CHECK(source->List("Scripts") == std::vector<std::string>{ "Scripts/player.py" });
	CHECK(source->List().size() == 6);
	CHECK_FALSE(source->Exists(".DS_Store"));
	CHECK_FALSE(source->Exists(".strata/Cache.bin"));
	CHECK_FALSE(source->Exists("Scripts/__pycache__/player.cpython-314.pyc"));
	CHECK_FALSE(source->Exists("EmptyFolder"));
	CHECK(source->List(".strata").empty());
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("A directory asset source leaves out names that do not work on every platform", "[asset][assetsource]")
{
	const std::filesystem::path directory = CreateCleanDirectory("AssetSource-Names");
	REQUIRE(FileSystem::WriteFileText(directory / "Good.txt", "good"));

	// Windows cannot store these names at all, so only other platforms get to try them.
	const bool created = CreateRawFile(directory / "Bad*Name.txt");
	if (created)
	{
		REQUIRE(FileSystem::CreateDirectories(directory / "Sub?"));
		REQUIRE(CreateRawFile(directory / "Sub?" / "Inside.txt"));
		REQUIRE(CreateRawFile(directory / "Sub?" / "Other.txt"));
		REQUIRE(CreateRawFile(directory / "aux.txt"));
		REQUIRE(CreateRawFile(directory / "Trailing."));
		REQUIRE(CreateRawFile(directory / "Back\\slash.txt"));
	}

	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;
	const Ref<AssetSource> source = AssetSource::OpenDirectory(directory);
	REQUIRE(source);

	CHECK(source->List() == std::vector<std::string>{ "Good.txt" });
	CHECK_FALSE(source->Exists("Bad*Name.txt"));
	CHECK_FALSE(source->Exists("aux.txt"));
	CHECK_FALSE(source->Exists("Sub?/Inside.txt"));
	CHECK_FALSE(source->Exists("Back/slash.txt"));
	CHECK_FALSE(source->ExistsNow("Back/slash.txt"));

	// Such files are mentioned in the log, but they are not errors. A directory is
	// mentioned once, however many files are in it.
	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == (created ? 5u : 0u));
}

TEST_CASE("A directory asset source sees changes after a refresh", "[asset][assetsource]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path directory = CreateAssetDirectory("AssetSource-Refresh");
	const Ref<AssetSource> source = AssetSource::OpenDirectory(directory);
	REQUIRE(source);

	SECTION("added files")
	{
		REQUIRE(FileSystem::WriteFileText(directory / "Audio" / "Jump.wav", "jump"));
		CHECK_FALSE(source->Exists("Audio/Jump.wav"));

		source->Refresh();
		CHECK(source->Exists("Audio/Jump.wav"));
		CHECK(source->ReadText("audio/jump.wav") == "jump");
		CHECK(source->List().size() == 6);
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("changed files are read fresh every time")
	{
		REQUIRE(FileSystem::WriteFileText(directory / "Readme.txt", "updated"));
		CHECK(source->ReadText("Readme.txt") == "updated");
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("removed files")
	{
		REQUIRE(FileSystem::Remove(directory / "Textures" / "Player.png"));

		// Still listed until the refresh, but reading it reports what happened.
		CHECK(source->Exists("Textures/Player.png"));
		CHECK_FALSE(source->Read("Textures/Player.png").has_value());
		CHECK(errors.GetErrorCount() == 1);

		source->Refresh();
		CHECK_FALSE(source->Exists("Textures/Player.png"));
		CHECK(source->List().size() == 4);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("a removed directory leaves an empty source")
	{
		REQUIRE(FileSystem::Remove(directory));
		source->Refresh();
		CHECK(source->List().empty());
		CHECK(errors.GetErrorCount() == 1);
	}
}

TEST_CASE("A directory asset source finds files as they are now, without a refresh", "[asset][assetsource]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path directory = CreateAssetDirectory("AssetSource-Now");
	const Ref<AssetSource> source = AssetSource::OpenDirectory(directory);
	REQUIRE(source);

	SECTION("files that were there from the start, with what they hold now")
	{
		CHECK(source->ExistsNow("Textures/Player.png"));
		CHECK(source->ExistsNow("textures\\enemies\\BAT.png"));
		CHECK(source->ReadNow("TEXTURES/PLAYER.PNG").value().AsStringView() == "player");

		REQUIRE(FileSystem::WriteFileText(directory / "Readme.txt", "updated"));
		CHECK(source->ReadNow("Readme.txt").value().AsStringView() == "updated");
	}

	SECTION("files added since, whatever the spelling")
	{
		REQUIRE(FileSystem::WriteFileText(directory / "Data" / "Items" / "Sword.json", "{}"));
		REQUIRE(FileSystem::WriteFileText(directory / "Textures" / "Empty.png", ""));

		CHECK(source->ExistsNow("Data/Items/Sword.json"));
		CHECK(source->ExistsNow("data\\ITEMS\\./sword.JSON"));
		CHECK(source->ReadNow("DATA/items/Sword.json").value().AsStringView() == "{}");
		CHECK(source->ReadNow("Textures/Empty.png").value().Empty());

		// What the source lists stays as it was until the refresh.
		CHECK_FALSE(source->Exists("Data/Items/Sword.json"));
		CHECK(source->List().size() == 5);
	}

	SECTION("no files removed since")
	{
		REQUIRE(FileSystem::Remove(directory / "Textures" / "Player.png"));
		CHECK(source->Exists("Textures/Player.png"));
		CHECK_FALSE(source->ExistsNow("Textures/Player.png"));
		CHECK_FALSE(source->ReadNow("Textures/Player.png").has_value());
	}

	SECTION("nothing that is not a file and an asset")
	{
		REQUIRE(FileSystem::WriteFileText(directory / ".strata" / "Cache.bin", "x"));
		REQUIRE(FileSystem::WriteFileText(directory / "Scripts" / "__pycache__" / "player.cpython-314.pyc", "x"));
		REQUIRE(FileSystem::WriteFileText(directory / "Scripts" / ".hidden.py", "x"));
		REQUIRE(FileSystem::CreateDirectories(directory / "Data"));

		for (const char* path : { "Textures", "Textures/Enemies", "Data", "", ".", "Readme.txt/Inside", "../AssetSource-Now/Readme.txt",
			".strata/Cache.bin", "Scripts/__pycache__/player.cpython-314.pyc", "Scripts/.hidden.py" })
		{
			CAPTURE(path);
			CHECK_FALSE(source->ExistsNow(path));
			CHECK_FALSE(source->ReadNow(path).has_value());
		}
	}

	SECTION("nothing once the directory is gone")
	{
		REQUIRE(FileSystem::Remove(directory));
		CHECK_FALSE(source->ExistsNow("Readme.txt"));
		CHECK_FALSE(source->ReadNow("Readme.txt").has_value());
	}

	CHECK(errors.GetErrorCount() == 0);

#ifdef ST_PLATFORM_WINDOWS
	// Only Windows lets a program keep others from reading a file.
	SECTION("a file that cannot be read is an error")
	{
		const HeldFile held(directory / "Readme.txt", HeldFile::Sharing::Nothing);
		CHECK(source->ExistsNow("Readme.txt"));
		CHECK_FALSE(source->ReadNow("Readme.txt").has_value());
		CHECK(errors.GetErrorCount() == 1);
	}
#endif
}

TEST_CASE("A directory asset source handles names outside ASCII", "[asset][assetsource]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path directory = CreateCleanDirectory("AssetSource-Unicode");
	const std::string name = "Mes Textures/H\xC3\xA9ros \xE6\x97\xA5\xE6\x9C\xAC.png";
	REQUIRE(FileSystem::WriteFileText(directory / FileSystem::ToPath(name), "hero"));

	const Ref<AssetSource> source = AssetSource::OpenDirectory(directory);
	REQUIRE(source);
	CHECK(source->List() == std::vector<std::string>{ name });
	CHECK(source->ReadText(name) == "hero");
	CHECK(source->ReadText("mes textures\\H\xC3\xA9ros \xE6\x97\xA5\xE6\x9C\xAC.PNG") == "hero");
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Files that differ only by case are reported", "[asset][assetsource]")
{
	const std::filesystem::path directory = CreateCleanDirectory("AssetSource-Case");
	REQUIRE(FileSystem::WriteFileText(directory / "Player.png", "upper"));
	REQUIRE(FileSystem::WriteFileText(directory / "player.png", "lower"));

	// Only a case-sensitive file system can hold both files.
	const bool caseSensitive = FileSystem::ReadFileText(directory / "Player.png") == std::optional<std::string>("upper");

	const ScopedErrorCounter errors;
	const Ref<AssetSource> source = AssetSource::OpenDirectory(directory);
	REQUIRE(source);
	CHECK(source->List().size() == 1);
	CHECK(source->Exists("PLAYER.PNG"));
	CHECK(source->ReadText("PLAYER.PNG").has_value());
	CHECK(errors.GetErrorCount() == (caseSensitive ? 1u : 0u));

	// The path that comes first byte by byte is kept, whichever the directory lists first.
	// A file system that ignores case holds one file, which the second write replaced.
	CHECK(source->ReadText("PLAYER.PNG") == (caseSensitive ? "upper" : "lower"));

	// Files as they are now are the ones that the source lists.
	CHECK(source->ExistsNow("PLAYER.PNG"));
	CHECK(source->ReadNow("PLAYER.PNG").value().AsStringView() == source->ReadText("player.png").value());
	CHECK(errors.GetErrorCount() == (caseSensitive ? 1u : 0u));
}

TEST_CASE("Directories that differ only by case are searched as a refresh lists them", "[asset][assetsource]")
{
	const std::filesystem::path directory = CreateCleanDirectory("AssetSource-CaseDirectories");
	REQUIRE(FileSystem::WriteFileText(directory / "data" / "Lower.json", "lower"));
	REQUIRE(FileSystem::WriteFileText(directory / "data" / "Both.json", "lower"));
	REQUIRE(FileSystem::WriteFileText(directory / "Data" / "Upper.json", "upper"));
	REQUIRE(FileSystem::WriteFileText(directory / "Data" / "Both.json", "upper"));

	// Only a case-sensitive file system can hold both directories. One that ignores case,
	// as Windows and macOS do, puts all files into "data", and the second write of
	// Both.json replaces the first. What can be checked there is checked there as well.
	const bool caseSensitive = FileSystem::ReadFileText(directory / "data" / "Both.json") == std::optional<std::string>("lower");

	const ScopedErrorCounter errors;
	const Ref<AssetSource> source = AssetSource::OpenDirectory(directory);
	REQUIRE(source);

	const std::vector<std::string> expected = caseSensitive
		? std::vector<std::string>{ "Data/Both.json", "data/Lower.json", "Data/Upper.json" }
		: std::vector<std::string>{ "data/Both.json", "data/Lower.json", "data/Upper.json" };
	CHECK(source->List() == expected);
	CHECK(source->ReadText("DATA/BOTH.JSON") == "upper");
	CHECK(errors.GetErrorCount() == (caseSensitive ? 1u : 0u));

	// Files as they are now are the ones that the source lists.
	for (const char* path : { "data/both.json", "DATA/LOWER.JSON", "data/Upper.json" })
	{
		CAPTURE(path);
		CHECK(source->ExistsNow(path));
		CHECK(source->ReadNow(path).value().AsStringView() == source->ReadText(path).value());
	}

	SECTION("files written since are found in either directory")
	{
		REQUIRE(FileSystem::WriteFileText(directory / "data" / "New.json", "lower"));
		REQUIRE(FileSystem::WriteFileText(directory / "Data" / "Newer.json", "upper"));

		// A search that went into the first directory it came across alone would miss the
		// file in the other one.
		CHECK(source->ExistsNow("DATA/NEW.JSON"));
		CHECK(source->ExistsNow("data/newer.json"));
		CHECK(source->ReadNow("Data/New.json").value().AsStringView() == "lower");
		CHECK(source->ReadNow("data/Newer.json").value().AsStringView() == "upper");
		CHECK_FALSE(source->ExistsNow("Data/Newest.json"));
		CHECK(errors.GetErrorCount() == (caseSensitive ? 1u : 0u));
	}

	SECTION("of files written since that differ only by case, the one that a refresh keeps is read")
	{
		REQUIRE(FileSystem::WriteFileText(directory / "Data" / "Lower.json", "upper"));

		// What the source lists stays as it was until the refresh, but the file as it is now
		// is already the one that the refresh lists.
		CHECK(source->ReadText("data/lower.json") == (caseSensitive ? "lower" : "upper"));
		CHECK(source->ReadNow("data/lower.json").value().AsStringView() == "upper");

		source->Refresh();
		CHECK(source->GetCanonicalPath("data/lower.json") == (caseSensitive ? "Data/Lower.json" : "data/Lower.json"));
		CHECK(source->ReadText("data/lower.json") == "upper");
		CHECK(source->ReadNow("data/lower.json").value().AsStringView() == "upper");

		// The refresh reports both pairs.
		CHECK(errors.GetErrorCount() == (caseSensitive ? 3u : 0u));
	}
}

TEST_CASE("A directory asset source follows links to directories", "[asset][assetsource]")
{
	const std::filesystem::path directory = CreateCleanDirectory("AssetSource-Links");
	const std::filesystem::path shared = CreateCleanDirectory("AssetSource-Links-Shared");
	REQUIRE(FileSystem::WriteFileText(directory / "Textures" / "Player.png", "player"));
	REQUIRE(FileSystem::WriteFileText(shared / "Jump.wav", "jump"));

	if (!CreateDirectoryLink(shared, directory / "Shared"))
		SKIP("Links to directories cannot be created here");

	const std::vector<std::string> expected = { "Shared/Jump.wav", "Textures/Player.png" };
	const ScopedErrorCounter errors;

	SECTION("a linked directory is part of the source")
	{
		const Ref<AssetSource> source = AssetSource::OpenDirectory(directory);
		REQUIRE(source);
		CHECK(source->List() == expected);
		CHECK(source->ReadText("shared/jump.wav") == "jump");

		REQUIRE(FileSystem::WriteFileText(shared / "Land.wav", "land"));
		CHECK(source->ExistsNow("shared/LAND.wav"));
		CHECK(source->ReadNow("Shared/Land.wav").value().AsStringView() == "land");
	}

	SECTION("a link to a directory it is inside of is not followed")
	{
		REQUIRE(CreateDirectoryLink(directory, directory / "Textures" / "Root"));
		REQUIRE(CreateDirectoryLink(directory / "Textures", directory / "Textures" / "Self"));

		const Ref<AssetSource> source = AssetSource::OpenDirectory(directory);
		REQUIRE(source);
		CHECK(source->List() == expected);

		source->Refresh();
		CHECK(source->List() == expected);

		// Nor when a file below one is asked for.
		CHECK(source->ExistsNow("Textures/Player.png"));
		CHECK_FALSE(source->ExistsNow("Textures/Root/Textures/Player.png"));
		CHECK_FALSE(source->ExistsNow("Textures/Self/Player.png"));
		CHECK_FALSE(source->ReadNow("Textures/Self/Player.png").has_value());
	}

	SECTION("two links to the same directory are both followed")
	{
		REQUIRE(CreateDirectoryLink(shared, directory / "Textures" / "Sounds"));

		const Ref<AssetSource> source = AssetSource::OpenDirectory(directory);
		REQUIRE(source);
		CHECK(source->List() == std::vector<std::string>{ "Shared/Jump.wav", "Textures/Player.png", "Textures/Sounds/Jump.wav" });
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Opening a missing asset directory fails", "[asset][assetsource]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path directory = CreateCleanDirectory("AssetSource-Missing");

	CHECK(AssetSource::OpenDirectory(directory / "DoesNotExist") == nullptr);
	CHECK(errors.GetErrorCount() == 1);

	// A file is not a directory.
	REQUIRE(FileSystem::WriteFileText(directory / "File.txt", "x"));
	CHECK(AssetSource::OpenDirectory(directory / "File.txt") == nullptr);
	CHECK(errors.GetErrorCount() == 2);
}
