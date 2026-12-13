#include "Editor/EditorTestUtils.h"
#include "Scene/SceneTestUtils.h"
#include "TestUtils.h"

#include <Editor/ContentBrowserPanel.h>
#include <Editor/EditorLayer.h>
#include <Editor/EditorScene.h>
#include <Editor/ProjectFiles.h>
#include <Editor/SceneHierarchyPanel.h>

#include <Strata/Asset/AssetManager.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/KeyCodes.h>
#include <Strata/Core/MouseCodes.h>
#include <Strata/Events/ApplicationEvent.h>
#include <Strata/Game/Game.h>
#include <Strata/ImGui/ImGuiItemRecorder.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Scene/Prefab.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	constexpr std::string_view c_Content = ContentBrowserPanel::Title;

	// A project whose game starts with "Scenes/Level.stscene", of a ship, with the files
	// @p files besides: empty scenes for scene files, images of 2 by 2 pixels for PNG files,
	// import settings that hold nothing, the others holding their own path as text.
	Ref<Project> CreateProjectWithFiles(const std::string& directory, const std::vector<std::string>& files = {})
	{
		const Ref<Project> project = CreateTestProject(directory, "Files Game");
		Scene scene;
		scene.CreateEntity("Ship");
		REQUIRE(SceneSerializer::Save(scene, project->GetAssetDirectory() / "Scenes" / "Level.stscene"));
		for (const std::string& file : files)
		{
			const std::filesystem::path path = project->GetAssetDirectory() / FileSystem::ToPath(file);
			REQUIRE(FileSystem::CreateDirectories(path.parent_path()));
			if (EditorScene::IsScenePath(file))
				REQUIRE(SceneSerializer::Save(Scene(), path));
			else if (path.extension() == ".png")
				REQUIRE(Image(2, 2).SavePNG(path));
			else if (path.extension() == ".meta")
				REQUIRE(FileSystem::WriteFileText(path, R"({ "Version": 1 })"));
			else
				REQUIRE(FileSystem::WriteFileText(path, file));
		}
		project->GetSpecification().StartScene = "Scenes/Level.stscene";
		REQUIRE(project->Save());
		return project;
	}

	// The scene the game of the project in @p projectFile starts with, as its file says.
	std::string ReadStartScene(const std::filesystem::path& projectFile)
	{
		const Ref<Project> saved = Project::Load(projectFile);
		REQUIRE(saved);
		return saved->GetSpecification().StartScene;
	}

	std::vector<std::string> ListNames(std::string_view folder)
	{
		std::vector<std::string> names;
		for (const ProjectFiles::Entry& entry : ProjectFiles::List(folder))
			names.push_back(entry.Name);
		return names;
	}

	// The texture of the sprite of the entity called @p name in the scene or prefab file at the
	// asset path @p file, as the file has it.
	std::string ReadTexture(const Project& project, std::string_view file, std::string_view name)
	{
		const std::optional<std::string> text = FileSystem::ReadFileText(project.GetAssetDirectory() / FileSystem::ToPath(file));
		REQUIRE(text);
		const Json root = Json::parse(*text);
		std::string texture;
		for (const Json& entity : root.at("Entities"))
		{
			if (entity.at("Name").get<std::string>() == name)
				texture = entity.at("SpriteRenderer").at("Texture").get<std::string>();
		}
		return texture;
	}

}

