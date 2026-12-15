#include "Editor/EditorTestUtils.h"
#include "Game/GameTestUtils.h"
#include "Scripting/ScriptTestUtils.h"
#include "TestUtils.h"

#include <Editor/EditorLayer.h>
#include <Editor/EditorScene.h>
#include <Editor/GamePanel.h>
#include <Editor/PlayingScenePanel.h>
#include <Editor/PropertiesPanel.h>
#include <Editor/SceneHierarchyPanel.h>
#include <Editor/ViewportPanel.h>
#include <Strata/Core/Input.h>
#include <Strata/Core/KeyCodes.h>
#include <Strata/Core/MouseCodes.h>
#include <Strata/Events/MouseEvent.h>
#include <Strata/Game/Game.h>
#include <Strata/ImGui/ImGuiItemRecorder.h>
#include <Strata/Physics/PhysicsWorld2D.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <glm/glm.hpp>

#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// The mover moves a unit to the right in every update, and another one in every update
	// in which A is held. The pointer goes where the mouse is, and grows a unit wider for
	// every click; the aimer goes to the point of the world under the mouse. The quitters
	// end the game as it starts, or in its first update.
	constexpr std::string_view c_Script = R"py(
		import strata
		from strata import Input, Key, MouseButton, Script

		class Mover(Script):
			speed: float = 1.0

			def on_update(self, timestep):
				transform = self.entity.transform
				step = 2 if Input.is_key_pressed(Key.A) else 1
				transform.position = (transform.position.x + step, transform.position.y)

		class Pointer(Script):
			def on_create(self):
				self.clicks = 0

			def on_update(self, timestep):
				if Input.is_mouse_button_just_pressed(MouseButton.LEFT):
					self.clicks += 1
				mouse = Input.mouse_position()
				self.entity.transform.position = (mouse.x, mouse.y)
				self.entity.transform.scale = (1 + self.clicks, 1)

		class Aimer(Script):
			def on_update(self, timestep):
				camera = self.scene.primary_camera.get_component(strata.Camera)
				point = camera.viewport_to_world(Input.mouse_position())
				self.entity.transform.position = (point.x, point.y)

		class Quitter(Script):
			def on_create(self):
				strata.quit(3)

		class LateQuitter(Script):
			def on_update(self, timestep):
				strata.quit(4)

		class Spawner(Script):
			def on_create(self):
				spawned = self.scene.create_entity("Spawned")
				spawned.parent = self.entity
				spawned.transform.position = (5, 0)

		class Hider(Script):
			def on_create(self):
				strata.set_cursor_mode(strata.CursorMode.HIDDEN)

		class Locker(Script):
			def on_create(self):
				self.clicks = 0
				strata.set_cursor_mode(strata.CursorMode.LOCKED)

			def on_update(self, timestep):
				if Input.is_mouse_button_just_pressed(MouseButton.LEFT):
					self.clicks += 1
				self.entity.transform.scale = (1 + self.clicks, 1)
	)py";

	// A project whose game starts with a scene of one entity, "Ship", whose script has the
	// class @p className.
	Ref<Project> CreatePlayProject(const std::string& directory, std::string_view className)
	{
		const Ref<Project> project = CreateTestProject(directory);
		WriteProjectFile(*project, "Scripts/Game.py", Dedent(c_Script));
		WriteProjectFile(*project, "Scenes/Main.stscene", SerializeScriptedScene("Ship", "Scripts/Game.py", className));
		project->GetSpecification().StartScene = "Scenes/Main.stscene";
		REQUIRE(project->Save());
		return project;
	}

	float GetX(Entity entity)
	{
		return entity.GetComponent<TransformComponent>().Translation.x;
	}

	// The ship of the game that plays.
	Entity FindPlayedShip(EditorLayer& editor)
	{
		REQUIRE(editor.GetGame());
		Entity ship;
		for (const Entity entity : editor.GetGame()->GetScene()->GetEntitiesInOrder())
		{
			if (entity.GetName() == "Ship")
				ship = entity;
		}
		REQUIRE(ship);
		return ship;
	}

}

