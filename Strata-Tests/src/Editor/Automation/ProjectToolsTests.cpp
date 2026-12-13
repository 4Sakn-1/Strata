#include "Editor/Automation/AutomationTestUtils.h"
#include "Editor/EditorTestUtils.h"
#include "TestUtils.h"

#include <Editor/Automation/EditorAutomation.h>
#include <Editor/EditorLayer.h>
#include <Editor/EditorScene.h>

#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Log.h>
#include <Strata/Game/GameExporter.h>
#include <Strata/Project/Project.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <string>
#include <system_error>

using namespace Strata;
using namespace Strata::Tests;

TEST_CASE("Agents learn what the editor has open", "[editor][automation]")
{
	SECTION("Nothing")
	{
		AutomationFixture fixture;
		const Json state = fixture.CallForJson("get_editor_state");
		CHECK(state.at("project").is_null());
		CHECK(state.at("scene").is_null());
		CHECK(state.at("game") == ParseJson(R"json({ "playing": false, "paused": false, "waits_for_tools": false, "picture": null, "exit_code": null })json"));
		CHECK(state.at("log").at("next") == Log::GetMessageCount());
	}

	SECTION("A project, its scene and its game")
	{
		const Ref<Project> project = CreateTestProject("Automation-State", "Grüße ✓ Game");
		AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });

		Json state = fixture.CallForJson("get_editor_state");
		CHECK(state.at("project") == ParseJson(R"json({
			"name": "Grüße ✓ Game",
			"project_file": ")json" + FileSystem::ToString(project->GetProjectFile()) + R"json(",
			"asset_directory": ")json" + FileSystem::ToString(project->GetAssetDirectory()) + R"json(",
			"start_scene": ""
		})json"));
		CHECK(state.at("scene") == ParseJson(R"json({
			"path": "",
			"name": "Untitled",
			"unsaved_changes": false,
			"entities": 1,
			"ambient_color": [1, 1, 1],
			"selected_entity": null,
			"undo": null,
			"redo": null
		})json"));
		CHECK(state.at("game") == ParseJson(R"json({ "playing": false, "paused": false, "waits_for_tools": false, "picture": null, "exit_code": null })json"));

		// Changes, the selection and the history.
		EditorScene& scene = fixture.GetScene();
		const Entity ship = scene.CreateEntity("Ship");
		scene.SelectEntity(ship);
		state = fixture.CallForJson("get_editor_state");
		CHECK(state.at("scene").at("unsaved_changes") == true);
		CHECK(state.at("scene").at("entities") == 2);
		CHECK(state.at("scene").at("selected_entity") == JsonUtils::FromUUID(ship.GetUUID()));
		CHECK(state.at("scene").at("undo") == "Create Ship");
		CHECK(state.at("scene").at("redo").is_null());

		scene.Undo();
		state = fixture.CallForJson("get_editor_state");
		CHECK(state.at("scene").at("entities") == 1);
		CHECK(state.at("scene").at("undo").is_null());
		CHECK(state.at("scene").at("redo") == "Create Ship");

		scene.SetAmbientColor({ 0.25f, 0.5f, 0.75f });
		state = fixture.CallForJson("get_editor_state");
		CHECK(state.at("scene").at("ambient_color") == ParseJson("[0.25, 0.5, 0.75]"));

		REQUIRE(fixture.GetEditor().PlayGame());
		state = fixture.CallForJson("get_editor_state");
		CHECK(state.at("game") == ParseJson(R"json({ "playing": true, "paused": false, "waits_for_tools": false, "picture": null, "exit_code": null })json"));
	}
}

