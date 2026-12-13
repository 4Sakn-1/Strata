#include "Editor/EditorTestUtils.h"
#include "Game/GameTestUtils.h"
#include "TestUtils.h"

#include <Editor/EditorLayer.h>
#include <Editor/ProjectSettingsPanel.h>

#include <Strata/Core/Application.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/KeyCodes.h>
#include <Strata/Core/MouseCodes.h>
#include <Strata/Events/MouseEvent.h>
#include <Strata/ImGui/ImGuiItemRecorder.h>
#include <Strata/Physics/PhysicsSettings.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Texture.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>

#include <catch2/catch_test_macros.hpp>
#include <glm/glm.hpp>
#include <imgui_internal.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	constexpr std::string_view c_Window = ProjectSettingsPanel::Title;

	// The window that ImGui gives the menu bar.
	constexpr std::string_view c_MenuBar = "##MainMenuBar";

	// A project whose game starts with the scene "Scenes/Main.stscene", with another scene,
	// "Scenes/Level.stscene", and a file that is no scene.
	Ref<Project> CreateSettingsProject(const std::string& directory)
	{
		const Ref<Project> project = CreateTestProject(directory, "Ship Game");
		Scene scene;
		REQUIRE(SceneSerializer::Save(scene, project->GetAssetDirectory() / "Scenes" / "Main.stscene"));
		REQUIRE(SceneSerializer::Save(scene, project->GetAssetDirectory() / "Scenes" / "Level.stscene"));
		WriteProjectFile(*project, "Notes.txt", "Ships fly.");
		project->GetSpecification().StartScene = "Scenes/Main.stscene";
		REQUIRE(project->Save());
		return project;
	}

	// Opens the window with its item of the menu Project, or closes it.
	void ToggleWindow(EditorFixture& fixture)
	{
		fixture.ClickItem("Project", c_MenuBar);
		fixture.ClickItem(ProjectSettingsPanel::Title, "Project");
		fixture.RunFrames(2);
	}

	// Types @p text into a field of the window in place of what it holds, and confirms it. A
	// double click turns a field of numbers into one of text.
	void TypeInto(EditorFixture& fixture, std::string_view field, std::string_view text)
	{
		fixture.WaitPastDoubleClickTime();
		fixture.DoubleClickItem(field, c_Window);
		fixture.PressKey(Key::A, KeyModifiers::Command);
		fixture.Type(text);
		fixture.PressKey(Key::Enter);
		fixture.RunFrames();
	}

	// The settings as the project file holds them.
	ProjectSpecification ReadSaved(EditorFixture& fixture)
	{
		const Ref<Project> saved = Project::Load(fixture.GetEditor().GetProject()->GetProjectFile());
		REQUIRE(saved);
		return saved->GetSpecification();
	}

}