TEST_CASE("The scene and the start of the game follow the files that the editor moves", "[editor][editorlayer][files]")
{
	const Ref<Project> project = CreateProjectWithFiles("Editor-Content-Follow", { "Scripts/Player.py" });
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorLayer& editor = fixture.GetEditor();
	REQUIRE(fixture.GetScene().GetPath() == "Scenes/Level.stscene");

	SECTION("Renamed and moved, the scene keeps its changes and the game starts with it")
	{
		fixture.GetScene().CreateEntity("Rock");
		CHECK(editor.RenameAsset("scenes/level.stscene", "Stage.stscene") == "Scenes/Stage.stscene");
		CHECK(fixture.GetScene().GetPath() == "Scenes/Stage.stscene");
		CHECK(fixture.GetScene().HasUnsavedChanges());
		CHECK(ReadStartScene(project->GetProjectFile()) == "Scenes/Stage.stscene");

		CHECK(editor.CreateFolder("", "Levels") == "Levels");
		CHECK(editor.MoveAsset("Scenes", "Levels") == "Levels/Scenes");
		CHECK(fixture.GetScene().GetPath() == "Levels/Scenes/Stage.stscene");
		CHECK(editor.GetProject()->GetSpecification().StartScene == "Levels/Scenes/Stage.stscene");
		CHECK(ReadStartScene(project->GetProjectFile()) == "Levels/Scenes/Stage.stscene");

		REQUIRE(editor.SaveScene());
		CHECK(FileSystem::IsFile(project->GetAssetDirectory() / "Levels" / "Scenes" / "Stage.stscene"));
		CHECK_FALSE(fixture.GetScene().HasUnsavedChanges());
	}

	SECTION("A scene whose file is no scene file any more has none")
	{
		REQUIRE_FALSE(fixture.GetScene().HasUnsavedChanges());
		const ScopedWarningCounter warnings;
		CHECK(editor.RenameAsset("Scenes/Level.stscene", "Level.txt") == "Scenes/Level.txt");
		CHECK(fixture.GetScene().GetPath().empty());
		CHECK(fixture.GetScene().HasUnsavedChanges());
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(ReadStartScene(project->GetProjectFile()) == "Scenes/Level.stscene");
	}

	SECTION("A scene whose file is deleted has none and holds unsaved changes")
	{
		const ScopedWarningCounter warnings;
		CHECK(editor.DeleteAsset("Scenes"));
		CHECK_FALSE(ProjectFiles::IsFolder("Scenes"));
		CHECK(fixture.GetScene().GetPath().empty());
		CHECK(fixture.GetScene().HasUnsavedChanges());
		CHECK(GetNames(GetAllEntities(*fixture.GetScene().GetScene())) == std::vector<std::string>{ "Ship" });
		CHECK(warnings.GetWarningCount() == 1);
	}

	SECTION("Other files leave the scene as it is")
	{
		CHECK(editor.RenameAsset("Scripts/Player.py", "Hero.py") == "Scripts/Hero.py");
		CHECK(editor.DeleteAsset("Scripts/Hero.py"));
		CHECK(fixture.GetScene().GetPath() == "Scenes/Level.stscene");
		CHECK_FALSE(fixture.GetScene().HasUnsavedChanges());
	}

	SECTION("What cannot be done changes nothing")
	{
		fixture.ExpectErrors(4);
		const ScopedErrorCounter errors;
		CHECK(editor.RenameAsset("Scenes/Missing.stscene", "Other.stscene").empty());
		CHECK(editor.MoveAsset("Scenes/Level.stscene", "Missing").empty());
		CHECK_FALSE(editor.DeleteAsset("Missing"));
		CHECK(editor.CreateFolder("", "Scenes").empty());
		CHECK(errors.GetErrorCount() == 4);
		CHECK(fixture.GetScene().GetPath() == "Scenes/Level.stscene");
	}

	SECTION("They need an open project")
	{
		editor.CloseProject();
		fixture.ExpectErrors(5);
		const ScopedErrorCounter errors;
		CHECK_THROWS_AS(editor.CreateFolder("", "Folder"), AssertionException);
		CHECK_THROWS_AS(editor.RenameAsset("Scenes", "Levels"), AssertionException);
		CHECK_THROWS_AS(editor.MoveAsset("Scenes", ""), AssertionException);
		CHECK_THROWS_AS(editor.DeleteAsset("Scenes"), AssertionException);
		CHECK_THROWS_AS(editor.RequestOpenScene("Scenes/Level.stscene"), AssertionException);
		CHECK(errors.GetErrorCount() == 5);
	}
}