TEST_CASE("The editor plays a copy of the scene, which it leaves as it was", "[editor][play]")
{
	EditorFixture fixture(EditorSpecification{ CreatePlayProject("Editor-Play", "Mover")->GetProjectFile() });
	fixture.RunFrames(2);
	EditorLayer& editor = fixture.GetEditor();
	const Entity ship = fixture.FindEntity("Ship");
	CHECK(editor.GetGame() == nullptr);
	CHECK(fixture.FindItem("Stop", GamePanel::Title) == nullptr);

	// Changes that are not saved are played too: a camera that sees the game in blue.
	CameraComponent& camera = fixture.GetScene().GetScene()->CreateEntity("Camera").AddComponent<CameraComponent>();
	camera.BackgroundColor = { 0.0f, 0.0f, 1.0f, 1.0f };
	REQUIRE(editor.PlayGame());
	REQUIRE(editor.GetGame());
	CHECK(editor.GetGame()->GetScene()->GetEntitiesInOrder().size() == 2);

	fixture.RunFrames(3);
	CHECK(GetX(FindPlayedShip(editor)) == 3.0f);
	CHECK(GetX(ship) == 0.0f);

	// The game plays in a window of its own, the size of the window.
	REQUIRE(fixture.FindItem("Stop", GamePanel::Title));
	GamePanel& panel = editor.GetGamePanel();
	REQUIRE(panel.GetFramebuffer());
	CHECK(panel.GetFramebuffer()->GetWidth() == (uint32_t)(panel.GetViewMax().x - panel.GetViewMin().x));
	CHECK(panel.GetFramebuffer()->GetHeight() == (uint32_t)(panel.GetViewMax().y - panel.GetViewMin().y));
	const Image picture = panel.GetFramebuffer()->ReadPixels();
	REQUIRE(picture.IsValid());
	CHECK(glm::ivec4(picture.GetPixel(picture.GetWidth() / 2, picture.GetHeight() / 2)) == glm::ivec4(0, 0, 255, 255));

	// Paused, it stands still, and steps.
	editor.SetGamePaused(true);
	fixture.RunFrames(3);
	CHECK(GetX(FindPlayedShip(editor)) == 3.0f);
	editor.StepGame();
	CHECK(GetX(FindPlayedShip(editor)) == 4.0f);
	editor.SetGamePaused(false);
	fixture.RunFrames();
	CHECK(GetX(FindPlayedShip(editor)) == 5.0f);

	// The scene can be changed while the game plays, which plays on as it was.
	fixture.GetScene().GetScene()->CreateEntity("Added");
	fixture.RunFrames();
	CHECK(editor.GetGame()->GetScene()->GetEntitiesInOrder().size() == 2);

	// Played again, the game starts over.
	REQUIRE(editor.PlayGame());
	CHECK(GetX(FindPlayedShip(editor)) == 0.0f);
	CHECK(editor.GetGame()->GetScene()->GetEntitiesInOrder().size() == 3);

	editor.StopGame();
	CHECK(editor.GetGame() == nullptr);
	CHECK(GetX(ship) == 0.0f);
	CHECK(fixture.GetScene().GetScene()->GetEntitiesInOrder().size() == 3);
	fixture.RunFrames(2);
	CHECK(fixture.FindItem("Stop", GamePanel::Title) == nullptr);

	// Stopping again does nothing.
	editor.StopGame();
}

TEST_CASE("Play mode is driven with its buttons and keys", "[editor][play]")
{
	EditorFixture fixture(EditorSpecification{ CreatePlayProject("Editor-Play-Buttons", "Mover")->GetProjectFile() });
	fixture.RunFrames(2);
	EditorLayer& editor = fixture.GetEditor();

	fixture.ClickItem("Play", "##MainMenuBar");
	fixture.RunFrames(2);
	REQUIRE(editor.GetGame());
	CHECK(fixture.FindItem("Stop", "##MainMenuBar"));

	fixture.ClickItem("Pause", GamePanel::Title);
	fixture.RunFrames();
	REQUIRE(editor.GetGame());
	CHECK(editor.GetGame()->IsPaused());
	const float paused = GetX(FindPlayedShip(editor));

	fixture.ClickItem("Step", GamePanel::Title);
	fixture.RunFrames();
	CHECK(GetX(FindPlayedShip(editor)) == paused + 1.0f);
	fixture.PressKey(Key::P, KeyModifiers::Command | KeyModifiers::Alt);
	CHECK(GetX(FindPlayedShip(editor)) == paused + 2.0f);

	fixture.ClickItem("Resume", GamePanel::Title);
	fixture.RunFrames();
	CHECK_FALSE(editor.GetGame()->IsPaused());
	fixture.PressKey(Key::P, KeyModifiers::Command | KeyModifiers::Shift);
	REQUIRE(editor.GetGame());
	CHECK(editor.GetGame()->IsPaused());

	fixture.ClickItem("Stop", GamePanel::Title);
	fixture.RunFrames();
	CHECK(editor.GetGame() == nullptr);

	fixture.PressKey(Key::P, KeyModifiers::Command);
	fixture.RunFrames();
	REQUIRE(editor.GetGame());
	fixture.PressKey(Key::P, KeyModifiers::Command);
	fixture.RunFrames();
	CHECK(editor.GetGame() == nullptr);
	fixture.Capture("Editor-Play-Stopped");
}