TEST_CASE("Agents make, open and close projects", "[editor][automation]")
{
	AutomationFixture fixture;
	const std::filesystem::path directory = CreateCleanDirectory("Automation-Projects") / "Space Game";
	const std::string directoryText = FileSystem::ToString(directory);

	Json arguments;
	arguments["directory"] = directoryText;
	arguments["name"] = "Space Game";
	Json state = fixture.CallForJson("new_project", arguments);
	CHECK(state.at("project").at("name") == "Space Game");
	CHECK(state.at("project").at("project_file") == directoryText + "/Space Game.stproj");
	CHECK(state.at("project").at("asset_directory") == directoryText + "/Assets");
	CHECK(state.at("project").at("start_scene") == "Scenes/Main.stscene");
	CHECK(state.at("scene").at("path") == "Scenes/Main.stscene");
	CHECK(FileSystem::Exists(directory / "Assets" / "Scenes" / "Main.stscene"));

	// Where a project is, no other is made.
	CHECK(fixture.CallForError("new_project", arguments) == "'" + directoryText + "' holds files already: a project needs a directory of its own. Name one that is not there yet, or an empty one.");

	CHECK(fixture.CallForText("close_project") == "The project is closed.");
	CHECK_FALSE(fixture.GetEditor().GetProject());
	CHECK(fixture.CallForText("close_project") == "No project was open.");

	Json openArguments;
	openArguments["project_file"] = directoryText + "/Space Game.stproj";
	state = fixture.CallForJson("open_project", openArguments);
	CHECK(state.at("project").at("name") == "Space Game");
	CHECK(state.at("scene").at("path") == "Scenes/Main.stscene");

	// What cannot be opened leaves what is open.
	openArguments["project_file"] = directoryText + "/Missing.stproj";
	fixture.ExpectErrors(1);
	CHECK(fixture.CallForError("open_project", openArguments) == "The project could not be opened.");
	REQUIRE(fixture.GetEditor().GetProject());
	CHECK(fixture.GetEditor().GetProject()->GetSpecification().Name == "Space Game");

	// Names that no file can have.
	arguments["directory"] = FileSystem::ToString(CreateCleanDirectory("Automation-Projects-Name"));
	arguments["name"] = "Space/Game";
	CHECK(fixture.CallForError("new_project", arguments) == "'Space/Game' cannot be the name of a project: it has to work as the name of a file, as the files of the game are named after it.");

	// Directories that cannot be made.
	const std::filesystem::path file = CreateCleanDirectory("Automation-Projects-File") / "File.txt";
	REQUIRE(FileSystem::WriteFileText(file, "A file"));
	arguments["directory"] = FileSystem::ToString(file / "Game");
	arguments["name"] = "Space Game";
	fixture.ExpectErrors(1);
	CHECK(fixture.CallForError("new_project", arguments) == "The project could not be made.");
	CHECK(fixture.GetEditor().GetProject()->GetSpecification().Name == "Space Game");
}

TEST_CASE("Agents make projects only in directories of their own", "[editor][automation]")
{
	// The directory of another project, whose scene a new one would replace.
	const Ref<Project> other = CreateTestProject("Automation-Projects-Other", "Other Game");
	const std::filesystem::path scene = other->GetAssetDirectory() / "Scenes" / "Main.stscene";
	REQUIRE(FileSystem::WriteFileText(scene, "The scene of the other game"));

	AutomationFixture fixture;
	Json arguments;
	arguments["directory"] = FileSystem::ToString(other->GetProjectDirectory());
	arguments["name"] = "Space Game";
	CHECK(fixture.CallForError("new_project", arguments) == "'" + FileSystem::ToString(other->GetProjectDirectory()) + "' holds files already: a project needs a directory of its own. Name one that is not there yet, or an empty one.");
	CHECK_FALSE(fixture.GetEditor().GetProject());
	CHECK(FileSystem::ReadFileText(scene).value() == "The scene of the other game");
	CHECK_FALSE(FileSystem::Exists(other->GetProjectDirectory() / "Space Game.stproj"));

	// A file is no directory, and an empty directory is one of its own.
	const std::filesystem::path empty = CreateCleanDirectory("Automation-Projects-Empty");
	arguments["directory"] = FileSystem::ToString(other->GetProjectFile());
	CHECK_THAT(fixture.CallForError("new_project", arguments), Catch::Matchers::StartsWith("'" + FileSystem::ToString(other->GetProjectFile()) + "' holds files already"));
	arguments["directory"] = FileSystem::ToString(empty);
	CHECK(fixture.CallForJson("new_project", arguments).at("project").at("name") == "Space Game");
}