TEST_CASE("Components follow the files that the editor renames and moves", "[editor][editorlayer][files]")
{
	const Ref<Project> project = CreateProjectWithFiles("Editor-Content-References", { "Textures/Ship.png", "Textures/Rock.png", "Notes/Plan.txt" });
	const std::filesystem::path assets = project->GetAssetDirectory();
	// The scene that the editor opens refers to the files, and so do another scene and a prefab.
	{
		Scene level;
		level.CreateEntity("Ship").AddComponent<SpriteRendererComponent>().Texture = "Textures/Ship.png";
		REQUIRE(SceneSerializer::Save(level, assets / "Scenes" / "Level.stscene"));
		Scene other;
		other.CreateEntity("Wreck").AddComponent<SpriteRendererComponent>().Texture = "Textures/Ship.png";
		REQUIRE(SceneSerializer::Save(other, assets / "Scenes" / "Other.stscene"));
		Scene rocks;
		const Entity rock = rocks.CreateEntity("Rock");
		rock.AddComponent<SpriteRendererComponent>().Texture = "Textures/Rock.png";
		REQUIRE(FileSystem::CreateDirectories(assets / "Prefabs"));
		REQUIRE(Prefab::Create(rock)->Save(assets / "Prefabs" / "Rock.stprefab"));
	}
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorLayer& editor = fixture.GetEditor();
	EditorScene& scene = fixture.GetScene();
	const Entity ship = fixture.FindEntity("Ship");
	const auto getTexture = [&]() { return ship.GetComponent<SpriteRendererComponent>().Texture.GetPath(); };
	REQUIRE(getTexture() == "Textures/Ship.png");

	SECTION("A renamed file takes the components that refer to it along")
	{
		const std::filesystem::path prefab = assets / "Prefabs" / "Rock.stprefab";
		const std::filesystem::file_time_type written = std::filesystem::last_write_time(prefab);
		const uint64_t generation = AssetManager::GetGeneration();
		CHECK(editor.RenameAsset("textures/ship.png", "Hero.png") == "Textures/Hero.png");
		CHECK(getTexture() == "Textures/Hero.png");
		CHECK_FALSE(scene.HasUnsavedChanges());
		CHECK(ReadTexture(*project, "Scenes/Level.stscene", "Ship") == "Textures/Hero.png");
		CHECK(ReadTexture(*project, "Scenes/Other.stscene", "Wreck") == "Textures/Hero.png");

		// A file that does not refer to it is not written again.
		CHECK(ReadTexture(*project, "Prefabs/Rock.stprefab", "Rock") == "Textures/Rock.png");
		// Catch cannot print the times of libc++, which count in 128 bits.
		const bool unchanged = std::filesystem::last_write_time(prefab) == written;
		CHECK(unchanged);

		// The asset directory is looked at again once for the rename and once for the files
		// that are written again, however many they are.
		CHECK(AssetManager::GetGeneration() == generation + 2);
	}

	SECTION("A moved folder takes the components that refer to what is in it along")
	{
		CHECK(editor.CreateFolder("", "Art") == "Art");
		CHECK(editor.MoveAsset("Textures", "Art") == "Art/Textures");
		CHECK(getTexture() == "Art/Textures/Ship.png");
		CHECK_FALSE(scene.HasUnsavedChanges());
		CHECK(ReadTexture(*project, "Scenes/Level.stscene", "Ship") == "Art/Textures/Ship.png");
		CHECK(ReadTexture(*project, "Scenes/Other.stscene", "Wreck") == "Art/Textures/Ship.png");
		CHECK(ReadTexture(*project, "Prefabs/Rock.stprefab", "Rock") == "Art/Textures/Rock.png");

		// The prefab puts copies that refer to where the files are now into the scene.
		const Entity rock = scene.InstantiatePrefab("Prefabs/Rock.stprefab");
		REQUIRE(rock);
		CHECK(rock.GetComponent<SpriteRendererComponent>().Texture.GetPath() == "Art/Textures/Rock.png");
	}

	SECTION("A moved folder that holds the file of the scene takes it along, and the files that it refers to")
	{
		CHECK(editor.MoveAsset("Textures", "Scenes") == "Scenes/Textures");
		CHECK(editor.CreateFolder("", "World") == "World");
		CHECK(editor.MoveAsset("Scenes", "World") == "World/Scenes");
		CHECK(scene.GetPath() == "World/Scenes/Level.stscene");
		CHECK(getTexture() == "World/Scenes/Textures/Ship.png");
		CHECK_FALSE(scene.HasUnsavedChanges());
		CHECK(ReadTexture(*project, "World/Scenes/Level.stscene", "Ship") == "World/Scenes/Textures/Ship.png");
		CHECK(ReadTexture(*project, "World/Scenes/Other.stscene", "Wreck") == "World/Scenes/Textures/Ship.png");
		CHECK(ReadTexture(*project, "Prefabs/Rock.stprefab", "Rock") == "World/Scenes/Textures/Rock.png");
	}

	SECTION("A scene keeps its unsaved changes, and its file follows as it was saved")
	{
		scene.BeginChange("Paint Ship");
		scene.Record(ship);
		ship.GetComponent<SpriteRendererComponent>().Texture = "Textures/Rock.png";
		scene.EndChange();
		CHECK(editor.RenameAsset("Textures", "Art") == "Art");
		CHECK(getTexture() == "Art/Rock.png");
		CHECK(scene.HasUnsavedChanges());
		CHECK(ReadTexture(*project, "Scenes/Level.stscene", "Ship") == "Art/Ship.png");

		scene.Undo();
		CHECK(getTexture() == "Art/Ship.png");
		CHECK_FALSE(scene.HasUnsavedChanges());
	}

	SECTION("A deleted file leaves the references to it as they are")
	{
		CHECK(editor.DeleteAsset("Textures/Ship.png"));
		CHECK(getTexture() == "Textures/Ship.png");
		CHECK_FALSE(scene.HasUnsavedChanges());
		CHECK(ReadTexture(*project, "Scenes/Other.stscene", "Wreck") == "Textures/Ship.png");
	}

	SECTION("A file that cannot follow says so, and the scene whose file it is holds unsaved changes")
	{
		// Other programs wrote what the editor cannot read.
		REQUIRE(FileSystem::WriteFileText(assets / "Scenes" / "Other.stscene", "{ \"Entities\": ["));
		REQUIRE(FileSystem::WriteFileText(assets / "Scenes" / "Level.stscene", R"({ "Version": 2 })"));

		// The scene does not refer to the notes and stays as it is.
		fixture.ExpectErrors(4);
		{
			const ScopedErrorCounter errors;
			CHECK(editor.RenameAsset("Notes", "Plans") == "Plans");
			CHECK(errors.GetErrorCount() == 2);
		}
		CHECK_FALSE(scene.HasUnsavedChanges());
		{
			const ScopedErrorCounter errors;
			CHECK(editor.RenameAsset("Textures", "Art") == "Art");
			CHECK(errors.GetErrorCount() == 2);
		}
		CHECK(getTexture() == "Art/Ship.png");
		CHECK(scene.HasUnsavedChanges());
		CHECK(ReadTexture(*project, "Prefabs/Rock.stprefab", "Rock") == "Art/Rock.png");

		// Saved, the scene is in its file again.
		REQUIRE(editor.SaveScene());
		CHECK_FALSE(scene.HasUnsavedChanges());
		CHECK(ReadTexture(*project, "Scenes/Level.stscene", "Ship") == "Art/Ship.png");
	}

#ifdef ST_PLATFORM_WINDOWS
	SECTION("A file that cannot be written again says so, and the scene whose file it is holds unsaved changes")
	{
		// Another program has the file of the scene open and lets nobody replace it, which
		// only Windows heeds.
		fixture.ExpectErrors(1);
		{
			const HeldFile held(assets / "Scenes" / "Level.stscene", HeldFile::Sharing::AllButDeletion);
			const ScopedErrorCounter errors;
			CHECK(editor.RenameAsset("Textures", "Art") == "Art");
			CHECK(errors.GetErrorCount() == 1);
		}
		CHECK(getTexture() == "Art/Ship.png");
		CHECK(scene.HasUnsavedChanges());
		CHECK(ReadTexture(*project, "Scenes/Level.stscene", "Ship") == "Textures/Ship.png");
		CHECK(ReadTexture(*project, "Scenes/Other.stscene", "Wreck") == "Art/Ship.png");
	}
#endif

	SECTION("The game that plays keeps the references it started with")
	{
		REQUIRE(editor.PlayGame());
		CHECK(editor.RenameAsset("Textures", "Art") == "Art");
		CHECK(getTexture() == "Art/Ship.png");
		const Entity played = editor.GetGame()->GetScene()->FindEntityByName("Ship");
		REQUIRE(played);
		CHECK(played.GetComponent<SpriteRendererComponent>().Texture.GetPath() == "Textures/Ship.png");
	}
}