TEST_CASE("The keys are the game's while its window has the focus", "[editor][play]")
{
	EditorFixture fixture(EditorSpecification{ CreatePlayProject("Editor-Play-Keys", "Mover")->GetProjectFile() });
	fixture.RunFrames(2);
	EditorLayer& editor = fixture.GetEditor();
	editor.GetViewport().GetGizmo().SetMode(TransformGizmo::Mode::Move);

	REQUIRE(editor.PlayGame());
	fixture.RunFrames(2);
	REQUIRE(editor.GetGamePanel().HasFocus());

	// A is held through the frames of a press: the ship moves further than in the others.
	float before = GetX(FindPlayedShip(editor));
	fixture.PressKey(Key::A);
	CHECK(GetX(FindPlayedShip(editor)) > before + 2.0f);

	// The keys of the tools of the editor are not taken while the game has them.
	fixture.PressKey(Key::E);
	CHECK(editor.GetViewport().GetGizmo().GetMode() == TransformGizmo::Mode::Move);
	fixture.Capture("Editor-Play");

	// Elsewhere, the game hears nothing, and the editor has the keys.
	fixture.ClickItem("Ship", SceneHierarchyPanel::Title);
	fixture.RunFrames();
	CHECK_FALSE(editor.GetGamePanel().HasFocus());
	CHECK_FALSE(Input::IsEnabled());
	before = GetX(FindPlayedShip(editor));
	fixture.PressKey(Key::A);
	CHECK(GetX(FindPlayedShip(editor)) == before + 2.0f);
	fixture.PressKey(Key::E);
	CHECK(editor.GetViewport().GetGizmo().GetMode() == TransformGizmo::Mode::Rotate);

	editor.StopGame();
	CHECK(Input::IsEnabled());
}

TEST_CASE("A game that starts before the windows of the editor appear has the focus when they do", "[editor][play]")
{
	// The windows of the editor appear with the project: all of them in one frame with the
	// window of the game, when the game starts at once, as tools start it.
	const Ref<Project> project = CreatePlayProject("Editor-Play-At-Once", "Mover");
	EditorFixture fixture;
	EditorLayer& editor = fixture.GetEditor();
	REQUIRE(editor.OpenProject(project->GetProjectFile()));
	REQUIRE(editor.PlayGame());
	CHECK_FALSE(editor.GetGamePanel().HasFocus());
	CHECK_FALSE(editor.GetGamePanel().HasPicture());

	// Every window takes the focus as it appears. The window of the game keeps it, in front
	// of the view of the scene that shares its dock, and draws the game in the third frame.
	fixture.RunFrames(3);
	CHECK(editor.GetGamePanel().HasFocus());
	CHECK(editor.GetGamePanel().HasPicture());
	CHECK(fixture.FindItem("Stop", GamePanel::Title) != nullptr);
	CHECK(fixture.FindItem("Move", ViewportPanel::Title) == nullptr);

	// The keys are the game's: the ship moves further while A is held.
	const float before = GetX(FindPlayedShip(editor));
	fixture.PressKey(Key::A);
	CHECK(GetX(FindPlayedShip(editor)) > before + 2.0f);
	fixture.Capture("Editor-Play-At-Once");
}

