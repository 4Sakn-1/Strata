#include "Editor/EditorTestUtils.h"
#include "Game/GameTestUtils.h"
#include "Scene/SceneTestUtils.h"
#include "Scripting/ScriptTestUtils.h"
#include "TestUtils.h"

#include <Editor/EditorLayer.h>
#include <Editor/EditorScene.h>
#include <Editor/PropertiesPanel.h>
#include <Editor/RecentProjects.h>
#include <Editor/SceneHierarchyPanel.h>
#include <Editor/ViewportPanel.h>

#include <Strata/Asset/AssetManager.h>
#include <Strata/Core/Application.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Events/ApplicationEvent.h>
#include <Strata/Game/GameExporter.h>
#include <Strata/ImGui/ImGuiItemRecorder.h>
#include <Strata/Physics/PhysicsSettings.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Renderer/Texture.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;

namespace {

	using Names = std::vector<std::string>;

	// The window that ImGui gives the menu bar.
	constexpr std::string_view c_MenuBar = "##MainMenuBar";

	Names GetSceneNames(EditorFixture& fixture)
	{
		return GetNames(GetAllEntities(*fixture.GetScene().GetScene()));
	}

	// A project whose game starts with the scene "Scenes/Level.stscene", of a ship and a rock.
	Ref<Project> CreateProjectWithLevel(const std::string& directory)
	{
		const Ref<Project> project = CreateTestProject(directory, "Space Game");
		Scene scene;
		scene.CreateEntity("Ship");
		scene.CreateEntity("Rock");
		REQUIRE(SceneSerializer::Save(scene, project->GetAssetDirectory() / "Scenes" / "Level.stscene"));
		project->GetSpecification().StartScene = "Scenes/Level.stscene";
		REQUIRE(project->Save());
		return project;
	}

	// Opens a menu of the menu bar and clicks one of its items.
	void ChooseMenuItem(EditorFixture& fixture, std::string_view menu, std::string_view item)
	{
		fixture.ClickItem(menu, c_MenuBar);
		// The window of a menu shows its name.
		fixture.ClickItem(item, menu);
		// What the item opens appears in the frames after.
		fixture.RunFrames(2);
	}

	// Clicks an item of the submenu Open Recent of the menu File. A menu inside a menu is a
	// child window of it, which has its items.
	void ChooseRecentItem(EditorFixture& fixture, std::string_view item)
	{
		fixture.ClickItem("File", c_MenuBar);
		fixture.ClickItem("Open Recent", "File");
		fixture.ClickItem(item, "File");
		fixture.RunFrames(2);
	}

	// Replaces the text of a field that the user clicks into with @p text, and confirms it.
	void ReplaceText(EditorFixture& fixture, std::string_view field, std::string_view window, std::string_view text)
	{
		fixture.ClickItem(field, window);
		fixture.PressKey(Key::A, KeyModifiers::Command);
		fixture.Type(text);
		fixture.PressKey(Key::Enter);
		fixture.RunFrames();
	}

	void RequestWindowClose(EditorFixture& fixture)
	{
		WindowCloseEvent event;
		fixture.GetApplication().OnEvent(event);
		fixture.RunFrames(2);
	}

}

TEST_CASE("The editor makes new projects with a first scene that starts the game", "[editor][editorlayer]")
{
	EditorFixture fixture;
	EditorLayer& editor = fixture.GetEditor();
	const std::filesystem::path directory = CreateCleanDirectory("Editor-Layer-New") / "Space Game";

	REQUIRE(editor.NewProject(directory, "Space Game"));
	const Ref<Project> project = editor.GetProject();
	REQUIRE(project);
	CHECK(Project::GetActive() == project);
	CHECK(project->GetProjectFile() == directory / "Space Game.stproj");
	CHECK(project->GetSpecification().StartScene == "Scenes/Main.stscene");

	EditorScene& scene = fixture.GetScene();
	CHECK(scene.GetPath() == "Scenes/Main.stscene");
	CHECK_FALSE(scene.HasUnsavedChanges());
	CHECK(GetSceneNames(fixture) == Names{ "Main Camera" });
	CHECK(FileSystem::Exists(project->GetAssetDirectory() / "Scenes" / "Main.stscene"));

	// The project file says so too.
	const Ref<Project> saved = Project::Load(project->GetProjectFile());
	REQUIRE(saved);
	CHECK(saved->GetSpecification().StartScene == "Scenes/Main.stscene");

	fixture.RunFrames();
	CHECK(editor.GetWindowTitle() == "Main - Space Game - Strata Editor");

	// A project is not made where one is already; what is open stays open.
	fixture.ExpectErrors(1);
	CHECK_FALSE(editor.NewProject(directory, "Space Game"));
	CHECK(editor.GetProject() == project);
	CHECK(Project::GetActive() == project);
}

TEST_CASE("The editor makes new projects only in directories of their own", "[editor][editorlayer]")
{
	EditorFixture fixture;
	EditorLayer& editor = fixture.GetEditor();

	// The files of a project would replace those of another one.
	const std::filesystem::path occupied = CreateCleanDirectory("Editor-Layer-New-Occupied");
	const std::filesystem::path scene = occupied / "Assets" / "Scenes" / "Main.stscene";
	REQUIRE(FileSystem::WriteFileText(scene, "The scene of another game"));
	fixture.ExpectErrors(1);
	CHECK_FALSE(editor.NewProject(occupied, "Space Game"));
	CHECK_FALSE(editor.GetProject());
	CHECK(FileSystem::ReadFileText(scene).value() == "The scene of another game");
	CHECK_FALSE(FileSystem::Exists(occupied / "Space Game.stproj"));

	CHECK_FALSE(EditorLayer::CanHoldNewProject(occupied));
	CHECK_FALSE(EditorLayer::CanHoldNewProject(scene));
	CHECK(EditorLayer::CanHoldNewProject(occupied / "Missing" / "Space Game"));
	const std::filesystem::path empty = CreateCleanDirectory("Editor-Layer-New-Empty");
	CHECK(EditorLayer::CanHoldNewProject(empty));
	REQUIRE(editor.NewProject(empty, "Space Game"));
	CHECK(editor.GetProject()->GetProjectFile() == empty / "Space Game.stproj");
}