TEST_CASE("The content browser goes through the folders of the project and opens scenes", "[editor][content]")
{
	const Ref<Project> project = CreateProjectWithFiles("Editor-Content-Browse", { "Textures/Box.png", "Textures/Box.png.meta", "Scenes/Other.stscene", ".hidden" });
	REQUIRE(FileSystem::CreateDirectories(project->GetAssetDirectory() / "Empty"));
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	fixture.RunFrames(2);
	ContentBrowserPanel& content = fixture.GetEditor().GetContentBrowser();

	CHECK(content.GetFolder().empty());
	CHECK(fixture.FindItem("Empty", c_Content));
	CHECK(fixture.FindItem("Scenes", c_Content));
	CHECK(fixture.FindItem("Textures", c_Content));
	CHECK(fixture.FindItem(".hidden", c_Content) == nullptr);

	fixture.DoubleClickItem("Textures", c_Content);
	fixture.RunFrames();
	CHECK(content.GetFolder() == "Textures");
	CHECK(fixture.FindItem("Box.png", c_Content));
	CHECK(fixture.FindItem("Box.png.meta", c_Content) == nullptr);

	fixture.WaitPastDoubleClickTime();
	fixture.ClickItem("Box.png", c_Content);
	CHECK(content.GetSelection() == "Textures/Box.png");

	// The path above the list leads back.
	fixture.WaitPastDoubleClickTime();
	fixture.ClickItem("Assets", c_Content);
	fixture.RunFrames();
	CHECK(content.GetFolder().empty());
	CHECK(content.GetSelection().empty());

	SECTION("A double click opens a scene, once the user has said what becomes of the changes")
	{
		fixture.GetScene().CreateEntity("Planet");
		fixture.WaitPastDoubleClickTime();
		fixture.DoubleClickItem("Scenes", c_Content);
		fixture.RunFrames();
		fixture.WaitPastDoubleClickTime();
		fixture.DoubleClickItem("Other.stscene", c_Content);
		fixture.RunFrames(2);
		CHECK(fixture.GetScene().GetPath() == "Scenes/Level.stscene");
		fixture.ClickItem("Don't Save", "Unsaved Changes");
		fixture.RunFrames();
		CHECK(fixture.GetScene().GetPath() == "Scenes/Other.stscene");
	}

	SECTION("A folder that goes away leaves the asset directory to show")
	{
		REQUIRE(content.SetFolder("textures"));
		CHECK(content.GetFolder() == "Textures");
		CHECK_FALSE(content.SetFolder("Missing"));
		CHECK_FALSE(content.SetFolder("Textures/Box.png"));
		CHECK(content.GetFolder() == "Textures");

		REQUIRE(fixture.GetEditor().DeleteAsset("Textures"));
		fixture.RunFrames();
		CHECK(content.GetFolder().empty());
		CHECK(fixture.FindItem("Scenes", c_Content));
	}

	SECTION("Scenes that the editor saves show up at once")
	{
		REQUIRE(content.SetFolder("Scenes"));
		fixture.RunFrames();
		REQUIRE(fixture.GetEditor().SaveSceneAs("Scenes/Copy.stscene"));
		fixture.RunFrames();
		CHECK(fixture.FindItem("Copy.stscene", c_Content));
	}

	SECTION("Every project starts at its asset directory")
	{
		REQUIRE(content.SetFolder("Textures"));
		const Ref<Project> other = CreateProjectWithFiles("Editor-Content-Browse-Other", { "Sounds/Beep.wav" });
		REQUIRE(fixture.GetEditor().OpenProject(other->GetProjectFile()));
		fixture.RunFrames();
		CHECK(content.GetFolder().empty());
		CHECK(fixture.FindItem("Sounds", c_Content));
		CHECK(fixture.FindItem("Textures", c_Content) == nullptr);

		// Also the same project, opened again after it was closed.
		REQUIRE(content.SetFolder("Sounds"));
		fixture.GetEditor().CloseProject();
		fixture.RunFrames();
		REQUIRE(fixture.GetEditor().OpenProject(other->GetProjectFile()));
		fixture.RunFrames();
		CHECK(content.GetFolder().empty());
	}
}