TEST_CASE("Agents name projects by absolute paths", "[editor][automation]")
{
	AutomationFixture fixture;
	CHECK(fixture.CallForError("new_project", ParseJson(R"json({ "directory": "Games/Space", "name": "Space" })json")) == "'directory' has to be an absolute path, not 'Games/Space'.");
	CHECK(fixture.CallForError("open_project", ParseJson(R"json({ "project_file": "Space.stproj" })json")) == "'project_file' has to be an absolute path, not 'Space.stproj'.");
	CHECK(fixture.CallForError("new_project", ParseJson(R"json({ "directory": "Games" })json")) == "The arguments do not fit the tool 'new_project': 'name' is missing.");
	CHECK(fixture.CallForError("new_project", ParseJson(R"json({ "directory": "", "name": "Space" })json")) == "The arguments do not fit the tool 'new_project': 'directory' cannot be empty.");
	CHECK(fixture.CallForError("open_project", ParseJson(R"json({ "project_file": "Space.stproj", "scene": "Main" })json")) == "The arguments do not fit the tool 'open_project': 'scene' is unknown: the value takes project_file.");
	CHECK_FALSE(fixture.GetEditor().GetProject());
}

TEST_CASE("Agents read and change the settings of the project", "[editor][automation]")
{
	const Ref<Project> project = CreateTestProject("Automation-Settings", "Blocks");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorLayer& editor = fixture.GetEditor();

	// As the project file holds them, but for the asset directory, which stays as it is.
	const Json defaults = ParseJson(R"json({ "settings": {
		"Name": "Blocks",
		"StartScene": "",
		"Window": { "Width": 1280, "Height": 720, "Resizable": true, "Fullscreen": false, "VSync": true },
		"Rendering": { "DefaultTextureFilter": "Linear" },
		"Physics": { "Gravity": [0, -9.81], "StepsPerSecond": 60, "SubSteps": 4, "MaxStepsPerFrame": 8 }
	} })json");
	CHECK(fixture.CallForJson("get_project_settings") == defaults);

	// What is given changes, what is left out stays, and the project file keeps it.
	fixture.CallForJson("save_scene", ParseJson(R"json({ "path": "Scenes/Main.stscene" })json"));
	Json settings = fixture.CallForJson("set_project_settings", ParseJson(R"json({ "settings": {
		"Name": "Falling Blocks",
		"StartScene": "scenes/main.stscene",
		"Window": { "Width": 400, "Resizable": false },
		"Rendering": { "DefaultTextureFilter": "Nearest" },
		"Physics": { "Gravity": [0, -20], "SubSteps": 8 }
	} })json"));
	const Json changed = ParseJson(R"json({ "settings": {
		"Name": "Falling Blocks",
		"StartScene": "Scenes/Main.stscene",
		"Window": { "Width": 400, "Height": 720, "Resizable": false, "Fullscreen": false, "VSync": true },
		"Rendering": { "DefaultTextureFilter": "Nearest" },
		"Physics": { "Gravity": [0, -20], "StepsPerSecond": 60, "SubSteps": 8, "MaxStepsPerFrame": 8 }
	} })json");
	CHECK(settings == changed);
	CHECK(fixture.CallForJson("get_project_settings") == changed);
	CHECK(fixture.CallForJson("get_editor_state").at("project").at("name") == "Falling Blocks");
	const Ref<Project> saved = Project::Load(project->GetProjectFile());
	REQUIRE(saved);
	CHECK(saved->GetSpecification().Name == "Falling Blocks");
	CHECK(saved->GetSpecification().StartScene == "Scenes/Main.stscene");
	CHECK(saved->GetSpecification().WindowWidth == 400);
	CHECK(saved->GetSpecification().Physics.SubSteps == 8);
	CHECK(saved->GetSpecification().AssetDirectory == "Assets");

	// What cannot be taken changes nothing.
	CHECK(fixture.CallForError("set_project_settings", ParseJson(R"json({ "settings": { "Name": "Falling/Blocks", "SubSteps": 2 } })json"))
		== "The arguments do not fit the tool 'set_project_settings': 'settings.SubSteps' is unknown: 'settings' takes Name, StartScene, Window, Rendering, Physics.");
	CHECK(fixture.CallForError("set_project_settings", ParseJson(R"json({ "settings": { "AssetDirectory": "Elsewhere" } })json"))
		== "The arguments do not fit the tool 'set_project_settings': 'settings.AssetDirectory' is unknown: 'settings' takes Name, StartScene, Window, Rendering, Physics.");
	CHECK(fixture.CallForError("set_project_settings", ParseJson(R"json({ "settings": { "Name": "Falling/Blocks", "Window": { "Width": 300 } } })json"))
		== "'Falling/Blocks' cannot be the name of the game: it has to work as the name of a file, as the files of the game are named after it.");
	CHECK(fixture.CallForError("set_project_settings", ParseJson(R"json({ "settings": { "StartScene": "Scenes/Missing.stscene" } })json"))
		== "There is no scene file 'Scenes/Missing.stscene' in the assets.");
	CHECK(fixture.CallForError("set_project_settings", ParseJson(R"json({ "settings": { "StartScene": "../Outside.stscene" } })json"))
		== "'../Outside.stscene' cannot be the asset path of a file: asset paths stay inside the asset directory, and none of their parts starts with a dot, is __pycache__ or ends in .meta.");
	CHECK(fixture.CallForError("set_project_settings", ParseJson(R"json({ "settings": { "Window": { "Height": 800 }, "Physics": { "Gravity": [0, 1e39] } } })json"))
		== "Nothing was changed, as these values cannot be used:\n- settings: 'Gravity' is [0,1e+39], not 2 numbers from -3.4028235e+38 to 3.4028235e+38");
	CHECK(fixture.CallForError("set_project_settings", ParseJson(R"json({ "settings": { "Window": { "Width": 15 } } })json"))
		== "The arguments do not fit the tool 'set_project_settings': 'settings.Window.Width' has to be at least 16.");
	CHECK(fixture.CallForError("set_project_settings", ParseJson(R"json({ "settings": { "Physics": { "StepsPerSecond": 1001 } } })json"))
		== "The arguments do not fit the tool 'set_project_settings': 'settings.Physics.StepsPerSecond' can be at most 1000.");
	CHECK(fixture.CallForError("set_project_settings", ParseJson(R"json({ "settings": { "Rendering": { "DefaultTextureFilter": "Smooth" } } })json"))
		.starts_with("The arguments do not fit the tool 'set_project_settings': 'settings.Rendering.DefaultTextureFilter' "));
	CHECK(fixture.CallForJson("get_project_settings") == changed);

	// A name that is no new one is taken as it is, and no start scene is one.
	settings = fixture.CallForJson("set_project_settings", ParseJson(R"json({ "settings": { "Name": "Falling Blocks", "StartScene": "" } })json"));
	CHECK(settings.at("settings").at("StartScene") == "");
	CHECK(editor.GetProject()->GetSpecification().StartScene.empty());

	// A project that cannot be saved keeps what it had.
	std::error_code error;
	REQUIRE(std::filesystem::remove(project->GetProjectFile(), error));
	REQUIRE(FileSystem::CreateDirectories(project->GetProjectFile()));
	fixture.ExpectErrors(1);
	CHECK(fixture.CallForError("set_project_settings", ParseJson(R"json({ "settings": { "Name": "Sun" } })json"))
		== "The project could not be saved, and keeps the settings it had.");
	CHECK(editor.GetProject()->GetSpecification().Name == "Falling Blocks");
}

