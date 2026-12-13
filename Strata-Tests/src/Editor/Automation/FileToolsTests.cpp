#include "Editor/Automation/AutomationTestUtils.h"
#include "Editor/EditorTestUtils.h"
#include "Game/GameTestUtils.h"
#include "TestUtils.h"

#include <Editor/Automation/EditorAutomation.h>
#include <Editor/Automation/FileTools.h>
#include <Editor/EditorLayer.h>

#include <Strata/Asset/AssetManager.h>
#include <Strata/Core/Buffer.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Project/Project.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Utils/Base64.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::StartsWith;

namespace {

	using Paths = std::vector<std::string>;

	// A project with a script, textures in folders of their own and a text file, which the
	// editor can open.
	Ref<Project> CreateFilesProject(const std::string& directory)
	{
		const Ref<Project> project = CreateTestProject(directory, "Space Game");
		WriteProjectFile(*project, "Scripts/Player.py", "class Player: pass\n");
		WriteProjectFile(*project, "Textures/Tiles/Grass.png", "grass");
		WriteProjectFile(*project, "Textures/Box.png", "box");
		WriteProjectFile(*project, "Readme.txt", "Grüße ✓\n");
		return project;
	}

	// The asset paths of what list_files gave back, those of folders with a slash at the end.
	Paths GetPaths(const Json& listing)
	{
		Paths paths;
		for (const Json& entry : listing.at("entries"))
		{
			const std::string path = entry.at("path").get<std::string>();
			paths.push_back(entry.at("kind") == "folder" ? path + "/" : path);
		}
		return paths;
	}

	Json PathArguments(const std::string& path)
	{
		Json arguments;
		arguments["path"] = path;
		return arguments;
	}

	std::vector<uint8_t> ReadBytes(const std::filesystem::path& file)
	{
		const std::optional<Buffer> buffer = FileSystem::ReadFileBinary(file);
		REQUIRE(buffer);
		return std::vector<uint8_t>(buffer->Data(), buffer->Data() + buffer->Size());
	}

}

TEST_CASE("Agents list the files of the project", "[editor][automation][files]")
{
	const Ref<Project> project = CreateFilesProject("Automation-List");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });

	Json listing = fixture.CallForJson("list_files");
	CHECK(listing.at("folder") == "");
	CHECK(GetPaths(listing) == Paths{ "Scripts/", "Textures/", "Readme.txt" });
	CHECK(listing.at("entries")[0] == ParseJson(R"json({ "path": "Scripts", "kind": "folder" })json"));
	CHECK(listing.at("entries")[2] == ParseJson(R"json({ "path": "Readme.txt", "kind": "file", "size": 12 })json"));
	CHECK(listing.at("truncated") == false);

	// The folders inside follow, with everything in them.
	listing = fixture.CallForJson("list_files", ParseJson(R"json({ "recursive": true })json"));
	CHECK(GetPaths(listing) == Paths{ "Scripts/", "Textures/", "Readme.txt", "Scripts/Player.py", "Textures/Tiles/", "Textures/Box.png", "Textures/Tiles/Grass.png" });

	listing = fixture.CallForJson("list_files", ParseJson(R"json({ "folder": "textures", "recursive": false })json"));
	CHECK(listing.at("folder") == "Textures");
	CHECK(GetPaths(listing) == Paths{ "Textures/Tiles/", "Textures/Box.png" });

	CHECK(fixture.CallForError("list_files", ParseJson(R"json({ "folder": "Sounds" })json")) == "There is no folder 'Sounds' in the assets.");
	CHECK(fixture.CallForError("list_files", ParseJson(R"json({ "folder": "Readme.txt" })json")) == "There is no folder 'Readme.txt' in the assets.");
	CHECK(fixture.CallForError("list_files", ParseJson(R"json({ "folder": "../" })json")) == "There is no folder '../' in the assets.");
}

TEST_CASE("Agents get lists of files of a size that they can take", "[editor][automation][files]")
{
	const Ref<Project> project = CreateTestProject("Automation-List-Many");
	for (size_t i = 0; i <= FileTools::MaxListedEntries; i++)
		std::ofstream(project->GetAssetDirectory() / ("File " + std::to_string(10000 + i) + ".txt"));
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });

	const Json listing = fixture.CallForJson("list_files");
	CHECK(listing.at("entries").size() == FileTools::MaxListedEntries);
	CHECK(listing.at("entries").back().at("path") == "File " + std::to_string(10000 + FileTools::MaxListedEntries - 1) + ".txt");
	CHECK(listing.at("truncated") == true);
}