TEST_CASE("The content browser makes, renames and deletes folders and files", "[editor][content]")
{
	const Ref<Project> project = CreateProjectWithFiles("Editor-Content-Change", { "Textures/Box.png", "Textures/Box.png.meta" });
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	fixture.RunFrames(2);
	ContentBrowserPanel& content = fixture.GetEditor().GetContentBrowser();

	SECTION("A new folder is named as it is made")
	{
		fixture.ClickItem("##Below", c_Content, Mouse::ButtonRight);
		fixture.ClickItem("New Folder");
		fixture.RunFrames(2);
		CHECK(ProjectFiles::IsFolder("New Folder"));
		CHECK(content.GetSelection() == "New Folder");
		REQUIRE(fixture.FindItem("##Rename", c_Content));

		fixture.Type("Sprites");
		fixture.PressKey(Key::Enter);
		fixture.RunFrames(2);
		CHECK(ListNames("") == std::vector<std::string>{ "Scenes", "Sprites", "Textures" });
		CHECK(content.GetSelection() == "Sprites");
		CHECK(fixture.FindItem("Sprites", c_Content));
	}

	SECTION("Escape keeps the old name")
	{
		fixture.ClickItem("Textures", c_Content, Mouse::ButtonRight);
		fixture.ClickItem("Rename");
		fixture.RunFrames(2);
		REQUIRE(fixture.FindItem("##Rename", c_Content));
		fixture.Type("Images");
		fixture.PressKey(Key::Escape);
		fixture.RunFrames(2);
		CHECK(ListNames("") == std::vector<std::string>{ "Scenes", "Textures" });
		CHECK(fixture.FindItem("##Rename", c_Content) == nullptr);
	}

	SECTION("A file is renamed with its import settings")
	{
		REQUIRE(content.SetFolder("Textures"));
		fixture.RunFrames();
		fixture.ClickItem("Box.png", c_Content, Mouse::ButtonRight);
		fixture.ClickItem("Rename");
		fixture.RunFrames(2);
		REQUIRE(fixture.FindItem("##Rename", c_Content));
		fixture.PressKey(Key::A, KeyModifiers::Command);
		fixture.Type("Crate.png");
		fixture.PressKey(Key::Enter);
		fixture.RunFrames(2);
		CHECK(ListNames("Textures") == std::vector<std::string>{ "Crate.png" });
		CHECK(FileSystem::IsFile(project->GetAssetDirectory() / "Textures" / "Crate.png.meta"));
		CHECK(content.GetSelection() == "Textures/Crate.png");
	}

	SECTION("Deleting asks first")
	{
		fixture.ClickItem("Textures", c_Content, Mouse::ButtonRight);
		fixture.ClickItem("Delete...");
		fixture.RunFrames(2);
		fixture.ClickItem("Cancel", "Delete Asset");
		fixture.RunFrames();
		CHECK(ProjectFiles::IsFolder("Textures"));

		fixture.WaitPastDoubleClickTime();
		fixture.ClickItem("Textures", c_Content, Mouse::ButtonRight);
		fixture.ClickItem("Delete...");
		fixture.RunFrames(2);
		fixture.ClickItem("Delete", "Delete Asset");
		fixture.RunFrames(2);
		CHECK_FALSE(ProjectFiles::IsFolder("Textures"));
		CHECK(fixture.FindItem("Textures", c_Content) == nullptr);
	}
}