TEST_CASE("Agents export the game as it is saved", "[editor][automation]")
{
	const Ref<Project> project = CreateTestProject("Automation-Export", "Blocks");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });

	// A game needs a scene to start with.
	CHECK(fixture.CallForError("export_game") == "The project names no scene for the game to start with: set_start_scene chooses one.");
	fixture.CallForJson("save_scene", ParseJson(R"json({ "path": "Scenes/Main.stscene" })json"));
	fixture.CallForJson("set_start_scene");

	// Into the directory of the project, named after the game, unless the agent says where.
	const std::filesystem::path directory = project->GetProjectDirectory() / "Blocks";
	const std::string executable = GameExporter::GetExecutableName("Blocks");
	Json result = fixture.CallForJson("export_game");
	CHECK(result.at("directory") == FileSystem::ToString(directory));
	CHECK(result.at("executable") == FileSystem::ToString(directory / executable));
	CHECK(result.at("unsaved_changes_left_out") == false);
	// The game is made of the runtime that was built with the editor, which says how.
#if defined(ST_DEBUG)
	CHECK(result.at("configuration") == "Debug");
#elif defined(ST_RELEASE)
	CHECK(result.at("configuration") == "Release");
#else
	CHECK(result.at("configuration") == "Dist");
#endif
	CHECK(FileSystem::IsFile(directory / executable));
	CHECK(FileSystem::IsFile(directory / Project::PackFileName));

	// Changes that are not saved are left out, which the agent hears of.
	fixture.GetScene().CreateEntity("Ship");
	const std::filesystem::path elsewhere = CreateCleanDirectory("Automation-Export-Elsewhere") / "Out";
	Json arguments;
	arguments["directory"] = FileSystem::ToString(elsewhere) + "/";
	result = fixture.CallForJson("export_game", arguments);
	CHECK(result.at("directory") == FileSystem::ToString(elsewhere));
	CHECK(result.at("executable") == FileSystem::ToString(elsewhere / executable));
	CHECK(result.at("unsaved_changes_left_out") == true);
	CHECK(FileSystem::IsFile(elsewhere / executable));

	// Directories that cannot be used.
	CHECK(fixture.CallForError("export_game", ParseJson(R"json({ "directory": "Out" })json")) == "'directory' has to be an absolute path, not 'Out'.");
	arguments["directory"] = FileSystem::ToString(project->GetAssetDirectory() / "Game");
	fixture.ExpectErrors(1);
	CHECK(fixture.CallForError("export_game", arguments) == "The game could not be exported, and the directory is as it was: the messages of the log say why.");
	CHECK_FALSE(FileSystem::Exists(project->GetAssetDirectory() / "Game"));
}