TEST_CASE("Agents read the files of the project", "[editor][automation][files]")
{
	const Ref<Project> project = CreateFilesProject("Automation-Read");
	std::vector<uint8_t> bytes;
	for (int i = 0; i < 256; i++)
		bytes.push_back((uint8_t)i);
	REQUIRE(FileSystem::WriteFileBinary(project->GetAssetDirectory() / "Sounds" / "All.bin", bytes));
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });

	CHECK(fixture.CallForText("read_file", PathArguments("Readme.txt")) == "Grüße ✓\n");
	CHECK(fixture.CallForText("read_file", ParseJson(R"json({ "path": "readme.TXT", "encoding": "text" })json")) == "Grüße ✓\n");

	// Bytes that are no text come in Base64.
	CHECK(fixture.CallForText("read_file", ParseJson(R"json({ "path": "Sounds/All.bin", "encoding": "base64" })json")) == Base64::Encode(bytes));
	CHECK(fixture.CallForError("read_file", PathArguments("Sounds/All.bin")) == "The file 'Sounds/All.bin' holds no UTF-8 text: read it with the encoding 'base64'.");

	// Files that other programs wrote after the project opened.
	WriteProjectFile(*project, "Later.txt", "later");
	CHECK(fixture.CallForText("read_file", PathArguments("Later.txt")) == "later");

	CHECK(fixture.CallForError("read_file", PathArguments("Missing.txt")) == "There is no file 'Missing.txt' in the assets.");
	CHECK(fixture.CallForError("read_file", PathArguments("Scripts")) == "There is no file 'Scripts' in the assets.");
	CHECK(fixture.CallForError("read_file", PathArguments("../Space Game.stproj")) == "There is no file '../Space Game.stproj' in the assets.");
	CHECK(fixture.CallForError("read_file", ParseJson(R"json({ "path": "Readme.txt", "encoding": "hex" })json")) == "The arguments do not fit the tool 'read_file': 'encoding' has to be one of text, base64.");
}

TEST_CASE("Agents read files up to the largest size that tools give back", "[editor][automation][files]")
{
	const Ref<Project> project = CreateTestProject("Automation-Read-Large");
	WriteProjectFile(*project, "Large.txt", std::string(FileTools::MaxTextSize, 'a'));
	WriteProjectFile(*project, "Larger.txt", std::string(FileTools::MaxTextSize + 1, 'a'));
	WriteProjectFile(*project, "Largest.bin", std::string(FileTools::MaxBinarySize + 1, 'a'));

	// A file far larger than tools give back, which they do not read to say so.
	const std::filesystem::path huge = project->GetAssetDirectory() / "Huge.bin";
	REQUIRE(FileSystem::WriteFileText(huge, "huge"));
	std::error_code error;
	std::filesystem::resize_file(huge, (uintmax_t)FileTools::MaxBinarySize * 16, error);
	REQUIRE_FALSE(error);
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });

	CHECK(fixture.CallForText("read_file", PathArguments("Large.txt")).size() == FileTools::MaxTextSize);
	CHECK(fixture.CallForError("read_file", PathArguments("Larger.txt")) == "The file 'Larger.txt' holds 1048577 bytes, more than read_file gives back as text (1048576).");

	Json arguments = PathArguments("Larger.txt");
	arguments["encoding"] = "base64";
	CHECK(fixture.CallForText("read_file", arguments).size() == (FileTools::MaxTextSize + 1 + 2) / 3 * 4);
	arguments["path"] = "Largest.bin";
	CHECK(fixture.CallForError("read_file", arguments) == "The file 'Largest.bin' holds 4194305 bytes, more than read_file gives back (4194304).");
	arguments["path"] = "huge.BIN";
	CHECK(fixture.CallForError("read_file", arguments) == "The file 'huge.BIN' holds 67108864 bytes, more than read_file gives back (4194304).");
	CHECK(fixture.CallForError("read_file", PathArguments("Huge.bin")) == "The file 'Huge.bin' holds 67108864 bytes, more than read_file gives back as text (1048576).");
}