TEST_CASE("A game is in front of the view of the scene whatever their dock showed last", "[editor][play]")
{
	const Ref<Project> project = CreatePlayProject("Editor-Play-Dock", "Mover");
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorLayer& editor = fixture.GetEditor();
	const GamePanel& panel = editor.GetGamePanel();

	SECTION("When the windows of the editor come back together with it")
	{
		// The dock of the view is empty while no project is open, and remembers the tab of
		// the view, which ImGui shows again when the windows come back, whatever has the
		// focus by then.
		editor.CloseProject();
		fixture.RunFrames(2);
		REQUIRE(editor.OpenProject(project->GetProjectFile()));
	}

	SECTION("When the view of the scene is closed")
	{
		// The window of the game has the dock to itself then, which remembers a tab that
		// is not there.
		fixture.ClickItem("View");
		fixture.ClickItem(ViewportPanel::Title, "View");
		fixture.RunFrames(2);
		REQUIRE(fixture.FindItem("Move", ViewportPanel::Title) == nullptr);
	}

	REQUIRE(editor.PlayGame());

	// The first frame lays the window of the game out, and every frame after it shows the
	// game there.
	fixture.RunFrames();
	CHECK_FALSE(panel.HasPicture());
	for (uint32_t frame = 2; frame <= 5; frame++)
	{
		INFO("In frame " << frame << " of the game");
		fixture.RunFrames();
		CHECK(panel.HasPicture());
		CHECK(panel.HasFocus());
		CHECK(fixture.FindItem("Stop", GamePanel::Title) != nullptr);
		CHECK(fixture.FindItem("Move", ViewportPanel::Title) == nullptr);
	}
}

TEST_CASE("The window Playing Scene shows the scene of the game, and changes nothing", "[editor][play]")
{
	EditorFixture fixture(EditorSpecification{ CreatePlayProject("Editor-Play-PlayingScene", "Spawner")->GetProjectFile() });
	fixture.RunFrames(2);
	EditorLayer& editor = fixture.GetEditor();

	// The user opens it from the menu while a game plays.
	REQUIRE(editor.PlayGame());
	fixture.RunFrames(3);
	CHECK_FALSE(editor.IsPlayingSceneShown());
	CHECK(fixture.FindItem(PlayingScenePanel::Title) == nullptr);
	fixture.ClickItem("View", "##MainMenuBar");
	fixture.ClickItem(PlayingScenePanel::Title, "View");
	fixture.RunFrames(3);
	CHECK(editor.IsPlayingSceneShown());
	REQUIRE(fixture.FindItem("Ship", PlayingScenePanel::Title));
	REQUIRE(fixture.FindItem("Spawned", PlayingScenePanel::Title));
	// The scene that is edited has no entity that a script made.
	CHECK_FALSE(fixture.GetScene().GetScene()->FindEntityByName("Spawned"));

	// A click selects an entity of the game, whose fields show and take nothing.
	Entity spawned = editor.GetGame()->GetScene()->FindEntityByName("Spawned");
	REQUIRE(spawned);
	fixture.ClickItem("Spawned", PlayingScenePanel::Title);
	fixture.RunFrames(2);
	CHECK(editor.GetPlayingScenePanel().GetSelection() == spawned.GetUUID());
	const ImGuiItem* translation = fixture.FindItem("##Translation X", PlayingScenePanel::Title);
	REQUIRE(translation);
	CHECK((translation->ItemFlags & ImGuiItemFlags_Disabled) != 0);
	fixture.ClickItem("##Translation X", PlayingScenePanel::Title);
	fixture.RunFrames(2);
	CHECK(spawned.GetComponent<TransformComponent>().Translation.x == 5.0f);
	CHECK_FALSE(fixture.GetScene().CanUndo());

	// It goes with the game, and comes back with the next one, which has the keys all the
	// same.
	editor.StopGame();
	fixture.RunFrames(2);
	CHECK(fixture.FindItem(PlayingScenePanel::Title) == nullptr);
	CHECK(editor.IsPlayingSceneShown());
	REQUIRE(editor.PlayGame());
	fixture.RunFrames(3);
	CHECK(fixture.FindItem(PlayingScenePanel::Title));
	CHECK(editor.GetGamePanel().HasFocus());
}