TEST_CASE("The project settings change the settings of the project and save them", "[editor][projectsettings]")
{
	EditorFixture fixture(EditorSpecification{ CreateSettingsProject("Editor-ProjectSettings-Fields")->GetProjectFile() });
	fixture.RunFrames(2);
	const ProjectSpecification& settings = fixture.GetEditor().GetProject()->GetSpecification();

	// The window opens from the menu Project.
	CHECK(fixture.FindItem("##Name", c_Window) == nullptr);
	ToggleWindow(fixture);
	REQUIRE(fixture.FindItem("##Name", c_Window));

	SECTION("the name, once it is entered, if it can be that of a file")
	{
		fixture.ClickItem("##Name", c_Window);
		fixture.PressKey(Key::A, KeyModifiers::Command);
		fixture.Type("Moon Game");
		CHECK(settings.Name == "Ship Game");
		fixture.PressKey(Key::Enter);
		fixture.RunFrames();
		CHECK(settings.Name == "Moon Game");
		CHECK(ReadSaved(fixture).Name == "Moon Game");

		TypeInto(fixture, "##Name", "Moon: Game");
		CHECK(settings.Name == "Moon Game");
	}

	SECTION("the scene the game starts with, from a list of the scenes")
	{
		fixture.ClickItem("...##Start Scene", c_Window);
		fixture.RunFrames();
		const std::string list = fixture.GetItem("Scenes/Level.stscene").Window;
		CHECK(fixture.FindItem("Scenes/Main.stscene", list));
		CHECK(fixture.FindItem("Notes.txt", list) == nullptr);
		fixture.ClickItem("Scenes/Level.stscene", list);
		fixture.RunFrames();
		CHECK(settings.StartScene == "Scenes/Level.stscene");
		CHECK(ReadSaved(fixture).StartScene == "Scenes/Level.stscene");

		// The button beside the field takes the start scene away.
		fixture.ClickItem("x##Start Scene", c_Window);
		fixture.RunFrames();
		CHECK(settings.StartScene.empty());
		CHECK(ReadSaved(fixture).StartScene.empty());
	}

	SECTION("the window, within the sizes that game windows can have")
	{
		TypeInto(fixture, "##Width", "640");
		CHECK(settings.WindowWidth == 640);
		TypeInto(fixture, "##Height", "100000");
		CHECK(settings.WindowHeight == Project::MaxWindowSize);
		TypeInto(fixture, "##Width", "3");
		CHECK(settings.WindowWidth == Project::MinWindowSize);
		fixture.ClickItem("##Fullscreen", c_Window);
		fixture.RunFrames();
		CHECK(settings.Fullscreen);

		const ProjectSpecification saved = ReadSaved(fixture);
		CHECK(saved.WindowWidth == Project::MinWindowSize);
		CHECK(saved.WindowHeight == Project::MaxWindowSize);
		CHECK(saved.Fullscreen);
	}

	SECTION("the filter of textures")
	{
		// The combo says that it opens, whether it is open and whether the mouse is on it.
		const int closed = fixture.GetItem("##Texture Filter", c_Window).StatusFlags;
		CHECK((closed & ImGuiItemStatusFlags_Openable) != 0);
		CHECK((closed & ImGuiItemStatusFlags_Opened) == 0);
		fixture.ClickItem("##Texture Filter", c_Window);
		fixture.RunFrames();
		const int open = fixture.GetItem("##Texture Filter", c_Window).StatusFlags;
		CHECK((open & ImGuiItemStatusFlags_Opened) != 0);
		CHECK((open & ImGuiItemStatusFlags_HoveredRect) != 0);
		fixture.ClickItem("Nearest");
		fixture.RunFrames();
		CHECK((fixture.GetItem("##Texture Filter", c_Window).StatusFlags & ImGuiItemStatusFlags_Opened) == 0);
		CHECK(settings.DefaultTextureFilter == TextureFilter::Nearest);
		CHECK(ReadSaved(fixture).DefaultTextureFilter == TextureFilter::Nearest);
	}

	SECTION("the physics, within its limits")
	{
		TypeInto(fixture, "##Gravity Y", "-20");
		CHECK(settings.Physics.Gravity == glm::vec2(0.0f, -20.0f));
		TypeInto(fixture, "##Steps per Second", "5000");
		CHECK(settings.Physics.StepsPerSecond == PhysicsSettings::StepsPerSecondLimit);
		TypeInto(fixture, "##Sub-Steps", "0");
		CHECK(settings.Physics.SubSteps == 1);

		const ProjectSpecification saved = ReadSaved(fixture);
		CHECK(saved.Physics.Gravity == glm::vec2(0.0f, -20.0f));
		CHECK(saved.Physics.StepsPerSecond == PhysicsSettings::StepsPerSecondLimit);
		CHECK(saved.Physics.SubSteps == 1);
	}
}