TEST_CASE("The editor opens projects with the scene that their game starts with", "[editor][editorlayer]")
{
	SECTION("a scene that it can open")
	{
		const Ref<Project> project = CreateProjectWithLevel("Editor-Layer-Open");
		EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
		EditorLayer& editor = fixture.GetEditor();

		REQUIRE(editor.GetProject());
		CHECK(editor.GetProject()->GetProjectFile() == project->GetProjectFile());
		CHECK(Project::GetActive() == editor.GetProject());
		CHECK(fixture.GetScene().GetPath() == "Scenes/Level.stscene");
		CHECK(GetSceneNames(fixture) == Names{ "Ship", "Rock" });
		CHECK_FALSE(editor.HasUnsavedChanges());
		CHECK(editor.GetWindowTitle() == "Level - Space Game - Strata Editor");
	}

	SECTION("no scene")
	{
		const Ref<Project> project = CreateTestProject("Editor-Layer-Open-None", "Space Game");
		EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });

		CHECK(fixture.GetScene().GetPath().empty());
		CHECK(GetSceneNames(fixture) == Names{ "Main Camera" });
		CHECK(fixture.GetEditor().GetWindowTitle() == "Untitled - Space Game - Strata Editor");
	}

	SECTION("a scene that it cannot open")
	{
		const Ref<Project> project = CreateProjectWithLevel("Editor-Layer-Open-Missing");
		REQUIRE(FileSystem::Remove(project->GetAssetDirectory() / "Scenes" / "Level.stscene"));

		// The log says why the scene cannot be opened; the project opens.
		EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
		fixture.ExpectErrors(1);
		REQUIRE(fixture.GetEditor().GetProject());
		CHECK(fixture.GetScene().GetPath().empty());
		CHECK(GetSceneNames(fixture) == Names{ "Main Camera" });
	}
}

TEST_CASE("The editor keeps what is open when a project cannot be opened", "[editor][editorlayer]")
{
	const Ref<Project> project = CreateProjectWithLevel("Editor-Layer-Keep");
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorLayer& editor = fixture.GetEditor();
	const Ref<Project> open = editor.GetProject();
	REQUIRE(open);

	fixture.ExpectErrors(1);
	CHECK_FALSE(editor.OpenProject(project->GetProjectDirectory() / "Missing.stproj"));
	CHECK(editor.GetProject() == open);
	CHECK(Project::GetActive() == open);
	CHECK(fixture.GetScene().GetPath() == "Scenes/Level.stscene");
}

TEST_CASE("The editor opens and saves the scenes of the project", "[editor][editorlayer]")
{
	EditorFixture fixture;
	EditorLayer& editor = fixture.GetEditor();
	REQUIRE(editor.NewProject(CreateCleanDirectory("Editor-Layer-Scenes"), "Space Game"));
	const std::filesystem::path assets = editor.GetProject()->GetAssetDirectory();

	editor.GetScene()->CreateEntity("Ship");
	CHECK(editor.HasUnsavedChanges());
	REQUIRE(editor.SaveScene());
	CHECK_FALSE(editor.HasUnsavedChanges());

	// A new scene is saved under a name of its own.
	editor.NewScene();
	CHECK(fixture.GetScene().GetPath().empty());
	editor.GetScene()->CreateEntity("Rock");
	fixture.ExpectErrors(1);
	CHECK_FALSE(editor.SaveScene());
	REQUIRE(editor.SaveSceneAs("Scenes/Level.stscene"));
	CHECK(fixture.GetScene().GetPath() == "Scenes/Level.stscene");
	CHECK(FileSystem::Exists(assets / "Scenes" / "Level.stscene"));

	REQUIRE(editor.OpenScene("Scenes/Main.stscene"));
	CHECK(GetSceneNames(fixture) == Names{ "Main Camera", "Ship" });
	REQUIRE(editor.OpenScene("scenes/level.STSCENE"));
	CHECK(GetSceneNames(fixture) == Names{ "Main Camera", "Rock" });
	CHECK(fixture.GetScene().GetPath() == "Scenes/Level.stscene");

	// What cannot be opened or saved leaves the scene as it is.
	fixture.ExpectErrors(2);
	CHECK_FALSE(editor.OpenScene("Scenes/Missing.stscene"));
	CHECK_FALSE(editor.SaveSceneAs("Scenes/Level.txt"));
	CHECK(fixture.GetScene().GetPath() == "Scenes/Level.stscene");
	CHECK(GetSceneNames(fixture) == Names{ "Main Camera", "Rock" });
}