TEST_CASE("Agents leave the settings that they do not change as they are", "[editor][automation]")
{
	// A project file can hold a name that no file can have, and a start scene whose file is
	// gone, which the editor cannot open.
	const Ref<Project> project = CreateTestProject("Automation-Settings-Kept", "Blocks");
	project->GetSpecification().Name = "Falling/Blocks";
	project->GetSpecification().StartScene = "scenes/gone.stscene";
	REQUIRE(project->Save());
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	fixture.ExpectErrors(1);

	// What is left out stays as it is.
	Json settings = fixture.CallForJson("set_project_settings", ParseJson(R"json({ "settings": { "Window": { "Width": 800 } } })json"));
	CHECK(settings.at("settings").at("Name") == "Falling/Blocks");
	CHECK(settings.at("settings").at("StartScene") == "scenes/gone.stscene");
	CHECK(settings.at("settings").at("Window").at("Width") == 800);

	// What get_project_settings gives back can be sent back with a change.
	Json given = fixture.CallForJson("get_project_settings");
	given["settings"]["Window"]["Height"] = 600;
	settings = fixture.CallForJson("set_project_settings", given);
	CHECK(settings == given);
	const Ref<Project> saved = Project::Load(project->GetProjectFile());
	REQUIRE(saved);
	CHECK(saved->GetSpecification().Name == "Falling/Blocks");
	CHECK(saved->GetSpecification().StartScene == "scenes/gone.stscene");
	CHECK(saved->GetSpecification().WindowWidth == 800);
	CHECK(saved->GetSpecification().WindowHeight == 600);

	// A new name or start scene has to be one that can be used.
	CHECK(fixture.CallForError("set_project_settings", ParseJson(R"json({ "settings": { "Name": "Falling/Bricks" } })json"))
		== "'Falling/Bricks' cannot be the name of the game: it has to work as the name of a file, as the files of the game are named after it.");
	CHECK(fixture.CallForError("set_project_settings", ParseJson(R"json({ "settings": { "StartScene": "scenes/other.stscene" } })json"))
		== "There is no scene file 'scenes/other.stscene' in the assets.");
}

TEST_CASE("The tools of the settings and of exports need a project", "[editor][automation]")
{
	AutomationFixture fixture;
	const char* calls[][2] = {
		{ "get_project_settings", "{}" },
		{ "set_project_settings", R"json({ "settings": {} })json" },
		{ "export_game", "{}" }
	};
	for (const auto& [name, arguments] : calls)
	{
		INFO("The tool is " << name);
		CHECK(fixture.CallForError(name, ParseJson(arguments)) == "No project is open: open one with open_project or make one with new_project.");
	}
}