TEST_CASE("Play mode ends with the game, the scene and the project", "[editor][play]")
{
	SECTION("A game that quits")
	{
		EditorFixture fixture(EditorSpecification{ CreatePlayProject("Editor-Play-Quit", "Quitter")->GetProjectFile() });
		fixture.RunFrames(2);
		EditorLayer& editor = fixture.GetEditor();
		CHECK_FALSE(editor.GetGameExitCode().has_value());
		REQUIRE(editor.PlayGame());
		fixture.RunFrames();
		CHECK(editor.GetGame() == nullptr);
		CHECK(editor.GetGameExitCode() == 3);

		// The exit code is that of the last game, which one that is stopped has none of.
		REQUIRE(editor.PlayGame());
		CHECK_FALSE(editor.GetGameExitCode().has_value());
		editor.StopGame();
		CHECK_FALSE(editor.GetGameExitCode().has_value());
	}

	SECTION("Another scene")
	{
		EditorFixture fixture(EditorSpecification{ CreatePlayProject("Editor-Play-Scene", "Mover")->GetProjectFile() });
		fixture.RunFrames(2);
		REQUIRE(fixture.GetEditor().PlayGame());
		fixture.GetEditor().NewScene();
		CHECK(fixture.GetEditor().GetGame() == nullptr);
	}

	SECTION("Closing the project")
	{
		EditorFixture fixture(EditorSpecification{ CreatePlayProject("Editor-Play-Close", "Mover")->GetProjectFile() });
		fixture.RunFrames(2);
		REQUIRE(fixture.GetEditor().PlayGame());
		fixture.GetEditor().CloseProject();
		CHECK(fixture.GetEditor().GetGame() == nullptr);
		fixture.RunFrames();
	}
}