TEST_CASE("The editor makes the scene it edits the one that the game starts with", "[editor][editorlayer]")
{
	EditorFixture fixture;
	EditorLayer& editor = fixture.GetEditor();
	REQUIRE(editor.NewProject(CreateCleanDirectory("Editor-Layer-Start"), "Space Game"));
	const std::filesystem::path projectFile = editor.GetProject()->GetProjectFile();

	// A scene that is in no file cannot start the game.
	editor.NewScene();
	fixture.ExpectErrors(1);
	CHECK_FALSE(editor.SetStartScene());
	CHECK(editor.GetProject()->GetSpecification().StartScene == "Scenes/Main.stscene");

	REQUIRE(editor.SaveSceneAs("Scenes/Level.stscene"));
	REQUIRE(editor.SetStartScene());
	CHECK(editor.GetProject()->GetSpecification().StartScene == "Scenes/Level.stscene");
	const Ref<Project> saved = Project::Load(projectFile);
	REQUIRE(saved);
	CHECK(saved->GetSpecification().StartScene == "Scenes/Level.stscene");
}

TEST_CASE("The editor changes the settings of the project, unless the project cannot take them", "[editor][editorlayer]")
{
	const Ref<Project> project = CreateProjectWithLevel("Editor-Layer-Settings");
	REQUIRE(FileSystem::CreateDirectories(project->GetAssetDirectory() / "Textures"));
	REQUIRE(Image(2, 2).SavePNG(project->GetAssetDirectory() / "Textures" / "Ship.png"));
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorLayer& editor = fixture.GetEditor();
	const Ref<Texture2D> linear = AssetManager::Get<Texture2D>("Textures/Ship.png");
	REQUIRE(linear);
	CHECK(linear->GetSpecification().Filter == TextureFilter::Linear);

	ProjectSpecification settings = editor.GetProject()->GetSpecification();
	settings.Name = "Moon Game";
	settings.AssetDirectory = "Elsewhere";
	settings.StartScene = "Scenes\\Level.stscene";
	settings.WindowWidth = 640;
	settings.Fullscreen = true;
	settings.DefaultTextureFilter = TextureFilter::Nearest;
	settings.Physics.Gravity = { 1.0f, -20.0f };
	settings.Physics.SubSteps = 8;
	REQUIRE(editor.SetProjectSettings(settings));

	// The assets stay where the project was opened with them, and the start scene is an
	// asset path.
	const ProjectSpecification& current = editor.GetProject()->GetSpecification();
	CHECK(current.Name == "Moon Game");
	CHECK(current.AssetDirectory == "Assets");
	CHECK(current.StartScene == "Scenes/Level.stscene");
	CHECK(current.WindowWidth == 640);
	CHECK(current.Fullscreen);
	CHECK(current.DefaultTextureFilter == TextureFilter::Nearest);
	CHECK(current.Physics.Gravity == glm::vec2(1.0f, -20.0f));
	CHECK(current.Physics.SubSteps == 8);
	CHECK_THAT(editor.GetWindowTitle(), ContainsSubstring(" - Moon Game - "));
	const Ref<Project> saved = Project::Load(project->GetProjectFile());
	REQUIRE(saved);
	CHECK(saved->Serialize() == editor.GetProject()->Serialize());

	// Textures that are loaded again take on the filter.
	const Ref<Texture2D> nearest = AssetManager::Get<Texture2D>("Textures/Ship.png");
	REQUIRE(nearest);
	CHECK(nearest->GetSpecification().Filter == TextureFilter::Nearest);

	// A game may start with no scene until one is chosen.
	settings = current;
	settings.StartScene.clear();
	REQUIRE(editor.SetProjectSettings(settings));
	CHECK(current.StartScene.empty());
	settings.StartScene = "Scenes/Level.stscene";
	REQUIRE(editor.SetProjectSettings(settings));

	// New names that cannot be those of files are refused, and so is what reading a project
	// file does not take.
	const std::string before = editor.GetProject()->Serialize();
	const std::vector<std::function<void(ProjectSpecification&)>> unusable = {
		[](ProjectSpecification& specification) { specification.Name = "Moon: Game"; },
		[](ProjectSpecification& specification) { specification.Name.clear(); },
		[](ProjectSpecification& specification) { specification.StartScene = "../Level.stscene"; },
		[](ProjectSpecification& specification) { specification.WindowWidth = Project::MinWindowSize - 1; },
		[](ProjectSpecification& specification) { specification.WindowHeight = Project::MaxWindowSize + 1; },
		[](ProjectSpecification& specification) { specification.Physics.Gravity.y = std::numeric_limits<float>::infinity(); },
		[](ProjectSpecification& specification) { specification.Physics.Gravity.x = std::numeric_limits<float>::quiet_NaN(); },
		[](ProjectSpecification& specification) { specification.Physics.StepsPerSecond = 0; },
		[](ProjectSpecification& specification) { specification.Physics.SubSteps = PhysicsSettings::SubStepsLimit + 1; },
		[](ProjectSpecification& specification) { specification.Physics.MaxStepsPerFrame = PhysicsSettings::StepsPerFrameLimit + 1; }
	};
	fixture.ExpectErrors(unusable.size());
	for (const std::function<void(ProjectSpecification&)>& change : unusable)
	{
		ProjectSpecification refused = current;
		change(refused);
		CHECK_FALSE(editor.SetProjectSettings(refused));
	}
	CHECK(editor.GetProject()->Serialize() == before);

	// A name that the project file holds already is no new one: the game keeps it, and its
	// other settings change, although the export would refuse the name.
	{
		const Ref<Project> onDisk = Project::Load(project->GetProjectFile());
		REQUIRE(onDisk);
		onDisk->GetSpecification().Name = "Moon: Game";
		REQUIRE(onDisk->Save());
	}
	REQUIRE(editor.OpenProject(project->GetProjectFile()));
	settings = editor.GetProject()->GetSpecification();
	CHECK(settings.Name == "Moon: Game");
	settings.WindowHeight = 480;
	REQUIRE(editor.SetProjectSettings(settings));
	CHECK(editor.GetProject()->GetSpecification().WindowHeight == 480);
	const std::string named = editor.GetProject()->Serialize();

	// Everything is refused when the project cannot be saved.
	std::error_code error;
	REQUIRE(std::filesystem::remove(project->GetProjectFile(), error));
	REQUIRE(FileSystem::CreateDirectories(project->GetProjectFile()));
	fixture.ExpectErrors(1);
	settings.Name = "Sun Game";
	CHECK_FALSE(editor.SetProjectSettings(settings));
	CHECK(editor.GetProject()->Serialize() == named);
}

