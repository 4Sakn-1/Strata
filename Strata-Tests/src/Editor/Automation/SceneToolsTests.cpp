#include "Editor/Automation/AutomationTestUtils.h"
#include "Editor/EditorTestUtils.h"
#include "Game/GameTestUtils.h"
#include "TestUtils.h"

#include <Editor/EditorLayer.h>
#include <Editor/EditorScene.h>

#include <Strata/Core/FileSystem.h>
#include <Strata/Project/Project.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <system_error>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::StartsWith;

namespace {

	// A project with the scene 'Scenes/Level.stscene', which holds an entity named Boss.
	Ref<Project> CreateScenesProject(const std::string& directory)
	{
		const Ref<Project> project = CreateTestProject(directory, "Scenes");
		Scene level;
		level.CreateEntity("Boss");
		WriteProjectFile(*project, "Scenes/Level.stscene", SceneSerializer::Serialize(level));
		return project;
	}

	Json PathArguments(const std::string& path)
	{
		Json arguments;
		arguments["path"] = path;
		return arguments;
	}

	// Puts a directory in the place of a file, which no file can be written over then.
	void ReplaceWithDirectory(const std::filesystem::path& file)
	{
		std::error_code error;
		std::filesystem::remove_all(file, error);
		REQUIRE_FALSE(error);
		REQUIRE(std::filesystem::create_directory(file, error));
	}

}

TEST_CASE("Agents make, open and save scenes", "[editor][automation][scene]")
{
	const Ref<Project> project = CreateScenesProject("Automation-Scenes");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });

	// Found whatever the case of the path, and named as the file is.
	Json state = fixture.CallForJson("open_scene", PathArguments("scenes/level.stscene"));
	CHECK(state.at("scene").at("path") == "Scenes/Level.stscene");
	CHECK(state.at("scene").at("entities") == 1);
	CHECK(fixture.GetEditor().GetScene()->GetScene()->FindEntityByName("Boss"));

	// A new scene has a camera, and no file until it is saved with a path. What the scene
	// that was open had not saved is gone.
	fixture.GetScene().CreateEntity("Minion");
	state = fixture.CallForJson("new_scene");
	CHECK(state.at("scene").at("path") == "");
	CHECK(state.at("scene").at("entities") == 1);
	CHECK(state.at("scene").at("unsaved_changes") == false);
	CHECK(fixture.CallForError("save_scene") == "The scene has no file yet: give 'path', such as 'Scenes/Main.stscene'.");

	fixture.GetScene().CreateEntity("Hero");
	state = fixture.CallForJson("save_scene", PathArguments("Scenes/Second.stscene"));
	CHECK(state.at("scene").at("path") == "Scenes/Second.stscene");
	CHECK(state.at("scene").at("unsaved_changes") == false);

	// Saved into its file from then on.
	fixture.GetScene().CreateEntity("Sidekick");
	CHECK(fixture.CallForJson("get_editor_state").at("scene").at("unsaved_changes") == true);
	state = fixture.CallForJson("save_scene");
	CHECK(state.at("scene").at("unsaved_changes") == false);
	const std::optional<std::string> text = FileSystem::ReadFileText(project->GetAssetDirectory() / "Scenes" / "Second.stscene");
	REQUIRE(text);
	const Ref<Scene> saved = SceneSerializer::Deserialize(*text, "Second");
	REQUIRE(saved);
	CHECK(saved->FindEntityByName("Hero"));
	CHECK(saved->FindEntityByName("Sidekick"));

	// Paths that name no scene file.
	CHECK(fixture.CallForError("open_scene", PathArguments("Scenes/Missing.stscene")) == "There is no scene file 'Scenes/Missing.stscene' in the assets.");
	CHECK(fixture.CallForError("open_scene", PathArguments("Scenes/Level.png")) == "'Scenes/Level.png' is no asset path of a scene file, whose name ends in .stscene.");
	CHECK(fixture.CallForError("save_scene", PathArguments("Scenes/Third.txt")) == "'Scenes/Third.txt' is no asset path of a scene file, whose name ends in .stscene.");

	// Paths that no file of the assets can have, which are refused before anything is logged.
	const std::string outside = "'../Outside.stscene' cannot be the asset path of a file: asset paths stay inside the asset directory, and none of their parts starts with a dot, is __pycache__ or ends in .meta.";
	CHECK(fixture.CallForError("open_scene", PathArguments("../Outside.stscene")) == outside);
	for (const std::string path : { "Scenes/__pycache__/Third.stscene", "Old.meta/Third.stscene", ".Hidden/Third.stscene" })
	{
		INFO("The path is " << path);
		CHECK_THAT(fixture.CallForError("save_scene", PathArguments(path)), StartsWith("'" + path + "' cannot be the asset path of a file: "));
	}
	CHECK(fixture.CallForError("open_scene", Json::object()) == "The arguments do not fit the tool 'open_scene': 'path' is missing.");

	// Files that other programs wrote are found, and refused when they hold no scene.
	WriteProjectFile(*project, "Scenes/Broken.stscene", "{ \"Version\": ");
	fixture.ExpectErrors(1);
	CHECK(fixture.CallForError("open_scene", PathArguments("Scenes/Broken.stscene")) == "The scene 'Scenes/Broken.stscene' could not be opened.");
	CHECK(fixture.GetScene().GetPath() == "Scenes/Second.stscene");

	// Files that cannot be written.
	ReplaceWithDirectory(project->GetAssetDirectory() / "Scenes" / "Third.stscene");
	fixture.ExpectErrors(1);
	CHECK(fixture.CallForError("save_scene", PathArguments("Scenes/Third.stscene")) == "The scene could not be saved as 'Scenes/Third.stscene'.");
	CHECK(fixture.GetScene().GetPath() == "Scenes/Second.stscene");

	ReplaceWithDirectory(project->GetAssetDirectory() / "Scenes" / "Second.stscene");
	fixture.ExpectErrors(1);
	CHECK(fixture.CallForError("save_scene") == "The scene could not be saved.");
}