TEST_CASE("Scripts are read again once the game stops", "[editor][play]")
{
	const Ref<Project> project = CreatePlayProject("Editor-Play-Reload", "Mover");
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	fixture.RunFrames(2);
	EditorLayer& editor = fixture.GetEditor();
	fixture.ClickItem("Ship", SceneHierarchyPanel::Title);
	fixture.RunFrames(2);
	CHECK(fixture.FindItem("##speed", PropertiesPanel::Title));
	REQUIRE(editor.PlayGame());

	// The game keeps the scripts it plays with, and the editor what it read of them.
	WriteProjectFile(*project, "Scripts/Game.py", Dedent(R"py(
		from strata import Script

		class Mover(Script):
			pace: float = 10.0

			def on_update(self, timestep):
				self.entity.transform.position = (self.entity.transform.position.x + 10, 0)
	)py"));
	CHECK(editor.ReloadScripts());
	fixture.RunFrames(2);
	CHECK(GetX(FindPlayedShip(editor)) == 2.0f);
	CHECK(fixture.FindItem("##speed", PropertiesPanel::Title));

	editor.StopGame();
	fixture.RunFrames(2);
	CHECK(fixture.FindItem("##speed", PropertiesPanel::Title) == nullptr);
	CHECK(fixture.FindItem("##pace", PropertiesPanel::Title));
}

TEST_CASE("The game reads the mouse at pixels of its picture, and only clicks on it", "[editor][play]")
{
	EditorFixture fixture(EditorSpecification{ CreatePlayProject("Editor-Play-Mouse", "Pointer")->GetProjectFile() });
	fixture.RunFrames(2);
	EditorLayer& editor = fixture.GetEditor();
	REQUIRE(editor.PlayGame());
	fixture.RunFrames(2);
	const glm::vec2 corner = editor.GetGamePanel().GetViewMin();

	fixture.MoveMouse(corner + glm::vec2(10.0f, 20.0f));
	fixture.RunFrames();
	const Entity playedShip = FindPlayedShip(editor);
	const TransformComponent& pointer = playedShip.GetComponent<TransformComponent>();
	CHECK(pointer.Translation == glm::vec3(10.0f, 20.0f, 0.0f));
	fixture.Click(corner + glm::vec2(30.0f, 40.0f));
	CHECK(pointer.Translation == glm::vec3(30.0f, 40.0f, 0.0f));
	CHECK(pointer.Scale.x == 2.0f);

	// The click that gives another window the focus is not the game's.
	fixture.ClickItem("Ship", SceneHierarchyPanel::Title);
	fixture.RunFrames();
	CHECK_FALSE(Input::IsEnabled());
	CHECK(pointer.Scale.x == 2.0f);

	// The editor reads the mouse at pixels of the window again once the game stops.
	editor.StopGame();
	fixture.MoveMouse(glm::vec2(50.0f, 60.0f));
	CHECK(Input::GetMousePosition() == glm::vec2(50.0f, 60.0f));
}

TEST_CASE("The game finds the point of its world under the mouse", "[editor][play]")
{
	EditorFixture fixture(EditorSpecification{ CreatePlayProject("Editor-Play-Aim", "Aimer")->GetProjectFile() });
	fixture.RunFrames(2);
	EditorLayer& editor = fixture.GetEditor();

	// A camera that shows eight units of height from (5, 3), turned a quarter to the left.
	const Entity camera = fixture.GetScene().GetScene()->CreateEntity("Camera");
	camera.AddComponent<CameraComponent>().Camera.SetOrthographicSize(8.0f);
	TransformComponent& cameraTransform = camera.GetComponent<TransformComponent>();
	cameraTransform.Translation = { 5.0f, 3.0f, 0.0f };
	cameraTransform.Rotation = glm::radians(90.0f);
	REQUIRE(editor.PlayGame());
	fixture.RunFrames(2);

	// The picture of the game is as large as its window, and the camera takes on its shape.
	const GamePanel& panel = editor.GetGamePanel();
	REQUIRE(panel.GetFramebuffer());
	const glm::vec2 corner = panel.GetViewMin();
	const glm::vec2 size((float)panel.GetFramebuffer()->GetWidth(), (float)panel.GetFramebuffer()->GetHeight());
	REQUIRE(size.y > 0.0f);

	// Over the middle of the picture, the aimer goes where the camera is.
	fixture.MoveMouse(corner + size * 0.5f);
	fixture.RunFrames();
	const Entity aimer = FindPlayedShip(editor);
	const TransformComponent& transform = aimer.GetComponent<TransformComponent>();
	CHECK(transform.Translation.x == Catch::Approx(5.0f).margin(1e-3));
	CHECK(transform.Translation.y == Catch::Approx(3.0f).margin(1e-3));

	// A quarter of the height of the picture to the right is two units up the world, as the
	// camera is turned.
	fixture.MoveMouse(corner + size * 0.5f + glm::vec2(size.y * 0.25f, 0.0f));
	fixture.RunFrames();
	CHECK(transform.Translation.x == Catch::Approx(5.0f).margin(1e-3));
	CHECK(transform.Translation.y == Catch::Approx(5.0f).margin(1e-3));
}

TEST_CASE("The game hides the cursor of the editor only over its picture", "[editor][play]")
{
	EditorFixture fixture(EditorSpecification{ CreatePlayProject("Editor-Play-Hidden", "Hider")->GetProjectFile() });
	fixture.RunFrames(2);
	EditorLayer& editor = fixture.GetEditor();
	CHECK(editor.GetGamePanel().GetCursorMode() == CursorMode::Normal);
	REQUIRE(editor.PlayGame());
	fixture.RunFrames(2);
	REQUIRE(editor.GetGamePanel().HasFocus());
	const GamePanel& panel = editor.GetGamePanel();

	fixture.MoveMouse(panel.GetViewMin() + glm::vec2(10.0f, 20.0f));
	fixture.RunFrames();
	CHECK(panel.GetCursorMode() == CursorMode::Hidden);
	fixture.MoveMouse(panel.GetViewMin() - glm::vec2(5.0f, 5.0f));
	fixture.RunFrames();
	CHECK(panel.GetCursorMode() == CursorMode::Normal);
	fixture.MoveMouse(panel.GetViewMin() + glm::vec2(10.0f, 20.0f));
	fixture.RunFrames();
	CHECK(panel.GetCursorMode() == CursorMode::Hidden);

	// Nor while another window has the focus, the game is paused or tools give it input.
	fixture.ClickItem("Ship", SceneHierarchyPanel::Title);
	fixture.MoveMouse(panel.GetViewMin() + glm::vec2(10.0f, 20.0f));
	fixture.RunFrames();
	CHECK_FALSE(panel.HasFocus());
	CHECK(panel.GetCursorMode() == CursorMode::Normal);
	fixture.Click(panel.GetViewMin() + glm::vec2(10.0f, 20.0f));
	fixture.RunFrames();
	REQUIRE(panel.HasFocus());
	CHECK(panel.GetCursorMode() == CursorMode::Hidden);
	editor.SetGamePaused(true);
	fixture.RunFrames();
	CHECK(panel.GetCursorMode() == CursorMode::Normal);
	editor.SetGamePaused(false);
	fixture.RunFrames();
	CHECK(panel.GetCursorMode() == CursorMode::Hidden);
	editor.GetGamePanel().SetToolInput(true);
	fixture.RunFrames();
	CHECK(panel.GetCursorMode() == CursorMode::Normal);
	editor.GetGamePanel().SetToolInput(false);

	editor.StopGame();
	fixture.RunFrames();
	CHECK(panel.GetCursorMode() == CursorMode::Normal);
}

TEST_CASE("The game locks the cursor of the editor until Escape, and again from a click", "[editor][play]")
{
	EditorFixture fixture(EditorSpecification{ CreatePlayProject("Editor-Play-Locked", "Locker")->GetProjectFile() });
	fixture.RunFrames(2);
	EditorLayer& editor = fixture.GetEditor();
	REQUIRE(editor.PlayGame());
	fixture.RunFrames(2);
	REQUIRE(editor.GetGamePanel().HasFocus());
	const GamePanel& panel = editor.GetGamePanel();
	const Entity playedShip = FindPlayedShip(editor);
	const TransformComponent& ship = playedShip.GetComponent<TransformComponent>();
	CHECK(panel.GetCursorMode() == CursorMode::Locked);

	// A locked cursor is nowhere: the game hears a click wherever the mouse would be.
	fixture.Click(panel.GetViewMin() - glm::vec2(5.0f, 5.0f));
	CHECK(ship.Scale.x == 2.0f);
	CHECK(panel.HasFocus());
	CHECK(panel.GetCursorMode() == CursorMode::Locked);

	// Escape gives it back, and the game hears clicks on its picture alone again.
	fixture.PressKey(Key::Escape);
	CHECK(panel.GetCursorMode() == CursorMode::Normal);
	fixture.Click(panel.GetViewMin() + glm::vec2(10.0f, 20.0f));
	CHECK(ship.Scale.x == 3.0f);
	CHECK(panel.GetCursorMode() == CursorMode::Locked);

	// The click that locks the cursor leaves the window the focus, and the cursor locked.
	fixture.RunFrames(3);
	CHECK(panel.HasFocus());
	CHECK(panel.GetCursorMode() == CursorMode::Locked);

	editor.StopGame();
	fixture.RunFrames();
	CHECK(panel.GetCursorMode() == CursorMode::Normal);
}

TEST_CASE("Tools give the game input whatever has the focus", "[editor][play]")
{
	EditorFixture fixture(EditorSpecification{ CreatePlayProject("Editor-Play-ToolInput", "Pointer")->GetProjectFile() });
	fixture.RunFrames(2);
	EditorLayer& editor = fixture.GetEditor();
	GamePanel& panel = editor.GetGamePanel();
	REQUIRE(editor.PlayGame());
	fixture.RunFrames(2);
	fixture.ClickItem("Ship", SceneHierarchyPanel::Title);
	fixture.RunFrames();
	REQUIRE_FALSE(panel.HasFocus());

	// What tools give the game comes at pixels of its picture.
	panel.SetToolInput(true);
	MouseMovedEvent move(10.0f, 20.0f);
	Input::OnEvent(move);
	MouseButtonPressedEvent press(Mouse::ButtonLeft);
	Input::OnEvent(press);
	fixture.RunFrames();
	const Entity playedShip = FindPlayedShip(editor);
	const TransformComponent& pointer = playedShip.GetComponent<TransformComponent>();
	CHECK(pointer.Translation == glm::vec3(10.0f, 20.0f, 0.0f));
	CHECK(pointer.Scale.x == 2.0f);
	MouseButtonReleasedEvent release(Mouse::ButtonLeft);
	Input::OnEvent(release);

	// A paused game hears nothing still.
	editor.SetGamePaused(true);
	fixture.RunFrames();
	CHECK_FALSE(Input::IsEnabled());
	editor.SetGamePaused(false);
	fixture.RunFrames();
	CHECK(Input::IsEnabled());

	// Without it, the focus counts again, and the mouse stays where the game found it, at
	// pixels of the window counted from the corner of the picture.
	const glm::vec2 corner = panel.GetViewMin();
	panel.SetToolInput(false);
	CHECK(Input::GetMousePosition() == (corner + glm::vec2(10.0f, 20.0f)) - corner);
	fixture.RunFrames();
	CHECK_FALSE(Input::IsEnabled());
	CHECK(Input::GetMousePosition() == (corner + glm::vec2(10.0f, 20.0f)) - corner);

	// The tools find the mouse of the window where the game found it too.
	fixture.MoveMouse(corner + glm::vec2(30.0f, 40.0f));
	panel.SetToolInput(true);
	CHECK(Input::GetMousePosition() == (corner + glm::vec2(30.0f, 40.0f)) - corner);

	// The game turns it off when it stops, and the mouse is that of the window again.
	editor.StopGame();
	CHECK_FALSE(panel.HasToolInput());
	CHECK(Input::IsEnabled());
	CHECK(Input::GetMousePosition() == ((corner + glm::vec2(30.0f, 40.0f)) - corner) + corner);
}

TEST_CASE("A game that cannot start leaves the input to the editor", "[editor][play]")
{
	EditorFixture fixture(EditorSpecification{ CreatePlayProject("Editor-Play-NoStart", "Pointer")->GetProjectFile() });
	fixture.RunFrames(2);
	EditorLayer& editor = fixture.GetEditor();

	// A game before showed its picture away from the corner of the window, where the next
	// one would read the mouse from.
	REQUIRE(editor.PlayGame());
	fixture.RunFrames(2);
	const glm::vec2 corner = editor.GetGamePanel().GetViewMin();
	REQUIRE(corner != glm::vec2(0.0f));
	editor.StopGame();
	fixture.MoveMouse(corner + glm::vec2(10.0f, 20.0f));

	// Every physics world that there can be is taken, and the scene of a game needs one.
	Scene other;
	std::vector<Scope<PhysicsWorld2D>> worlds;
	for (uint32_t index = 0; index < PhysicsWorld2D::MaxWorlds; index++)
	{
		worlds.push_back(PhysicsWorld2D::Create(other));
		REQUIRE(worlds.back());
	}
	fixture.ExpectErrors(1);
	CHECK_FALSE(editor.PlayGame());
	CHECK(editor.GetGame() == nullptr);

	// The editor reads the mouse at pixels of the window, and hears all of the input.
	CHECK(Input::GetMousePosition() == corner + glm::vec2(10.0f, 20.0f));
	CHECK(Input::IsEnabled());
	CHECK_FALSE(Input::IsHeldInputHeard());
	CHECK_FALSE(editor.GetGamePanel().HasToolInput());
	fixture.RunFrames(2);
	CHECK(fixture.FindItem("Step", GamePanel::Title) == nullptr);
	CHECK(Input::GetMousePosition() == corner + glm::vec2(10.0f, 20.0f));

	// Once a world is free, the game starts.
	worlds.pop_back();
	CHECK(editor.PlayGame());
}

TEST_CASE("A game that ends while it takes a step stops", "[editor][play]")
{
	EditorFixture fixture(EditorSpecification{ CreatePlayProject("Editor-Play-Step", "LateQuitter")->GetProjectFile() });
	fixture.RunFrames(2);
	EditorLayer& editor = fixture.GetEditor();
	REQUIRE(editor.PlayGame());
	editor.SetGamePaused(true);
	fixture.RunFrames(2);
	REQUIRE(editor.GetGame());

	fixture.ClickItem("Step", GamePanel::Title);
	fixture.RunFrames(2);
	CHECK(editor.GetGame() == nullptr);
	CHECK(Input::IsEnabled());
	CHECK(fixture.FindItem("Step", GamePanel::Title) == nullptr);
}

TEST_CASE("Play mode is used with a game that plays", "[editor][play]")
{
	EditorFixture fixture(EditorSpecification{ CreatePlayProject("Editor-Play-Misuse", "Mover")->GetProjectFile() });
	fixture.RunFrames(2);
	EditorLayer& editor = fixture.GetEditor();
	fixture.ExpectErrors(3);
	CHECK_THROWS_AS(editor.SetGamePaused(true), AssertionException);
	CHECK_THROWS_AS(editor.StepGame(), AssertionException);

	REQUIRE(editor.PlayGame());
	CHECK_THROWS_AS(editor.StepGame(), AssertionException);
	editor.StopGame();

	editor.CloseProject();
	fixture.ExpectErrors(1);
	CHECK_THROWS_AS(editor.PlayGame(), AssertionException);
}