TEST_CASE("Files dropped on the editor are imported into the folder the content browser shows", "[editor][content]")
{
	const Ref<Project> project = CreateProjectWithFiles("Editor-Content-Import", { "Textures/Box.png" });
	const std::filesystem::path source = CreateCleanDirectory("Editor-Content-Import-Source");
	REQUIRE(FileSystem::WriteFileText(source / "Ball.png", "ball"));
	REQUIRE(FileSystem::WriteFileText(source / "Beep.wav", "beep"));

	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	fixture.RunFrames(2);
	REQUIRE(fixture.GetEditor().GetContentBrowser().SetFolder("Textures"));
	fixture.RunFrames();

	// The second one cannot be imported and is said so; the others are.
	fixture.ExpectErrors(1);
	WindowDropEvent drop({ source / "Ball.png", source / "Missing.png", source / "Beep.wav" });
	fixture.GetApplication().OnEvent(drop);
	CHECK(drop.Handled);
	fixture.RunFrames(2);
	CHECK(ListNames("Textures") == std::vector<std::string>{ "Ball.png", "Beep.wav", "Box.png" });
	CHECK(fixture.FindItem("Ball.png", c_Content));
	CHECK(fixture.FindItem("Beep.wav", c_Content));

	CHECK(fixture.GetEditor().ImportFiles({ source / "Ball.png" }, "") == std::vector<std::string>{ "Ball.png" });

	// Without a project there is nowhere to put them.
	fixture.GetEditor().CloseProject();
	WindowDropEvent ignored({ source / "Ball.png" });
	fixture.GetApplication().OnEvent(ignored);
	CHECK_FALSE(ignored.Handled);
	fixture.ExpectErrors(1);
	CHECK_THROWS_AS(fixture.GetEditor().ImportFiles({ source / "Ball.png" }, ""), AssertionException);
}