TEST_CASE("Agents choose the scene that the game starts with", "[editor][automation][scene]")
{
	const Ref<Project> project = CreateScenesProject("Automation-Start-Scene");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });

	CHECK(fixture.CallForError("set_start_scene") == "The scene has no file yet: save it with save_scene first.");

	Json state = fixture.CallForJson("set_start_scene", PathArguments("scenes/LEVEL.stscene"));
	CHECK(state.at("project").at("start_scene") == "Scenes/Level.stscene");
	Ref<Project> saved = Project::Load(project->GetProjectFile());
	REQUIRE(saved);
	CHECK(saved->GetSpecification().StartScene == "Scenes/Level.stscene");

	// Without a path, the scene that is open.
	fixture.CallForJson("save_scene", PathArguments("Scenes/Main.stscene"));
	state = fixture.CallForJson("set_start_scene");
	CHECK(state.at("project").at("start_scene") == "Scenes/Main.stscene");
	saved = Project::Load(project->GetProjectFile());
	REQUIRE(saved);
	CHECK(saved->GetSpecification().StartScene == "Scenes/Main.stscene");

	CHECK(fixture.CallForError("set_start_scene", PathArguments("Scenes/Missing.stscene")) == "There is no scene file 'Scenes/Missing.stscene' in the assets.");
	CHECK(fixture.CallForError("set_start_scene", PathArguments("Scenes")) == "'Scenes' is no asset path of a scene file, whose name ends in .stscene.");

	// A project file that cannot be written keeps the game where it started.
	ReplaceWithDirectory(project->GetProjectFile());
	fixture.ExpectErrors(2);
	CHECK(fixture.CallForError("set_start_scene", PathArguments("Scenes/Level.stscene")) == "The project could not take the scene 'Scenes/Level.stscene'.");
	CHECK(fixture.CallForError("set_start_scene") == "The project could not take the scene.");
	CHECK(fixture.GetEditor().GetProject()->GetSpecification().StartScene == "Scenes/Main.stscene");
}

TEST_CASE("Agents light the scene", "[editor][automation][scene]")
{
	const Ref<Project> project = CreateTestProject("Automation-Ambient");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });

	const Json result = fixture.CallForJson("set_ambient_color", ParseJson(R"json({ "color": [0.2, 0.3, 0.4] })json"));
	CHECK(result == ParseJson(R"json({ "ambient_color": [0.2, 0.3, 0.4] })json"));
	CHECK(fixture.GetScene().GetScene()->GetAmbientColor() == glm::vec3(0.2f, 0.3f, 0.4f));
	CHECK(fixture.GetScene().GetUndoName() == "Change Ambient Color");

	// Brighter than white, but neither darker than black nor beyond what a float holds.
	fixture.CallForJson("set_ambient_color", ParseJson(R"json({ "color": [2, 0, 1] })json"));
	CHECK(fixture.GetScene().GetScene()->GetAmbientColor() == glm::vec3(2.0f, 0.0f, 1.0f));
	CHECK(fixture.CallForError("set_ambient_color", ParseJson(R"json({ "color": [-1, 0, 0] })json")) == "The arguments do not fit the tool 'set_ambient_color': 'color[0]' has to be at least 0.");
	CHECK(fixture.CallForError("set_ambient_color", ParseJson(R"json({ "color": [1e39, 0, 0] })json")) == "'color' holds a number that is too large.");
	CHECK(fixture.CallForError("set_ambient_color", ParseJson(R"json({ "color": [1, 1] })json")) == "The arguments do not fit the tool 'set_ambient_color': 'color' has to hold at least 3 items.");
	CHECK(fixture.GetScene().GetScene()->GetAmbientColor() == glm::vec3(2.0f, 0.0f, 1.0f));
}

