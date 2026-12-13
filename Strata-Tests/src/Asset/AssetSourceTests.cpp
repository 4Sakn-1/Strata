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
	}

	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;
	const Ref<AssetSource> source = AssetSource::OpenDirectory(directory);
	REQUIRE(source);

	CHECK(source->List() == std::vector<std::string>{ "Good.txt" });
	CHECK_FALSE(source->Exists("Bad*Name.txt"));
	CHECK_FALSE(source->Exists("aux.txt"));
	CHECK_FALSE(source->Exists("Sub?/Inside.txt"));

	// Such files are mentioned in the log, but they are not errors. A directory is
	// mentioned once, however many files are in it.
	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == (created ? 4u : 0u));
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