TEST_CASE("The editor exports the game of the project as it is saved", "[editor][editorlayer]")
{
	const Ref<Project> project = CreateTestProject("Editor-Layer-Export", "Quitting Game");
	WriteProjectFile(*project, "Scripts/Game.py", Dedent(R"py(
		import strata
		from strata import Script

		class Quitter(Script):
			def on_create(self):
				strata.quit(5)
	)py"));
	WriteProjectFile(*project, "Scenes/Main.stscene", SerializeScriptedScene("Quitter", "Scripts/Game.py", "Quitter"));
	project->GetSpecification().StartScene = "Scenes/Main.stscene";
	REQUIRE(project->Save());
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	fixture.RunFrames(2);
	EditorLayer& editor = fixture.GetEditor();

	// Without the quitter, which the scene loses without being saved, the game would play on.
	fixture.GetScene().DestroyEntity(fixture.FindEntity("Quitter"));
	REQUIRE(editor.HasUnsavedChanges());

	const std::filesystem::path games = CreateCleanDirectory("Editor-Layer-Export-Games");
	const std::filesystem::path game = games / "Quitting Game";
	REQUIRE(editor.ExportGame(game));
	const std::filesystem::path executable = game / FileSystem::ToPath(GameExporter::GetExecutableName("Quitting Game"));
	const ProcessResult result = RunProcess(executable, { "--headless", "--frames", "100", "--log", FileSystem::ToString(games / "Game.log") });
	REQUIRE(result.Started);
	INFO("The game wrote:\n" << result.Output);
	CHECK(result.ExitCode == 5);

	// A game cannot go among the assets it is made of.
	fixture.ExpectErrors(1);
	CHECK_FALSE(editor.ExportGame(project->GetAssetDirectory() / "Game"));

	// Exports and settings need a project.
	editor.CloseProject();
	fixture.ExpectErrors(2);
	CHECK_THROWS_AS(editor.ExportGame(game), AssertionException);
	CHECK_THROWS_AS(editor.SetProjectSettings(ProjectSpecification()), AssertionException);
}

TEST_CASE("Games are exported through the dialog of the editor", "[editor][editorlayer]")
{
	const Ref<Project> project = CreateProjectWithLevel("Editor-Layer-ExportDialog");
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	fixture.RunFrames(2);
	const std::filesystem::path executable = FileSystem::ToPath(GameExporter::GetExecutableName("Space Game"));

	// The game goes into the directory of the project, unless the user goes elsewhere.
	ChooseMenuItem(fixture, "Project", "Export Game...");
	fixture.ClickItem("Export", "Export Game");
	fixture.RunFrames();
	CHECK(FileSystem::IsFile(project->GetProjectDirectory() / "Space Game" / executable));
	CHECK(fixture.FindItem("Export", "Export Game") == nullptr);

	const std::filesystem::path games = CreateCleanDirectory("Editor-Layer-ExportDialog-Games");
	ChooseMenuItem(fixture, "Project", "Export Game...");
	ReplaceText(fixture, "##Path", "Export Game", FileSystem::ToString(games));
	fixture.ClickItem("Export", "Export Game");
	fixture.RunFrames();
	CHECK(FileSystem::IsFile(games / "Space Game" / executable));
	CHECK(FileSystem::IsFile(games / "Space Game" / FileSystem::ToPath(std::string(Project::PackFileName))));
}

TEST_CASE("The editor offers to open the projects it opened last", "[editor][editorlayer]")
{
	using Paths = std::vector<std::filesystem::path>;
	const std::filesystem::path moon = CreateTestProject("Editor-Layer-Recent-Moon", "Moon Game")->GetProjectFile();
	const std::filesystem::path sun = CreateTestProject("Editor-Layer-Recent-Sun", "Sun Game")->GetProjectFile();
	const std::filesystem::path file = CreateCleanDirectory("Editor-Layer-Recent") / "RecentProjects.json";
	EditorSpecification specification;
	specification.RecentProjectsFile = file;
	EditorFixture fixture(specification);
	EditorLayer& editor = fixture.GetEditor();
	const RecentProjects& recent = editor.GetRecentProjects();
	CHECK(recent.GetFile() == file);

	REQUIRE(editor.OpenProject(moon));
	REQUIRE(editor.OpenProject(sun));
	CHECK(recent.GetProjectFiles() == Paths{ sun, moon });
	CHECK(RecentProjects(file).GetProjectFiles() == Paths{ sun, moon });

	// Projects that the editor makes go on the list too.
	const std::filesystem::path stars = CreateCleanDirectory("Editor-Layer-Recent-Stars");
	REQUIRE(editor.NewProject(stars, "Star Game"));
	CHECK(recent.GetProjectFiles() == Paths{ stars / "Star Game.stproj", sun, moon });
	CHECK(RecentProjects(file).GetProjectFiles() == recent.GetProjectFiles());

	// The welcome window offers them by the names of their project files, which stay when
	// their games are named anew.
	REQUIRE(editor.OpenProject(moon));
	ProjectSpecification settings = editor.GetProject()->GetSpecification();
	settings.Name = "Planet Game";
	REQUIRE(editor.SetProjectSettings(settings));
	editor.CloseProject();
	fixture.RunFrames(2);
	CHECK(fixture.FindItem("Planet Game", "Welcome") == nullptr);
	fixture.ClickItem("Sun Game", "Welcome");
	fixture.RunFrames();
	REQUIRE(editor.GetProject());
	CHECK(editor.GetProject()->GetProjectFile() == sun);
	editor.CloseProject();
	fixture.RunFrames(2);
	fixture.ClickItem("Moon Game", "Welcome");
	fixture.RunFrames();
	REQUIRE(editor.GetProject());
	CHECK(editor.GetProject()->GetProjectFile() == moon);
	CHECK(recent.GetProjectFiles() == Paths{ moon, sun, stars / "Star Game.stproj" });

	// The menu File offers them by their paths.
	ChooseRecentItem(fixture, FileSystem::ToString(recent.GetProjectFiles()[1]));
	CHECK(editor.GetProject()->GetProjectFile() == sun);
	CHECK(recent.GetProjectFiles() == Paths{ sun, moon, stars / "Star Game.stproj" });

	// A project that cannot be opened goes off the list.
	std::error_code error;
	REQUIRE(std::filesystem::remove(moon, error));
	fixture.ExpectErrors(1);
	ChooseRecentItem(fixture, FileSystem::ToString(recent.GetProjectFiles()[1]));
	CHECK(editor.GetProject()->GetProjectFile() == sun);
	CHECK(recent.GetProjectFiles() == Paths{ sun, stars / "Star Game.stproj" });

	ChooseRecentItem(fixture, "Clear Recent Projects");
	CHECK(recent.GetProjectFiles().empty());
	CHECK(RecentProjects(file).GetProjectFiles().empty());
}

TEST_CASE("Closing a project in the editor closes its scene", "[editor][editorlayer]")
{
	const Ref<Project> project = CreateProjectWithLevel("Editor-Layer-Close");
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorLayer& editor = fixture.GetEditor();

	editor.CloseProject();
	CHECK_FALSE(editor.GetProject());
	CHECK_FALSE(editor.GetScene());
	CHECK_FALSE(Project::GetActive());
	CHECK_FALSE(editor.HasUnsavedChanges());

	fixture.RunFrames(2);
	CHECK(editor.GetWindowTitle() == "Strata Editor");
	CHECK(fixture.FindItem("New Project...", "Welcome"));
}

TEST_CASE("The editor reads the scripts of a project again when asked to", "[editor][editorlayer]")
{
	EditorFixture fixture;
	REQUIRE(fixture.GetEditor().NewProject(CreateCleanDirectory("Editor-Layer-Scripts"), "Space Game"));
	CHECK(fixture.GetEditor().ReloadScripts());
}

TEST_CASE("The editor writes files of the assets, and takes on what it uses of them", "[editor][editorlayer]")
{
	const Ref<Project> project = CreateTestProject("Editor-Layer-Write", "Space Game");
	WriteProjectFile(*project, "Scenes/Main.stscene", SerializeScriptedScene("Ship", "Scripts/Mover.py", "Mover"));
	project->GetSpecification().StartScene = "Scenes/Main.stscene";
	REQUIRE(project->Save());

	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorLayer& editor = fixture.GetEditor();
	const auto write = [&editor](std::string_view path, std::string_view text)
	{
		return editor.WriteAssetFile(path, std::span<const uint8_t>((const uint8_t*)text.data(), text.size()));
	};

	// The script of the scene: the editor reads its fields again.
	CHECK(write("Scripts/Mover.py", Dedent(R"py(
		from strata import Script

		class Mover(Script):
			speed: float = 1.0
	)py")) == "Scripts/Mover.py");
	fixture.ClickItem("Ship", SceneHierarchyPanel::Title);
	fixture.RunFrames(2);
	CHECK(fixture.FindItem("##speed", PropertiesPanel::Title));

	CHECK(write("scripts/mover.PY", Dedent(R"py(
		from strata import Script

		class Mover(Script):
			pace: float = 1.0
	)py")) == "Scripts/Mover.py");
	fixture.RunFrames(2);
	CHECK(fixture.FindItem("##speed", PropertiesPanel::Title) == nullptr);
	CHECK(fixture.FindItem("##pace", PropertiesPanel::Title));

	// The file of the scene that is open, which opens again from what was written.
	Scene moon;
	moon.CreateEntity("Moon");
	CHECK(write("Scenes/main.stscene", SceneSerializer::Serialize(moon)) == "Scenes/Main.stscene");
	CHECK(GetSceneNames(fixture) == Names{ "Moon" });
	CHECK(fixture.GetScene().GetPath() == "Scenes/Main.stscene");
	CHECK_FALSE(editor.HasUnsavedChanges());

	// The files of other scenes are files like any other.
	Scene sun;
	sun.CreateEntity("Sun");
	CHECK(write("Scenes/Sun.stscene", SceneSerializer::Serialize(sun)) == "Scenes/Sun.stscene");
	CHECK(GetSceneNames(fixture) == Names{ "Moon" });

	// A file that holds no scene leaves the scene as it was, without a file.
	fixture.ExpectErrors(1);
	CHECK(write("Scenes/Main.stscene", "no scene") == "Scenes/Main.stscene");
	CHECK(GetSceneNames(fixture) == Names{ "Moon" });
	CHECK(fixture.GetScene().GetPath().empty());
	CHECK(editor.HasUnsavedChanges());

	fixture.ExpectErrors(1);
	CHECK(write("../Outside.txt", "x").empty());
	CHECK_FALSE(FileSystem::Exists(project->GetProjectDirectory() / "Outside.txt"));

	editor.CloseProject();
	fixture.ExpectErrors(1);
	CHECK_THROWS_AS(write("Scripts/Mover.py", "x"), AssertionException);
}

TEST_CASE("The editor offers to make or open a project while none is open", "[editor][editorlayer]")
{
	EditorFixture fixture;
	CHECK(fixture.FindItem("New Project...", "Welcome"));
	CHECK(fixture.FindItem("Open Project...", "Welcome"));
	CHECK(fixture.FindItem(SceneHierarchyPanel::Title) == nullptr);
	CHECK(fixture.FindItem(PropertiesPanel::Title) == nullptr);
	CHECK(fixture.FindItem(ViewportPanel::Title) == nullptr);
	fixture.Capture("Editor-Layer-Welcome");

	// What needs a scene does nothing.
	ChooseMenuItem(fixture, "File", "New Scene");
	CHECK_FALSE(fixture.GetEditor().GetScene());
	ChooseMenuItem(fixture, "Edit", "Create Entity");
	CHECK_FALSE(fixture.GetEditor().GetScene());
}

TEST_CASE("The editor shows the hierarchy, the properties and the view of the scene side by side", "[editor][editorlayer]")
{
	const Ref<Project> project = CreateProjectWithLevel("Editor-Layer-Panels");
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	fixture.RunFrames(2);

	const ImGuiItem& hierarchy = fixture.GetItem(SceneHierarchyPanel::Title);
	const ImGuiItem& viewport = fixture.GetItem(ViewportPanel::Title);
	const ImGuiItem& properties = fixture.GetItem(PropertiesPanel::Title);
	CHECK(hierarchy.Min.x < viewport.Min.x);
	CHECK(viewport.Min.x < properties.Min.x);
	CHECK(fixture.FindItem("New Project...", "Welcome") == nullptr);

	CHECK(fixture.FindItem("Ship", SceneHierarchyPanel::Title));
	CHECK(fixture.FindItem("Rock", SceneHierarchyPanel::Title));
	fixture.Capture("Editor-Layer-Panels");

	// Panels that are closed come back with the layout.
	ChooseMenuItem(fixture, "View", PropertiesPanel::Title);
	fixture.RunFrames();
	CHECK(fixture.FindItem(PropertiesPanel::Title) == nullptr);
	ChooseMenuItem(fixture, "View", "Reset Layout");
	fixture.RunFrames(2);
	CHECK(fixture.FindItem(PropertiesPanel::Title));
}

TEST_CASE("The menus of the editor change the scene and undo the changes", "[editor][editorlayer]")
{
	const Ref<Project> project = CreateProjectWithLevel("Editor-Layer-Menus");
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorScene& scene = fixture.GetScene();

	ChooseMenuItem(fixture, "Edit", "Create Entity");
	CHECK(GetSceneNames(fixture) == Names{ "Ship", "Rock", "Entity" });
	CHECK(scene.GetSelectedEntity().GetName() == "Entity");

	ChooseMenuItem(fixture, "Edit", "Duplicate");
	CHECK(GetSceneNames(fixture) == Names{ "Ship", "Rock", "Entity", "Entity" });
	ChooseMenuItem(fixture, "Edit", "Delete");
	CHECK(GetSceneNames(fixture) == Names{ "Ship", "Rock", "Entity" });

	// Undo and Redo name what they undo and redo.
	ChooseMenuItem(fixture, "Edit", "Undo Delete Entity");
	CHECK(GetSceneNames(fixture) == Names{ "Ship", "Rock", "Entity", "Entity" });
	ChooseMenuItem(fixture, "Edit", "Redo Delete Entity");
	CHECK(GetSceneNames(fixture) == Names{ "Ship", "Rock", "Entity" });

	// The window says that the scene has changes that are not saved, until it is saved.
	fixture.RunFrames();
	CHECK(fixture.GetEditor().GetWindowTitle() == "Level* - Space Game - Strata Editor");
	ChooseMenuItem(fixture, "File", "Save Scene");
	CHECK_FALSE(scene.HasUnsavedChanges());
	fixture.RunFrames();
	CHECK(fixture.GetEditor().GetWindowTitle() == "Level - Space Game - Strata Editor");
}

TEST_CASE("The shortcuts of the editor act on the selected entity unless a field has the keyboard", "[editor][editorlayer]")
{
	const Ref<Project> project = CreateProjectWithLevel("Editor-Layer-Shortcuts");
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorScene& scene = fixture.GetScene();
	scene.SelectEntity(scene.GetScene()->GetRootEntities()[0]);
	fixture.RunFrames();

	fixture.PressKey(Key::D, KeyModifiers::Command);
	CHECK(GetSceneNames(fixture) == Names{ "Ship", "Ship", "Rock" });
	fixture.PressKey(Key::Delete);
	CHECK(GetSceneNames(fixture) == Names{ "Ship", "Rock" });
	CHECK_FALSE(scene.GetSelectedEntity());

	fixture.PressKey(Key::Z, KeyModifiers::Command);
	CHECK(GetSceneNames(fixture) == Names{ "Ship", "Ship", "Rock" });
	fixture.PressKey(Key::Y, KeyModifiers::Command);
	CHECK(GetSceneNames(fixture) == Names{ "Ship", "Rock" });
	fixture.PressKey(Key::Z, KeyModifiers::Command);
	fixture.PressKey(Key::Z, KeyModifiers::Command | KeyModifiers::Shift);
	CHECK(GetSceneNames(fixture) == Names{ "Ship", "Rock" });

	// Keys that go into a field of text change the text.
	scene.SelectEntity(scene.GetScene()->GetRootEntities()[1]);
	fixture.RunFrames();
	fixture.ClickItem("##Name", PropertiesPanel::Title);
	fixture.PressKey(Key::Delete);
	fixture.PressKey(Key::D, KeyModifiers::Command);
	fixture.PressKey(Key::Z, KeyModifiers::Command);
	CHECK(GetSceneNames(fixture) == Names{ "Ship", "Rock" });
	CHECK(scene.GetSelectedEntity().GetName() == "Rock");
}

TEST_CASE("The editor asks before it drops changes that are not saved", "[editor][editorlayer]")
{
	const Ref<Project> project = CreateProjectWithLevel("Editor-Layer-Unsaved");
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorLayer& editor = fixture.GetEditor();
	fixture.GetScene().CreateEntity("Planet");

	SECTION("and keeps them when the user cancels")
	{
		ChooseMenuItem(fixture, "File", "New Scene");
		fixture.ClickItem("Cancel", "Unsaved Changes");
		fixture.RunFrames();
		CHECK(fixture.FindItem("Cancel", "Unsaved Changes") == nullptr);
		CHECK(fixture.GetScene().GetPath() == "Scenes/Level.stscene");
		CHECK(GetSceneNames(fixture) == Names{ "Ship", "Rock", "Planet" });
	}

	SECTION("and drops them when the user says so")
	{
		ChooseMenuItem(fixture, "File", "New Scene");
		fixture.ClickItem("Don't Save", "Unsaved Changes");
		CHECK(fixture.GetScene().GetPath().empty());

		// The file is as it was.
		REQUIRE(editor.OpenScene("Scenes/Level.stscene"));
		CHECK(GetSceneNames(fixture) == Names{ "Ship", "Rock" });
	}

	SECTION("and saves them first when the user says so")
	{
		fixture.PressKey(Key::N, KeyModifiers::Command);
		fixture.ClickItem("Save", "Unsaved Changes");
		CHECK(fixture.GetScene().GetPath().empty());

		REQUIRE(editor.OpenScene("Scenes/Level.stscene"));
		CHECK(GetSceneNames(fixture) == Names{ "Ship", "Rock", "Planet" });
	}

	SECTION("before the window closes")
	{
		RequestWindowClose(fixture);
		CHECK(fixture.GetApplication().IsRunning());
		fixture.ClickItem("Cancel", "Unsaved Changes");
		CHECK(fixture.GetApplication().IsRunning());

		RequestWindowClose(fixture);
		fixture.ClickItem("Don't Save", "Unsaved Changes");
		CHECK_FALSE(fixture.GetApplication().IsRunning());
	}

	SECTION("and closes the window right away without them")
	{
		REQUIRE(editor.SaveScene());
		RequestWindowClose(fixture);
		CHECK_FALSE(fixture.GetApplication().IsRunning());
	}

	SECTION("before it closes with an exit code")
	{
		editor.RequestClose(3);
		fixture.RunFrames(2);
		fixture.ClickItem("Cancel", "Unsaved Changes");
		CHECK(fixture.GetApplication().IsRunning());

		editor.RequestClose(4);
		fixture.RunFrames(2);
		fixture.ClickItem("Don't Save", "Unsaved Changes");
		CHECK_FALSE(fixture.GetApplication().IsRunning());
		CHECK(fixture.GetApplication().GetExitCode() == 4);
	}

	SECTION("and closes with an exit code right away without them")
	{
		REQUIRE(editor.SaveScene());
		editor.RequestClose(3);
		fixture.RunFrames();
		CHECK_FALSE(fixture.GetApplication().IsRunning());
		CHECK(fixture.GetApplication().GetExitCode() == 3);
	}
}

TEST_CASE("The dialogs of the editor close when tools replace what they ask about", "[editor][editorlayer]")
{
	const Ref<Project> project = CreateProjectWithLevel("Editor-Layer-Outdated");
	const Ref<Project> other = CreateTestProject("Editor-Layer-Outdated-Other", "Other Game");
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorLayer& editor = fixture.GetEditor();
	fixture.GetScene().CreateEntity("Planet");

	SECTION("What waits for the user to let changes go is dropped with them")
	{
		ChooseMenuItem(fixture, "File", "New Scene");
		REQUIRE(fixture.FindItem("Don't Save", "Unsaved Changes"));
		editor.CloseProject();
		fixture.RunFrames(2);
		CHECK(fixture.FindItem("Don't Save", "Unsaved Changes") == nullptr);
		CHECK_FALSE(editor.GetProject());

		// Neither does the window close that waited for another project.
		REQUIRE(editor.OpenProject(project->GetProjectFile()));
		fixture.GetScene().CreateEntity("Planet");
		RequestWindowClose(fixture);
		REQUIRE(fixture.FindItem("Don't Save", "Unsaved Changes"));
		REQUIRE(editor.OpenProject(other->GetProjectFile()));
		fixture.RunFrames(2);
		CHECK(fixture.FindItem("Don't Save", "Unsaved Changes") == nullptr);
		CHECK(fixture.GetApplication().IsRunning());
	}

	SECTION("What waits for the scene to be saved is dropped with it")
	{
		editor.NewScene();
		fixture.GetScene().CreateEntity("Moon");
		ChooseMenuItem(fixture, "File", "Close Project");
		fixture.ClickItem("Save", "Unsaved Changes");
		fixture.RunFrames(2);
		REQUIRE(fixture.FindItem("Save", "Save Scene As"));
		REQUIRE(editor.OpenScene("Scenes/Level.stscene"));
		fixture.RunFrames(2);
		CHECK(fixture.FindItem("Save", "Save Scene As") == nullptr);
		REQUIRE(editor.GetProject());
		CHECK(editor.GetProject()->GetProjectFile() == project->GetProjectFile());
		CHECK(GetSceneNames(fixture) == Names{ "Ship", "Rock" });
	}

	SECTION("Scenes are not opened from a project that closed")
	{
		ChooseMenuItem(fixture, "File", "Open Scene...");
		fixture.RunFrames();
		REQUIRE(fixture.FindItem("Scenes/Level.stscene", "Open Scene"));
		editor.CloseProject();
		fixture.RunFrames(2);
		CHECK(fixture.FindItem("Scenes/Level.stscene", "Open Scene") == nullptr);
	}

	SECTION("A game is not exported from another project than the one it was asked for")
	{
		ChooseMenuItem(fixture, "Project", "Export Game...");
		REQUIRE(fixture.FindItem("Export", "Export Game"));
		REQUIRE(editor.OpenProject(other->GetProjectFile()));
		fixture.RunFrames(2);
		CHECK(fixture.FindItem("Export", "Export Game") == nullptr);
	}
}

TEST_CASE("The editor asks where a scene goes that is in no file yet", "[editor][editorlayer]")
{
	EditorFixture fixture;
	EditorLayer& editor = fixture.GetEditor();
	REQUIRE(editor.NewProject(CreateCleanDirectory("Editor-Layer-SaveAs"), "Space Game"));
	const std::filesystem::path assets = editor.GetProject()->GetAssetDirectory();
	editor.NewScene();
	fixture.GetScene().CreateEntity("Planet");
	fixture.RunFrames();

	// It offers a name, and refuses what cannot be a scene file.
	fixture.PressKey(Key::S, KeyModifiers::Command);
	fixture.RunFrames();
	ReplaceText(fixture, "##Path", "Save Scene As", "Scenes/Planet.txt");
	fixture.ClickItem("Save", "Save Scene As");
	CHECK(fixture.GetScene().GetPath().empty());

	ReplaceText(fixture, "##Path", "Save Scene As", "Scenes/Main.stscene");
	CHECK(fixture.FindItem("Replace", "Save Scene As"));
	ReplaceText(fixture, "##Path", "Save Scene As", "Scenes/Planet.stscene");
	fixture.ClickItem("Save", "Save Scene As");
	CHECK(fixture.GetScene().GetPath() == "Scenes/Planet.stscene");
	CHECK_FALSE(editor.HasUnsavedChanges());
	CHECK(FileSystem::Exists(assets / "Scenes" / "Planet.stscene"));
	fixture.RunFrames();
	CHECK(fixture.FindItem("Save", "Save Scene As") == nullptr);

	// The scene it saves next starts the game.
	ChooseMenuItem(fixture, "Project", "Start the Game with This Scene");
	CHECK(editor.GetProject()->GetSpecification().StartScene == "Scenes/Planet.stscene");
}

TEST_CASE("The editor opens the scenes that the project lists", "[editor][editorlayer]")
{
	const Ref<Project> project = CreateProjectWithLevel("Editor-Layer-OpenScene");
	Scene other;
	other.CreateEntity("Moon");
	REQUIRE(SceneSerializer::Save(other, project->GetAssetDirectory() / "Scenes" / "Moon.stscene"));
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });

	ChooseMenuItem(fixture, "File", "Open Scene...");
	fixture.RunFrames();
	CHECK(fixture.FindItem("Scenes/Level.stscene", "Open Scene"));
	fixture.Type("moo");
	CHECK(fixture.FindItem("Scenes/Level.stscene", "Open Scene") == nullptr);
	fixture.DoubleClickItem("Scenes/Moon.stscene", "Open Scene");
	fixture.RunFrames();
	CHECK(fixture.GetScene().GetPath() == "Scenes/Moon.stscene");
	CHECK(GetSceneNames(fixture) == Names{ "Moon" });
}

TEST_CASE("Projects are made and opened through the dialogs of the editor", "[editor][editorlayer]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Editor-Layer-Dialogs");
	EditorFixture fixture;
	EditorLayer& editor = fixture.GetEditor();

	// A new project goes into a directory of its own, named after it.
	fixture.ClickItem("New Project...", "Welcome");
	fixture.RunFrames();
	ReplaceText(fixture, "##Name", "New Project", "Moon Base");
	ReplaceText(fixture, "##Path", "New Project", FileSystem::ToString(directory));
	fixture.ClickItem("Create", "New Project");
	REQUIRE(editor.GetProject());
	CHECK(editor.GetProject()->GetProjectFile() == directory / "Moon Base" / "Moon Base.stproj");
	CHECK(fixture.GetScene().GetPath() == "Scenes/Main.stscene");

	// A name that cannot be that of a file is refused.
	ChooseMenuItem(fixture, "File", "New Project...");
	ReplaceText(fixture, "##Name", "New Project", "Moon: Base");
	fixture.ClickItem("Create", "New Project");
	fixture.ClickItem("Cancel", "New Project");
	CHECK(editor.GetProject()->GetProjectFile() == directory / "Moon Base" / "Moon Base.stproj");

	// Projects are opened from their project files.
	editor.CloseProject();
	fixture.RunFrames(2);
	fixture.ClickItem("Open Project...", "Welcome");
	fixture.RunFrames();
	ReplaceText(fixture, "##Path", "Open Project", FileSystem::ToString(directory / "Moon Base"));
	fixture.DoubleClickItem("Moon Base.stproj", "Open Project");
	fixture.RunFrames();
	REQUIRE(editor.GetProject());
	CHECK(editor.GetProject()->GetProjectFile() == directory / "Moon Base" / "Moon Base.stproj");
}