TEST_CASE("Files are dragged from the content browser into folders and into the scene", "[editor][content]")
{
	const Ref<Project> project = CreateProjectWithFiles("Editor-Content-Drag", { "Textures/Box.png" });
	{
		Scene satellite;
		satellite.CreateEntity("Satellite");
		REQUIRE(Prefab::Create(satellite.FindEntityByName("Satellite"))->Save(project->GetAssetDirectory() / "Satellite.stprefab"));
	}
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	fixture.RunFrames(2);
	ContentBrowserPanel& content = fixture.GetEditor().GetContentBrowser();

	SECTION("onto a folder, which takes it in")
	{
		fixture.Drag(fixture.GetItem("Satellite.stprefab", c_Content).GetVisibleCenter(), fixture.GetItem("Textures", c_Content).GetVisibleCenter());
		fixture.RunFrames(2);
		CHECK(ListNames("Textures") == std::vector<std::string>{ "Box.png", "Satellite.stprefab" });
		CHECK(fixture.FindItem("Satellite.stprefab", c_Content) == nullptr);
	}

	SECTION("onto the path above, which takes it back")
	{
		REQUIRE(content.SetFolder("Textures"));
		fixture.RunFrames();
		fixture.Drag(fixture.GetItem("Box.png", c_Content).GetVisibleCenter(), fixture.GetItem("Assets", c_Content).GetVisibleCenter());
		fixture.RunFrames(2);
		CHECK(ListNames("") == std::vector<std::string>{ "Scenes", "Textures", "Box.png", "Satellite.stprefab" });
		CHECK(ListNames("Textures").empty());
	}

	SECTION("onto the hierarchy, which puts the prefab into the scene")
	{
		fixture.Drag(fixture.GetItem("Satellite.stprefab", c_Content).GetVisibleCenter(), fixture.GetItem("Ship", SceneHierarchyPanel::Title).GetVisibleCenter());
		fixture.RunFrames(2);
		CHECK(fixture.GetScene().GetScene()->FindEntityByName("Satellite"));
	}
}