TEST_CASE("Agents write the files of the project", "[editor][automation][files]")
{
	const Ref<Project> project = CreateFilesProject("Automation-Write");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	const std::filesystem::path assets = project->GetAssetDirectory();

	Json arguments = PathArguments("Scripts/Enemy.py");
	arguments["text"] = "class Enemy: pass\n";
	CHECK(fixture.CallForJson("write_file", arguments) == ParseJson(R"json({ "path": "Scripts/Enemy.py", "size": 18 })json"));
	CHECK(FileSystem::ReadFileText(assets / "Scripts" / "Enemy.py") == "class Enemy: pass\n");
	CHECK(fixture.CallForText("read_file", PathArguments("Scripts/Enemy.py")) == "class Enemy: pass\n");

	// Other bytes come in Base64, and replace what the file held as the disk spells it.
	const std::vector<uint8_t> bytes = { 0, 255, 128, '\n' };
	arguments = PathArguments("textures/box.PNG");
	arguments["base64"] = Base64::Encode(bytes);
	CHECK(fixture.CallForJson("write_file", arguments) == ParseJson(R"json({ "path": "Textures/Box.png", "size": 4 })json"));
	CHECK(ReadBytes(assets / "Textures" / "Box.png") == bytes);

	// The contents come in one form or the other.
	CHECK(fixture.CallForError("write_file", PathArguments("A.txt")) == "Give the contents of the file either as 'text' or as 'base64'.");
	arguments = PathArguments("A.txt");
	arguments["text"] = "a";
	arguments["base64"] = "YQ==";
	CHECK(fixture.CallForError("write_file", arguments) == "Give the contents of the file either as 'text' or as 'base64'.");
	arguments.erase("text");
	arguments["base64"] = "Y!==";
	CHECK(fixture.CallForError("write_file", arguments) == "'base64' holds no Base64.");
	CHECK_FALSE(FileSystem::Exists(assets / "A.txt"));

	// Paths that lead out of the assets.
	arguments = PathArguments("../A.txt");
	arguments["text"] = "a";
	fixture.ExpectErrors(1);
	const ToolResult refused = fixture.Call("write_file", arguments);
	CHECK(refused.IsError);
	REQUIRE(refused.Texts.size() == 2);
	CHECK(refused.Texts[0] == "The file could not be written.");
	CHECK_THAT(refused.Texts[1], StartsWith("Logged meanwhile:\nerror: '../A.txt' cannot be written"));
	CHECK_FALSE(FileSystem::Exists(project->GetProjectDirectory() / "A.txt"));
}