TEST_CASE("The project settings save an edit once it is done, and follow the project otherwise", "[editor][projectsettings]")
{
	EditorFixture fixture(EditorSpecification{ CreateSettingsProject("Editor-ProjectSettings-Edits")->GetProjectFile() });
	fixture.RunFrames(2);
	EditorLayer& editor = fixture.GetEditor();
	const ProjectSpecification& settings = editor.GetProject()->GetSpecification();
	ToggleWindow(fixture);

	// A drag changes the settings when it ends.
	const glm::vec2 center = fixture.GetItem("##Max Steps per Frame", c_Window).GetVisibleCenter();
	fixture.MoveMouse(center);
	MouseButtonPressedEvent press(Mouse::ButtonLeft);
	fixture.GetApplication().OnEvent(press);
	fixture.RunFrames();
	fixture.MoveMouse(center + glm::vec2(60.0f, 0.0f));
	fixture.MoveMouse(center + glm::vec2(120.0f, 0.0f));
	CHECK(settings.Physics.MaxStepsPerFrame == 8);
	CHECK(ReadSaved(fixture).Physics.MaxStepsPerFrame == 8);

	// What changes the project meanwhile, as tools can, stays: the edit changes only what
	// it changed.
	ProjectSpecification meanwhile = settings;
	meanwhile.Name = "Moon Game";
	meanwhile.WindowHeight = 500;
	REQUIRE(editor.SetProjectSettings(meanwhile));
	fixture.MoveMouse(center + glm::vec2(140.0f, 0.0f));
	MouseButtonReleasedEvent release(Mouse::ButtonLeft);
	fixture.GetApplication().OnEvent(release);
	fixture.RunFrames();
	const uint32_t dragged = settings.Physics.MaxStepsPerFrame;
	CHECK(dragged > 8);
	CHECK(settings.Name == "Moon Game");
	CHECK(settings.WindowHeight == 500);
	const ProjectSpecification saved = ReadSaved(fixture);
	CHECK(saved.Physics.MaxStepsPerFrame == dragged);
	CHECK(saved.Name == "Moon Game");
	CHECK(saved.WindowHeight == 500);

	// So does a part of a pair of numbers that the edit left as it was: of the gravity, whose
	// parts have fields of their own, the edit changes the part it dragged.
	const glm::vec2 gravityX = fixture.GetItem("##Gravity X", c_Window).GetVisibleCenter();
	fixture.MoveMouse(gravityX);
	MouseButtonPressedEvent gravityPress(Mouse::ButtonLeft);
	fixture.GetApplication().OnEvent(gravityPress);
	fixture.RunFrames();
	fixture.MoveMouse(gravityX + glm::vec2(60.0f, 0.0f));
	meanwhile = settings;
	meanwhile.Physics.Gravity = { 0.0f, -20.0f };
	REQUIRE(editor.SetProjectSettings(meanwhile));
	fixture.MoveMouse(gravityX + glm::vec2(80.0f, 0.0f));
	MouseButtonReleasedEvent gravityRelease(Mouse::ButtonLeft);
	fixture.GetApplication().OnEvent(gravityRelease);
	fixture.RunFrames();
	CHECK(settings.Physics.Gravity.x > 0.0f);
	CHECK(settings.Physics.Gravity.y == -20.0f);
	CHECK(ReadSaved(fixture).Physics.Gravity == settings.Physics.Gravity);

	// What changes the project elsewhere shows, and the next edit keeps it.
	ProjectSpecification changed = settings;
	changed.Name = "Sun Game";
	REQUIRE(editor.SetProjectSettings(changed));
	fixture.RunFrames();
	TypeInto(fixture, "##Width", "800");
	CHECK(settings.WindowWidth == 800);
	CHECK(settings.Name == "Sun Game");
	CHECK(settings.Physics.MaxStepsPerFrame == dragged);

	// A project that cannot be saved keeps its settings, which the fields show again.
	const std::filesystem::path file = editor.GetProject()->GetProjectFile();
	std::error_code error;
	REQUIRE(std::filesystem::remove(file, error));
	REQUIRE(FileSystem::CreateDirectories(file));
	fixture.ExpectErrors(1);
	TypeInto(fixture, "##Width", "900");
	CHECK(settings.WindowWidth == 800);

	REQUIRE(std::filesystem::remove(file, error));
	REQUIRE(editor.GetProject()->Save());
	TypeInto(fixture, "##Height", "600");
	CHECK(settings.WindowHeight == 600);
	CHECK(ReadSaved(fixture).WindowWidth == 800);

	// The window closes from the menu, and with the project.
	ToggleWindow(fixture);
	CHECK(fixture.FindItem("##Name", c_Window) == nullptr);
	ToggleWindow(fixture);
	CHECK(fixture.FindItem("##Name", c_Window));
	editor.CloseProject();
	fixture.RunFrames(2);
	CHECK(fixture.FindItem("##Name", c_Window) == nullptr);
}