TEST_CASE("Agents go back and forth through the history of the scene", "[editor][automation][scene]")
{
	const Ref<Project> project = CreateTestProject("Automation-History");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorScene& scene = fixture.GetScene();

	CHECK(fixture.CallForError("undo") == "There is nothing to undo.");
	CHECK(fixture.CallForError("redo") == "There is nothing to redo.");

	scene.CreateEntity("Ship");
	scene.SetAmbientColor({ 0.5f, 0.5f, 0.5f });

	CHECK(fixture.CallForJson("undo") == ParseJson(R"json({ "undo": "Create Ship", "redo": "Change Ambient Color", "undone": "Change Ambient Color" })json"));
	CHECK(scene.GetScene()->GetAmbientColor() == glm::vec3(1.0f));
	CHECK(fixture.CallForJson("undo") == ParseJson(R"json({ "undo": null, "redo": "Create Ship", "undone": "Create Ship" })json"));
	CHECK(scene.GetScene()->GetEntityCount() == 1);
	CHECK(fixture.CallForError("undo") == "There is nothing to undo.");

	CHECK(fixture.CallForJson("redo") == ParseJson(R"json({ "undo": "Create Ship", "redo": "Change Ambient Color", "redone": "Create Ship" })json"));
	CHECK(scene.GetScene()->FindEntityByName("Ship"));
	CHECK(fixture.CallForJson("redo") == ParseJson(R"json({ "undo": "Change Ambient Color", "redo": null, "redone": "Change Ambient Color" })json"));
	CHECK(scene.GetScene()->GetAmbientColor() == glm::vec3(0.5f));
	CHECK(fixture.CallForError("redo") == "There is nothing to redo.");
}

TEST_CASE("What the user is changing still is a step of its own before agents undo or redo", "[editor][automation][scene]")
{
	const Ref<Project> project = CreateTestProject("Automation-HistoryWhileChanging");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorScene& scene = fixture.GetScene();
	const Entity ship = scene.CreateEntity("Ship");

	SECTION("undo takes it back")
	{
		// The user drags the ship and has not let go yet.
		scene.BeginChange("Move Ship");
		scene.Record(ship);
		ship.GetComponent<TransformComponent>().Translation.x = 3.0f;

		CHECK(fixture.CallForJson("undo") == ParseJson(R"json({ "undo": "Create Ship", "redo": "Move Ship", "undone": "Move Ship" })json"));
		CHECK_FALSE(scene.IsChanging());
		CHECK(ship.GetComponent<TransformComponent>().Translation.x == 0.0f);
	}

	SECTION("a change that changed nothing is no step")
	{
		scene.BeginChange("Move Ship");
		scene.Record(ship);

		CHECK(fixture.CallForJson("undo") == ParseJson(R"json({ "undo": null, "redo": "Create Ship", "undone": "Create Ship" })json"));
		CHECK_FALSE(scene.IsChanging());
	}

	SECTION("redo finds that it has replaced what was undone")
	{
		scene.SetAmbientColor({ 0.5f, 0.5f, 0.5f });
		CHECK(fixture.CallForJson("undo").at("undone") == "Change Ambient Color");

		scene.BeginChange("Move Ship");
		scene.Record(ship);
		ship.GetComponent<TransformComponent>().Translation.x = 3.0f;

		CHECK(fixture.CallForError("redo") == "There is nothing to redo.");
		CHECK_FALSE(scene.IsChanging());
		CHECK(scene.GetUndoName() == "Move Ship");
		CHECK(scene.GetScene()->GetAmbientColor() == glm::vec3(1.0f));
	}
}

TEST_CASE("The tools of scenes, entities and images need a project", "[editor][automation][scene]")
{
	AutomationFixture fixture;
	const char* calls[][2] = {
		{ "new_scene", "{}" },
		{ "open_scene", R"json({ "path": "Scenes/Main.stscene" })json" },
		{ "save_scene", "{}" },
		{ "set_start_scene", "{}" },
		{ "set_ambient_color", R"json({ "color": [0, 0, 0] })json" },
		{ "undo", "{}" },
		{ "redo", "{}" },
		{ "list_entities", "{}" },
		{ "get_entities", R"json({ "ids": [ "1" ] })json" },
		{ "create_entity", "{}" },
		{ "update_entity", R"json({ "id": "1" })json" },
		{ "delete_entities", R"json({ "ids": [ "1" ] })json" },
		{ "duplicate_entity", R"json({ "id": "1" })json" },
		{ "select_entity", R"json({ "id": null })json" },
		{ "instantiate_prefab", R"json({ "path": "Prefabs/Enemy.stprefab" })json" },
		{ "save_prefab", R"json({ "id": "1", "path": "Prefabs/Enemy.stprefab" })json" },
		{ "render_scene", "{}" },
		{ "create_image", R"json({ "path": "Textures/Red.png", "fill": "#FF0000", "width": 1, "height": 1 })json" },
		{ "set_texture_settings", R"json({ "path": "Textures/Red.png", "filter": "Nearest" })json" }
	};

	for (const auto& [name, arguments] : calls)
	{
		INFO("The tool is " << name);
		CHECK(fixture.CallForError(name, ParseJson(arguments)) == "No project is open: open one with open_project or make one with new_project.");
	}

	// What needs no project.
	CHECK(fixture.CallForJson("get_component_schemas").at("type") == "object");
}