TEST_CASE("Agents import, create, rename, move and delete files of the project", "[editor][automation][files]")
{
	const Ref<Project> project = CreateFilesProject("Automation-Change");
	const std::filesystem::path source = CreateCleanDirectory("Automation-Change-Source");
	REQUIRE(FileSystem::WriteFileText(source / "Ball.png", "ball"));
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	const std::filesystem::path assets = project->GetAssetDirectory();

	Json arguments;
	arguments["sources"] = Json::array({ FileSystem::ToString(source / "Ball.png") });
	arguments["folder"] = "textures";
	CHECK(fixture.CallForJson("import_files", arguments) == ParseJson(R"json({ "imported": [ "Textures/Ball.png" ] })json"));
	CHECK(FileSystem::ReadFileText(assets / "Textures" / "Ball.png") == "ball");

	// A call that imports less than it was given fails, and says what it imported.
	arguments["sources"] = Json::array({ FileSystem::ToString(source / "Ball.png"), FileSystem::ToString(source / "Missing.png") });
	fixture.ExpectErrors(1);
	const ToolResult partly = fixture.Call("import_files", arguments);
	CHECK(partly.IsError);
	CHECK(ParseJson(partly.Texts[0]) == ParseJson(R"json({ "imported": [ "Textures/Ball 2.png" ] })json"));
	arguments["sources"] = Json::array({ "Ball.png" });
	CHECK(fixture.CallForError("import_files", arguments) == "Every source has to be an absolute path, and 'Ball.png' is none.");
	arguments["sources"] = Json::array();
	CHECK(fixture.CallForError("import_files", arguments) == "The arguments do not fit the tool 'import_files': 'sources' has to hold at least 1 item.");

	CHECK(fixture.CallForJson("create_folder", ParseJson(R"json({ "name": "Sounds" })json")) == ParseJson(R"json({ "path": "Sounds" })json"));
	CHECK(fixture.CallForJson("create_folder", ParseJson(R"json({ "parent": "sounds", "name": "Effects" })json")) == ParseJson(R"json({ "path": "Sounds/Effects" })json"));
	fixture.ExpectErrors(1);
	CHECK(fixture.CallForError("create_folder", ParseJson(R"json({ "name": "sounds" })json")) == "The folder could not be created.");

	CHECK(fixture.CallForJson("rename_file", ParseJson(R"json({ "path": "Sounds", "name": "Audio" })json")) == ParseJson(R"json({ "path": "Audio" })json"));
	CHECK(fixture.CallForJson("move_file", ParseJson(R"json({ "path": "Scripts/Player.py", "folder": "audio/effects" })json")) == ParseJson(R"json({ "path": "Audio/Effects/Player.py" })json"));
	CHECK(FileSystem::ReadFileText(assets / "Audio" / "Effects" / "Player.py") == "class Player: pass\n");
	fixture.ExpectErrors(2);
	CHECK(fixture.CallForError("rename_file", ParseJson(R"json({ "path": "Missing", "name": "Other" })json")) == "The file could not be renamed.");
	CHECK(fixture.CallForError("move_file", ParseJson(R"json({ "path": "Missing", "folder": "" })json")) == "The file could not be moved.");

	CHECK(fixture.CallForText("delete_file", PathArguments("Audio")) == "Deleted.");
	CHECK_FALSE(FileSystem::Exists(assets / "Audio"));
	fixture.ExpectErrors(1);
	CHECK(fixture.CallForError("delete_file", PathArguments("Audio")) == "The file could not be deleted.");

	// Files that other programs wrote are assets once the editor looks again.
	WriteProjectFile(*project, "Later.txt", "later");
	CHECK_FALSE(AssetManager::Exists("Later.txt"));
	CHECK(fixture.CallForText("refresh_files") == "The editor looked at the assets again.");
	CHECK(AssetManager::Exists("Later.txt"));
}

TEST_CASE("Components follow the files that agents rename and move", "[editor][automation][files]")
{
	const Ref<Project> project = CreateFilesProject("Automation-Follow");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	fixture.CallForJson("create_entity", ParseJson(R"json({ "name": "Crate", "components": { "SpriteRenderer": { "Texture": "Textures/Box.png" } } })json"));
	const Entity crate = fixture.FindEntity("Crate");

	CHECK(fixture.CallForJson("rename_file", ParseJson(R"json({ "path": "Textures/Box.png", "name": "Crate.png" })json")) == ParseJson(R"json({ "path": "Textures/Crate.png" })json"));
	CHECK(crate.GetComponent<SpriteRendererComponent>().Texture.GetPath() == "Textures/Crate.png");
	CHECK(fixture.CallForJson("move_file", ParseJson(R"json({ "path": "Textures", "folder": "Scripts" })json")) == ParseJson(R"json({ "path": "Scripts/Textures" })json"));
	CHECK(crate.GetComponent<SpriteRendererComponent>().Texture.GetPath() == "Scripts/Textures/Crate.png");
}

TEST_CASE("The tools for files need a project", "[editor][automation][files]")
{
	AutomationFixture fixture;
	const std::vector<std::pair<std::string, std::string>> calls = {
		{ "list_files", "{}" },
		{ "read_file", R"json({ "path": "Readme.txt" })json" },
		{ "write_file", R"json({ "path": "Readme.txt", "text": "" })json" },
		{ "import_files", R"json({ "sources": [ "Readme.txt" ] })json" },
		{ "create_folder", R"json({ "name": "Sounds" })json" },
		{ "rename_file", R"json({ "path": "Readme.txt", "name": "Notes.txt" })json" },
		{ "move_file", R"json({ "path": "Readme.txt", "folder": "Notes" })json" },
		{ "delete_file", R"json({ "path": "Readme.txt" })json" },
		{ "refresh_files", "{}" },
	};

	for (const auto& [tool, arguments] : calls)
	{
		INFO("The tool is " << tool);
		CHECK(fixture.CallForError(tool, ParseJson(arguments)) == "No project is open: open one with open_project or make one with new_project.");
	}
}
