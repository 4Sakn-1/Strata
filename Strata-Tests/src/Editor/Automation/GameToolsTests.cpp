#include "Editor/Automation/AutomationTestUtils.h"
#include "Editor/EditorTestUtils.h"
#include "Game/GameTestUtils.h"
#include "Scripting/ScriptTestUtils.h"
#include "TestUtils.h"

#include <Editor/Automation/EditorAutomation.h>
#include <Editor/Automation/GameTools.h>
#include <Editor/EditorLayer.h>
#include <Editor/EditorScene.h>
#include <Editor/GamePanel.h>

#include <Strata/Core/Application.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Input.h>
#include <Strata/Events/ApplicationEvent.h>
#include <Strata/Game/Game.h>
#include <Strata/Physics/PhysicsWorld2D.h>
#include <Strata/ImGui/ImGuiLayer.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// The walker moves a unit to the right in every update, and another one in every update
	// in which A is held, and stands as high as the update was long. The pointer goes where
	// the mouse is, grows a unit wider for every click of the right button and as much
	// taller as the wheel turned in the update, and is named after what was typed. The
	// quitter ends the game in its third update. The listener goes where the mouse is and is
	// named after how many updates it had and whether it heard Space in the last of them, or
	// when it was made. The releaser goes where the mouse is and is named after how many
	// times it heard Space and the A of the first gamepad go up. The gamepadder goes across
	// by as much as the left stick of the second gamepad in every update and as far up as
	// its right trigger, and is named after whether that gamepad is connected, how often its
	// A went down and up and in how many updates A and Up were held down on it.
	constexpr std::string_view c_Script = R"py(
		import strata
		from strata import GamepadAxis, GamepadButton, Input, Key, MouseButton, Script

		class Walker(Script):
			def on_update(self, timestep):
				transform = self.entity.transform
				step = 2 if Input.is_key_pressed(Key.A) else 1
				transform.position = (transform.position.x + step, timestep)

		class Pointer(Script):
			def on_create(self):
				self.clicks = 0
				self.typed = ""

			def on_update(self, timestep):
				if Input.is_mouse_button_just_pressed(MouseButton.RIGHT):
					self.clicks += 1
				self.typed += Input.typed_text()
				mouse = Input.mouse_position()
				self.entity.transform.position = (mouse.x, mouse.y)
				self.entity.transform.scale = (1 + self.clicks, 1 + Input.mouse_scroll().y)
				if self.typed:
					self.entity.name = self.typed

		class Listener(Script):
			def on_create(self):
				self.updates = 0
				self.listen()

			def on_update(self, timestep):
				self.updates += 1
				self.listen()

			def listen(self):
				heard = Input.is_key_pressed(Key.SPACE) or Input.is_key_just_released(Key.SPACE)
				mouse = Input.mouse_position()
				self.entity.transform.position = (mouse.x, mouse.y)
				self.entity.name = f"{self.updates} {'heard' if heard else 'quiet'}"

		class Releaser(Script):
			def on_create(self):
				self.releases = 0
				self.gamepad_releases = 0

			def on_update(self, timestep):
				if Input.is_key_just_released(Key.SPACE):
					self.releases += 1
				if Input.is_gamepad_button_just_released(GamepadButton.A):
					self.gamepad_releases += 1
				mouse = Input.mouse_position()
				self.entity.transform.position = (mouse.x, mouse.y)
				self.entity.name = f"{self.releases} {self.gamepad_releases} released"

		class Gamepadder(Script):
			def on_create(self):
				self.presses = 0
				self.releases = 0
				self.held = 0

			def on_update(self, timestep):
				if Input.is_gamepad_button_just_pressed(GamepadButton.A, 1):
					self.presses += 1
				if Input.is_gamepad_button_just_released(GamepadButton.A, 1):
					self.releases += 1
				if Input.is_gamepad_button_pressed(GamepadButton.A, 1) and Input.is_gamepad_button_pressed(GamepadButton.DPAD_UP, 1):
					self.held += 1
				connected = "connected" if Input.is_gamepad_connected(1) else "none"
				self.entity.name = f"{connected} {self.presses} {self.releases} {self.held}|{Input.gamepad_name(1)}"
				transform = self.entity.transform
				transform.position = (transform.position.x + Input.gamepad_axis(GamepadAxis.LEFT_X, 1), Input.gamepad_axis(GamepadAxis.RIGHT_TRIGGER, 1))

		class Locker(Script):
			def on_create(self):
				strata.set_cursor_mode(strata.CursorMode.LOCKED)

		class Quitter(Script):
			def on_create(self):
				self.updates = 0

			def on_update(self, timestep):
				self.updates += 1
				if self.updates == 3:
					strata.quit(5)
	)py";

	// What capture_game says of a game that the last frame did not draw.
	constexpr std::string_view c_NotDrawn = "The last frame did not draw the game. The window Game draws it from the third frame after play_game at the "
		"latest: run_frames runs them. After those it does not while another tab is in front of it: click_ui_item on the tab 'Game' brings that window "
		"to the front. Nor does a window that is collapsed: capture_editor shows the editor as it is.";

	// A project whose game starts with a scene of one entity, "Ship", whose script has the
	// class @p className.
	Ref<Project> CreateGameProject(const std::string& directory, std::string_view className)
	{
		const Ref<Project> project = CreateTestProject(directory);
		WriteProjectFile(*project, "Scripts/Game.py", Dedent(c_Script));
		WriteProjectFile(*project, "Scenes/Main.stscene", SerializeScriptedScene("Ship", "Scripts/Game.py", className));
		project->GetSpecification().StartScene = "Scenes/Main.stscene";
		REQUIRE(project->Save());
		return project;
	}

	// What get_entities gives back of @p entity of the scene that is edited, as it is in the
	// game that plays.
	Json GetPlayed(AutomationFixture& fixture, Entity entity)
	{
		Json arguments;
		arguments["ids"] = Json::array({ JsonUtils::FromUUID(entity.GetUUID()) });
		arguments["game"] = true;
		return fixture.CallForJson("get_entities", arguments).at("entities").at(0);
	}

	glm::vec3 GetPlayedTranslation(AutomationFixture& fixture, Entity entity)
	{
		const Json played = GetPlayed(fixture, entity);
		const Json& translation = played.at("components").at("Transform").at("Translation");
		return { translation.at(0).get<float>(), translation.at(1).get<float>(), translation.at(2).get<float>() };
	}

	Json DescribeGame(const std::string& json)
	{
		return ParseJson(json);
	}

}

TEST_CASE("Agents play the game and move it on frame by frame", "[editor][automation][game]")
{
	const Ref<Project> project = CreateGameProject("Automation-Game-Play", "Walker");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorLayer& editor = fixture.GetEditor();
	const Entity ship = fixture.FindEntity("Ship");

	// Changes that are not saved are played too: a camera that sees the game in blue.
	fixture.GetScene().GetScene()->CreateEntity("Camera").AddComponent<CameraComponent>().BackgroundColor = { 0.0f, 0.0f, 1.0f, 1.0f };

	// Before any game plays.
	const Json stopped = DescribeGame(R"json({ "playing": false, "paused": false, "waits_for_tools": false, "picture": null, "exit_code": null })json");
	CHECK(fixture.CallForJson("get_editor_state").at("game") == stopped);
	CHECK(fixture.CallForError("capture_game") == "No game plays: play_game starts one.");
	CHECK(fixture.CallForError("pause_game", ParseJson(R"json({ "paused": true })json")) == "No game plays: play_game starts one.");
	CHECK(fixture.CallForError("step_game") == "No game plays: play_game starts one.");
	CHECK(fixture.CallForError("stop_game") == "No game plays: play_game starts one.");
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "keys": [ "A" ] })json")) == "No game plays to hear the input: play_game starts one.");
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "text": "a" })json")) == "No game plays to hear the input: play_game starts one.");
	CHECK(fixture.CallForError("list_entities", ParseJson(R"json({ "game": true })json")) == "No game plays to read the entities of: play_game starts one.");

	// The frames of the editor run without a game too, and so do those of calls whose input
	// is empty, which gives a game nothing.
	Application& application = fixture.GetApplication();
	uint64_t frameCount = application.GetFrameCount();
	Json result = fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 2 })json"));
	CHECK(result.at("frames") == 2);
	CHECK(result.at("game") == stopped);
	CHECK(application.GetFrameCount() == frameCount + 2);
	result = fixture.CallForJson("run_frames", ParseJson(R"json({ "keys": [], "mouse_buttons": [], "scroll": [0, 0], "text": "" })json"));
	CHECK(result.at("frames") == 1);
	CHECK(application.GetFrameCount() == frameCount + 3);

	// The game starts, and is drawn by the frames that follow.
	result = fixture.CallForJson("play_game");
	CHECK(result.at("game") == DescribeGame(R"json({ "playing": true, "paused": false, "waits_for_tools": false, "picture": null, "exit_code": null })json"));
	REQUIRE(editor.GetGame());
	CHECK(fixture.CallForError("capture_game") == c_NotDrawn);
	frameCount = application.GetFrameCount();
	result = fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 3 })json"));
	CHECK(result.at("frames") == 3);
	CHECK(application.GetFrameCount() == frameCount + 3);
	CHECK(GetPlayedTranslation(fixture, ship).x == 3.0f);
	CHECK(ship.GetComponent<TransformComponent>().Translation.x == 0.0f);

	// Frames are 1/60 second long unless the call says otherwise.
	CHECK_THAT(GetPlayedTranslation(fixture, ship).y, Catch::Matchers::WithinAbs(1.0 / 60.0, 1e-6));
	fixture.CallForJson("run_frames", ParseJson(R"json({ "frame_time": 0.125 })json"));
	CHECK(GetPlayedTranslation(fixture, ship) == glm::vec3(4.0f, 0.125f, 0.0f));

	// The picture is that of the window Game, as the last frame drew it.
	const Ref<Framebuffer>& framebuffer = editor.GetGamePanel().GetFramebuffer();
	REQUIRE(framebuffer);
	const Json described = fixture.CallForJson("get_editor_state").at("game");
	CHECK(described.at("playing") == true);
	CHECK(described.at("picture") == Json::array({ framebuffer->GetWidth(), framebuffer->GetHeight() }));
	const ToolResult captured = fixture.Call("capture_game");
	REQUIRE_FALSE(captured.IsError);
	REQUIRE(captured.Texts.size() == 1);
	REQUIRE(captured.Images.size() == 1);
	CHECK(ParseJson(captured.Texts[0]).at("game") == described);
	CHECK(captured.Images[0].MimeType == "image/png");
	const Image picture = Image::Decode(captured.Images[0].Bytes, "capture_game");
	REQUIRE(picture);
	CHECK(picture.GetWidth() == framebuffer->GetWidth());
	CHECK(picture.GetHeight() == framebuffer->GetHeight());
	CHECK(glm::ivec4(picture.GetPixel(picture.GetWidth() / 2, picture.GetHeight() / 2)) == glm::ivec4(0, 0, 255, 255));

	// Keys are held from the first frame to the last, and let go after it.
	result = fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 2, "keys": [ "A", "LEFT_CONTROL" ] })json"));
	CHECK(result.at("frames") == 2);
	CHECK(GetPlayedTranslation(fixture, ship).x == 8.0f);
	fixture.CallForJson("run_frames", ParseJson(R"json({ "keys": [ "D" ] })json"));
	CHECK(GetPlayedTranslation(fixture, ship).x == 9.0f);

	// Paused, the game stands still and hears no input, and steps.
	result = fixture.CallForJson("pause_game", ParseJson(R"json({ "paused": true })json"));
	CHECK(result.at("game").at("paused") == true);
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "keys": [ "A" ] })json")) == "The game is paused and hears no input: pause_game with 'paused' false has it go on.");
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "scroll": [0, 1] })json")) == "The game is paused and hears no input: pause_game with 'paused' false has it go on.");
	CHECK(fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 2 })json")).at("frames") == 2);
	CHECK(fixture.CallForJson("run_frames", ParseJson(R"json({ "keys": [], "text": "" })json")).at("frames") == 1);
	CHECK(GetPlayedTranslation(fixture, ship).x == 9.0f);
	frameCount = application.GetFrameCount();
	result = fixture.CallForJson("step_game", ParseJson(R"json({ "steps": 3, "step_time": 0.25 })json"));
	CHECK(result.at("steps") == 3);
	CHECK(result.at("game").at("paused") == true);
	CHECK(application.GetFrameCount() == frameCount + 3);
	CHECK(GetPlayedTranslation(fixture, ship) == glm::vec3(12.0f, 0.25f, 0.0f));
	CHECK(fixture.CallForJson("step_game").at("steps") == 1);
	CHECK(GetPlayedTranslation(fixture, ship).x == 13.0f);
	CHECK_THAT(GetPlayedTranslation(fixture, ship).y, Catch::Matchers::WithinAbs(1.0 / 60.0, 1e-6));

	// Going on, it hears input again, and takes no steps.
	result = fixture.CallForJson("pause_game", ParseJson(R"json({ "paused": false })json"));
	CHECK(result.at("game").at("paused") == false);
	CHECK(fixture.CallForError("step_game") == "The game is not paused: pause_game pauses it, and run_frames moves on a game that plays.");
	fixture.CallForJson("run_frames", ParseJson(R"json({ "keys": [ "A" ] })json"));
	CHECK(GetPlayedTranslation(fixture, ship).x == 15.0f);

	// Stopped, the scene is as it was, and no exit code is left.
	result = fixture.CallForJson("stop_game");
	CHECK(result.at("game") == stopped);
	CHECK(editor.GetGame() == nullptr);
	CHECK(ship.GetComponent<TransformComponent>().Translation.x == 0.0f);
	CHECK_FALSE(fixture.GetScene().CanUndo());

	// A game starts paused when it is asked to, and one that plays starts over.
	result = fixture.CallForJson("play_game", ParseJson(R"json({ "paused": true })json"));
	CHECK(result.at("game").at("paused") == true);
	fixture.CallForJson("step_game", ParseJson(R"json({ "steps": 2 })json"));
	CHECK(GetPlayedTranslation(fixture, ship).x == 2.0f);
	result = fixture.CallForJson("play_game");
	CHECK(result.at("game").at("paused") == false);
	fixture.CallForJson("run_frames");
	CHECK(GetPlayedTranslation(fixture, ship).x == 1.0f);

	// A game that the user starts while the frames run plays those that are left.
	fixture.CallForJson("stop_game");
	application.SubmitToMainThread([&editor]
	{
		editor.PlayGame();
	});
	result = fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 3 })json"));
	CHECK(result.at("frames") == 3);
	CHECK(result.at("game").at("playing") == true);
	CHECK(GetPlayedTranslation(fixture, ship).x == 3.0f);
}

TEST_CASE("Games that wait for the tools of agents move on only in the frames of their calls", "[editor][automation][game]")
{
	const Ref<Project> project = CreateGameProject("Automation-Game-Wait", "Walker");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorLayer& editor = fixture.GetEditor();
	Application& application = fixture.GetApplication();
	const Entity ship = fixture.FindEntity("Ship");

	Json result = fixture.CallForJson("play_game", ParseJson(R"json({ "wait_for_tools": true })json"));
	CHECK(result.at("game") == DescribeGame(R"json({ "playing": true, "paused": false, "waits_for_tools": true, "picture": null, "exit_code": null })json"));
	REQUIRE(editor.GetGame());
	CHECK(editor.DoesGameWaitForTools());
	CHECK(editor.GetGame()->IsHeld());

	// The frames of the editor between the calls draw the game, which stands still.
	for (int frame = 0; frame < 3; frame++)
		application.RunFrame(Timestep(1.0f / 60.0f));
	CHECK(editor.GetGamePanel().HasPicture());
	CHECK(GetPlayedTranslation(fixture, ship).x == 0.0f);

	// The frames of the tools move it on, with their input.
	result = fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 2, "keys": [ "A" ] })json"));
	CHECK(result.at("frames") == 2);
	CHECK(result.at("game").at("waits_for_tools") == true);
	CHECK(GetPlayedTranslation(fixture, ship).x == 4.0f);
	CHECK(editor.GetGame()->IsHeld());
	application.RunFrame(Timestep(1.0f / 60.0f));
	CHECK(GetPlayedTranslation(fixture, ship).x == 4.0f);
	CHECK(fixture.CallForJson("get_editor_state").at("game").at("waits_for_tools") == true);

	// Paused, it steps through the tools, and not through the button of the user, which is
	// disabled meanwhile.
	fixture.CallForJson("pause_game", ParseJson(R"json({ "paused": true })json"));
	CHECK(fixture.CallForJson("step_game", ParseJson(R"json({ "steps": 2 })json")).at("steps") == 2);
	CHECK(GetPlayedTranslation(fixture, ship).x == 6.0f);
	CHECK_THAT(fixture.CallForError("click_ui_item", ParseJson(R"json({ "item": "Step", "window": "Game" })json")), Catch::Matchers::ContainsSubstring("disabled"));
	fixture.CallForJson("pause_game", ParseJson(R"json({ "paused": false })json"));

	// The user lets it play on by itself with the button of the window Game, whose frames,
	// those of the click included, move it on as they did before.
	const float beforeClick = GetPlayedTranslation(fixture, ship).x;
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Waits for Agent", "window": "Game" })json"));
	CHECK_FALSE(editor.DoesGameWaitForTools());
	CHECK_FALSE(editor.GetGame()->IsHeld());
	const float afterClick = GetPlayedTranslation(fixture, ship).x;
	CHECK(afterClick > beforeClick);
	application.RunFrame(Timestep(1.0f / 60.0f));
	CHECK(GetPlayedTranslation(fixture, ship).x == afterClick + 1.0f);
	CHECK(fixture.CallForJson("get_editor_state").at("game").at("waits_for_tools") == false);

	// A game that starts again plays by itself unless it is asked to wait.
	fixture.CallForJson("play_game", ParseJson(R"json({ "wait_for_tools": true })json"));
	CHECK(editor.DoesGameWaitForTools());
	fixture.CallForJson("play_game");
	CHECK_FALSE(editor.DoesGameWaitForTools());
	CHECK_FALSE(editor.GetGame()->IsHeld());

	// A game stops waiting when it stops, also when it waits and the user starts another.
	fixture.CallForJson("play_game", ParseJson(R"json({ "wait_for_tools": true })json"));
	fixture.CallForJson("stop_game");
	CHECK_FALSE(editor.DoesGameWaitForTools());
	CHECK(fixture.CallForJson("get_editor_state").at("game").at("waits_for_tools") == false);
	fixture.CallForJson("play_game", ParseJson(R"json({ "wait_for_tools": true })json"));
	REQUIRE(editor.PlayGame());
	CHECK_FALSE(editor.DoesGameWaitForTools());
	CHECK_FALSE(editor.GetGame()->IsHeld());

	SECTION("The editor is told of calls one at a time, and of waiting while a game plays")
	{
		editor.StopGame();
		fixture.ExpectErrors(3);
		const ScopedErrorCounter misuse;
		CHECK_THROWS_AS(editor.SetGameWaitsForTools(true), AssertionException);
		CHECK_THROWS_AS(editor.EndToolCall(), AssertionException);
		editor.BeginToolCall();
		CHECK_THROWS_AS(editor.BeginToolCall(), AssertionException);
		editor.EndToolCall();
		CHECK(misuse.GetErrorCount() == 3);
	}
}

TEST_CASE("Agents give the game the mouse, its wheels and text", "[editor][automation][game]")
{
	const Ref<Project> project = CreateGameProject("Automation-Game-Pointer", "Pointer");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	const Entity ship = fixture.FindEntity("Ship");
	fixture.CallForJson("play_game");

	// Everything comes in the first frame, at pixels of the picture of the game.
	Json result = fixture.CallForJson("run_frames", ParseJson(R"json({ "mouse_position": [10, 20], "mouse_buttons": [ "RIGHT" ], "scroll": [0, 2], "text": "Hé!" })json"));
	CHECK(result.at("frames") == 1);
	Json played = GetPlayed(fixture, ship);
	CHECK(played.at("name") == "Hé!");
	CHECK(played.at("components").at("Transform").at("Translation") == ParseJson("[10, 20, 0]"));
	CHECK(played.at("components").at("Transform").at("Scale") == ParseJson("[2, 3]"));

	// The button goes up after the frames, so that the next press clicks again; the mouse
	// stays where it went, and the wheels turn once.
	result = fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 3, "mouse_buttons": [ "RIGHT" ], "scroll": [0, 1] })json"));
	CHECK(result.at("frames") == 3);
	played = GetPlayed(fixture, ship);
	CHECK(played.at("name") == "Hé!");
	CHECK(played.at("components").at("Transform").at("Translation") == ParseJson("[10, 20, 0]"));
	CHECK(played.at("components").at("Transform").at("Scale") == ParseJson("[3, 1]"));

	// Frames without input leave the mouse where it is, whatever has the focus.
	fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 2 })json"));
	played = GetPlayed(fixture, ship);
	CHECK(played.at("components").at("Transform").at("Translation") == ParseJson("[10, 20, 0]"));
	CHECK(played.at("components").at("Transform").at("Scale") == ParseJson("[3, 1]"));

	// The mouse of the tools is that of the window, counted from the corner of the picture
	// of the game: where a tool puts it, the game finds it while its window has the focus,
	// which a click on its tab gives it, and the other way around.
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Game" })json"));
	const glm::vec2 corner = fixture.GetEditor().GetGamePanel().GetViewMin();
	fixture.CallForJson("run_frames", ParseJson(R"json({ "mouse_position": [30, 40] })json"));
	fixture.CallForJson("send_ui_input", ParseJson(R"json({ "actions": [ { "wait": 1 } ] })json"));
	CHECK(GetPlayedTranslation(fixture, ship) == glm::vec3((corner + glm::vec2(30.0f, 40.0f)) - corner, 0.0f));
	Json move;
	move["actions"] = Json::array({ { { "move", Json::array({ corner.x + 50.0f, corner.y + 60.0f }) } } });
	fixture.CallForJson("send_ui_input", move);
	fixture.CallForJson("run_frames");
	CHECK(GetPlayedTranslation(fixture, ship) == glm::vec3((corner + glm::vec2(50.0f, 60.0f)) - corner, 0.0f));

	// Names of keys are those of strata.Key, spelled as they are.
	const uint64_t frameCount = fixture.GetApplication().GetFrameCount();
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "keys": [ "A", "a" ] })json"))
		== "'keys[1]' is 'a', which names no key: keys have the names of strata.Key, such as 'A', 'SPACE', 'LEFT' or 'LEFT_CONTROL'.");
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "mouse_buttons": [ "Left" ] })json")).starts_with("The arguments do not fit the tool 'run_frames': 'mouse_buttons[0]' "));
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "mouse_position": [1e300, 0] })json")) == "'mouse_position' holds a number that is too large.");
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "scroll": [0, -1e300] })json")) == "'scroll' holds a number that is too large.");
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "frames": 3601 })json")) == "The arguments do not fit the tool 'run_frames': 'frames' can be at most 3600.");
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "frame_time": 0.5 })json")) == "The arguments do not fit the tool 'run_frames': 'frame_time' can be at most 0.25.");
	CHECK(fixture.CallForError("step_game", ParseJson(R"json({ "steps": 0 })json")) == "The arguments do not fit the tool 'step_game': 'steps' has to be at least 1.");
	static_assert(GameTools::MaxFrames == 3600);
	static_assert(Application::MaxFrameTime == 0.25f);

	// Input that is refused runs no frame and moves nothing on.
	CHECK(fixture.GetApplication().GetFrameCount() == frameCount);
	CHECK(GetPlayed(fixture, ship).at("components").at("Transform").at("Scale") == ParseJson("[3, 1]"));
}

TEST_CASE("Agents give the game gamepads", "[editor][automation][game]")
{
	const Ref<Project> project = CreateGameProject("Automation-Game-Gamepad", "Gamepadder");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	const Entity ship = fixture.FindEntity("Ship");
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "gamepads": [ {} ] })json")) == "No game plays to hear the input: play_game starts one.");
	CHECK(fixture.CallForJson("run_frames", ParseJson(R"json({ "gamepads": [] })json")).at("frames") == 1);
	fixture.CallForJson("play_game");

	// A gamepad is connected from the first frame to the last, with its buttons held down,
	// the axes that are given where they are and the others at rest.
	// A stick pushed to its rim reports it whole, past the dead zone.
	Json result = fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 2, "gamepads": [ { "gamepad": 1, "buttons": [ "A", "DPAD_UP" ], "axes": { "LEFT_X": -1 } } ] })json"));
	CHECK(result.at("frames") == 2);
	Json played = GetPlayed(fixture, ship);
	CHECK(played.at("name") == "connected 1 0 2|Gamepad of a tool");
	CHECK(played.at("components").at("Transform").at("Translation") == ParseJson("[-2, -1, 0]"));

	// It is let go after the last frame, which the next frame tells, and is connected again
	// while a call gives it, holding nothing down, under the name that the call gives it.
	fixture.CallForJson("run_frames", ParseJson(R"json({ "gamepads": [ { "gamepad": 1, "axes": { "RIGHT_TRIGGER": 1 }, "name": "Pad é" } ] })json"));
	played = GetPlayed(fixture, ship);
	CHECK(played.at("name") == "connected 1 1 2|Pad \xC3\xA9");
	CHECK(played.at("components").at("Transform").at("Translation") == ParseJson("[-2, 1, 0]"));
	fixture.CallForJson("run_frames");
	played = GetPlayed(fixture, ship);
	CHECK(played.at("name") == "none 1 1 2|");
	CHECK(played.at("components").at("Transform").at("Translation") == ParseJson("[-2, -1, 0]"));

	// Every gamepad comes once, numbered and named as strata names them.
	const uint64_t frameCount = fixture.GetApplication().GetFrameCount();
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "gamepads": [ { "gamepad": 1 }, { "buttons": [ "B" ], "gamepad": 1 } ] })json"))
		== "'gamepads[1]' gives gamepad 1 again: every gamepad comes once.");
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "gamepads": [ {}, { "gamepad": 0 } ] })json")) == "'gamepads[1]' gives gamepad 0 again: every gamepad comes once.");
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "gamepads": [ { "gamepad": 4 } ] })json")) == "The arguments do not fit the tool 'run_frames': 'gamepads[0].gamepad' can be at most 3.");
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "gamepads": [ { "buttons": [ "a" ] } ] })json"))
		.starts_with("The arguments do not fit the tool 'run_frames': 'gamepads[0].buttons[0]' has to be one of A, B, X, Y, LEFT_BUMPER, "));
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "gamepads": [ { "axes": { "LEFT_X": 1.5 } } ] })json")) == "The arguments do not fit the tool 'run_frames': 'gamepads[0].axes.LEFT_X' can be at most 1.");
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "gamepads": [ { "axes": { "LEFT_Z": 0 } } ] })json"))
		== "The arguments do not fit the tool 'run_frames': 'gamepads[0].axes.LEFT_Z' is unknown: 'gamepads[0].axes' takes LEFT_X, LEFT_Y, RIGHT_X, RIGHT_Y, LEFT_TRIGGER, RIGHT_TRIGGER.");
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "gamepads": [ {}, {}, {}, {}, {} ] })json")) == "The arguments do not fit the tool 'run_frames': 'gamepads' can hold at most 4 items.");
	Json longName = ParseJson(R"json({ "gamepads": [ {} ] })json");
	longName["gamepads"][0]["name"] = std::string(GameTools::MaxTextLength + 1, 'n');
	CHECK(fixture.CallForError("run_frames", longName) == "The arguments do not fit the tool 'run_frames': 'gamepads[0].name' can be at most 1000 bytes long.");
	static_assert(Gamepad::MaxGamepads == 4);

	// A paused game hears no gamepad either.
	fixture.CallForJson("pause_game", ParseJson(R"json({ "paused": true })json"));
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "gamepads": [ {} ] })json")) == "The game is paused and hears no input: pause_game with 'paused' false has it go on.");
	CHECK(fixture.GetApplication().GetFrameCount() == frameCount);
	CHECK(GetPlayed(fixture, ship).at("name") == "none 1 1 2|");
}

TEST_CASE("Frames stop when the game ends, which leaves its exit code", "[editor][automation][game]")
{
	const Ref<Project> project = CreateGameProject("Automation-Game-Quit", "Quitter");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	fixture.CallForJson("play_game");

	// The game quits in its third update, and the frames stop with it. What the call held is
	// let go all the same.
	Json result = fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 10, "keys": [ "SPACE" ], "gamepads": [ { "buttons": [ "A" ] } ] })json"));
	CHECK(result.at("frames") == 3);
	CHECK(result.at("game") == ParseJson(R"json({ "playing": false, "paused": false, "waits_for_tools": false, "picture": null, "exit_code": 5 })json"));
	CHECK(fixture.CallForJson("get_editor_state").at("game").at("exit_code") == 5);
	REQUIRE(Input::IsEnabled());
	CHECK_FALSE(Input::IsKeyPressed(Key::Space));
	CHECK_FALSE(Input::IsGamepadConnected(0));
	CHECK_FALSE(Input::IsGamepadButtonPressed(Gamepad::ButtonA));

	// So do steps.
	fixture.CallForJson("play_game", ParseJson(R"json({ "paused": true })json"));
	CHECK(fixture.CallForJson("get_editor_state").at("game").at("exit_code").is_null());
	result = fixture.CallForJson("step_game", ParseJson(R"json({ "steps": 10 })json"));
	CHECK(result.at("steps") == 3);
	CHECK(result.at("game").at("exit_code") == 5);

	// And all of them when the application closes.
	fixture.CallForJson("play_game");
	Application& application = fixture.GetApplication();
	application.SubmitToMainThread([&application]
	{
		application.Close();
	});
	result = fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 10 })json"));
	CHECK(result.at("frames") == 1);
	CHECK_FALSE(application.IsRunning());
}

TEST_CASE("An editor without graphics plays games it cannot show", "[editor][automation][game]")
{
	const Ref<Project> project = CreateTestProject("Automation-Game-No-Graphics");

	ApplicationSpecification specification;
	specification.Name = "GameToolsTests";
	specification.Headless = true;
	specification.EnableGraphics = false;
	specification.EnableScripting = false;
	specification.FixedTimestep = 1.0f / 60.0f;

	const ScopedErrorCounter errors;
	{
		Application application(specification);
		ImGuiLayer* imGuiLayer = new ImGuiLayer();
		application.PushOverlay(imGuiLayer);
		EditorLayer* editor = new EditorLayer(*imGuiLayer, EditorSpecification{ project->GetProjectFile() });
		application.PushLayer(editor);
		application.RunFrame();
		REQUIRE(editor->GetProject());

		EditorAutomation automation(*editor);
		AgentSession session(automation);
		session.CallForJson("play_game");
		const Json result = session.CallForJson("run_frames", ParseJson(R"json({ "frames": 2, "keys": [ "SPACE" ] })json"));
		CHECK(result.at("frames") == 2);
		CHECK(result.at("game") == ParseJson(R"json({ "playing": true, "paused": false, "waits_for_tools": false, "picture": null, "exit_code": null })json"));
		CHECK(session.CallForError("capture_game") == "The editor has no graphics device to draw with, and so makes no pictures.");
	}
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Paused games and games that start hear nothing of the input before them", "[editor][automation][game]")
{
	const Ref<Project> project = CreateGameProject("Automation-Game-Listen", "Listener");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	const Entity ship = fixture.FindEntity("Ship");
	fixture.CallForJson("play_game");

	// The game hears the key while it is held, and of it going up in the frame after.
	fixture.CallForJson("run_frames", ParseJson(R"json({ "keys": [ "SPACE" ], "mouse_position": [100, 50] })json"));
	CHECK(GetPlayed(fixture, ship).at("name") == "1 heard");

	// Paused, its steps hear nothing of the key that went up, and find the mouse where the
	// tool put it, at pixels of the picture of the game.
	fixture.CallForJson("pause_game", ParseJson(R"json({ "paused": true })json"));
	for (int step = 2; step <= 3; step++)
	{
		INFO("The update is " << step);
		CHECK(fixture.CallForJson("step_game").at("steps") == 1);
		const Json played = GetPlayed(fixture, ship);
		CHECK(played.at("name") == std::to_string(step) + " quiet");
		CHECK(played.at("components").at("Transform").at("Translation") == ParseJson("[100, 50, 0]"));
	}

	// A game that starts over hears nothing of a key that went up for the game before, when
	// it is made nor in its first update, and finds the mouse where the game before left
	// it, at pixels of its picture.
	const Json mouse = ParseJson("[100, 50, 0]");
	fixture.CallForJson("pause_game", ParseJson(R"json({ "paused": false })json"));
	fixture.CallForJson("run_frames", ParseJson(R"json({ "keys": [ "SPACE" ] })json"));
	CHECK(GetPlayed(fixture, ship).at("name") == "4 heard");
	for (int start = 0; start < 2; start++)
	{
		INFO("The game starts over " << start + 1 << " times");
		fixture.CallForJson("play_game");
		Json played = GetPlayed(fixture, ship);
		CHECK(played.at("name") == "0 quiet");
		CHECK(played.at("components").at("Transform").at("Translation") == mouse);
		fixture.CallForJson("run_frames");
		played = GetPlayed(fixture, ship);
		CHECK(played.at("name") == "1 quiet");
		CHECK(played.at("components").at("Transform").at("Translation") == mouse);
	}

	// Nor does one that starts paused, in its steps.
	fixture.CallForJson("run_frames", ParseJson(R"json({ "keys": [ "SPACE" ] })json"));
	CHECK(GetPlayed(fixture, ship).at("name") == "2 heard");
	fixture.CallForJson("play_game", ParseJson(R"json({ "paused": true })json"));
	CHECK(GetPlayed(fixture, ship).at("name") == "0 quiet");
	fixture.CallForJson("step_game");
	const Json played = GetPlayed(fixture, ship);
	CHECK(played.at("name") == "1 quiet");
	CHECK(played.at("components").at("Transform").at("Translation") == mouse);
}

TEST_CASE("What tools hold stays down while the window of the editor loses the focus", "[editor][automation][game]")
{
	const Ref<Project> project = CreateGameProject("Automation-Game-Focus", "Listener");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	const Entity ship = fixture.FindEntity("Ship");
	Application& application = fixture.GetApplication();
	fixture.CallForJson("play_game");

	// The user goes to another window while the frames run, which lets go of the keys of the
	// keyboard and not of those that the tool holds.
	application.SubmitToMainThread([&application]
	{
		WindowLostFocusEvent event;
		application.OnEvent(event);
	});
	fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 3, "keys": [ "SPACE" ] })json"));
	CHECK(GetPlayed(fixture, ship).at("name") == "3 heard");

	// The key goes up after the frames, as ever.
	fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 2 })json"));
	CHECK(GetPlayed(fixture, ship).at("name") == "5 quiet");
}

TEST_CASE("The game hears what tools held go up, whatever has the focus", "[editor][automation][game]")
{
	const Ref<Project> project = CreateGameProject("Automation-Game-Release", "Releaser");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	const Entity ship = fixture.FindEntity("Ship");
	const auto getTranslation = [&]
	{
		return GetPlayed(fixture, ship).at("components").at("Transform").at("Translation");
	};
	const Json wait = ParseJson(R"json({ "actions": [ { "wait": 1 } ] })json");
	fixture.CallForJson("play_game");

	// A mouse that has not moved yet stays where the game found it, whichever input comes
	// next.
	fixture.CallForJson("run_frames");
	CHECK(getTranslation() == ParseJson("[0, 0, 0]"));
	fixture.CallForJson("send_ui_input", wait);
	CHECK(getTranslation() == ParseJson("[0, 0, 0]"));
	fixture.CallForJson("run_frames");
	CHECK(getTranslation() == ParseJson("[0, 0, 0]"));

	// The hierarchy takes the focus from the window of the game.
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Ship", "window": "Hierarchy" })json"));
	REQUIRE_FALSE(fixture.GetEditor().GetGamePanel().HasFocus());

	// A key that a tool held goes up after its frames, which the next frame tells once,
	// though that is no frame of the tool and the game hears no other input in it.
	fixture.CallForJson("run_frames", ParseJson(R"json({ "keys": [ "SPACE" ] })json"));
	CHECK(GetPlayed(fixture, ship).at("name") == "0 0 released");
	fixture.CallForJson("send_ui_input", wait);
	CHECK(GetPlayed(fixture, ship).at("name") == "1 0 released");
	fixture.CallForJson("send_ui_input", wait);
	CHECK(GetPlayed(fixture, ship).at("name") == "1 0 released");

	// So it does in a frame that runs by itself, as frames of a window do.
	fixture.CallForJson("run_frames", ParseJson(R"json({ "keys": [ "SPACE" ] })json"));
	fixture.RunFrames(1);
	CHECK(GetPlayed(fixture, ship).at("name") == "2 0 released");

	// And so do the buttons of a gamepad that a tool held.
	fixture.CallForJson("run_frames", ParseJson(R"json({ "gamepads": [ { "buttons": [ "A" ] } ] })json"));
	CHECK(GetPlayed(fixture, ship).at("name") == "2 0 released");
	fixture.CallForJson("send_ui_input", wait);
	CHECK(GetPlayed(fixture, ship).at("name") == "2 1 released");
	fixture.CallForJson("send_ui_input", wait);
	CHECK(GetPlayed(fixture, ship).at("name") == "2 1 released");
	REQUIRE_FALSE(fixture.GetEditor().GetGamePanel().HasFocus());
}

TEST_CASE("Agents give back the cursor that a game locked before they click items", "[editor][automation][game]")
{
	const Ref<Project> project = CreateGameProject("Automation-Game-Locked", "Locker");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	fixture.CallForJson("play_game");
	fixture.CallForJson("send_ui_input", ParseJson(R"json({ "actions": [ { "wait": 2 } ] })json"));
	REQUIRE(fixture.GetEditor().GetGamePanel().HasFocus());
	CHECK(fixture.GetEditor().GetGamePanel().GetCursorMode() == CursorMode::Locked);

	const uint64_t frameCount = fixture.GetApplication().GetFrameCount();
	const Json click = ParseJson(R"json({ "item": "Ship", "window": "Hierarchy" })json");
	CHECK(fixture.CallForError("click_ui_item", click) == "The game that plays has locked the cursor, and the user interface does not follow the mouse "
		"until Escape gives it back: send_ui_input presses Escape, which the game hears as well. run_frames gives the game its input.");
	CHECK(fixture.GetApplication().GetFrameCount() == frameCount);

	fixture.CallForJson("send_ui_input", ParseJson(R"json({ "actions": [ { "key_down": "ESCAPE" }, { "key_up": "ESCAPE" } ] })json"));
	CHECK(fixture.GetEditor().GetGamePanel().GetCursorMode() == CursorMode::Normal);
	fixture.CallForJson("click_ui_item", click);
	CHECK_FALSE(fixture.GetEditor().GetGamePanel().HasFocus());
	CHECK(fixture.GetEditor().GetGamePanel().GetCursorMode() == CursorMode::Normal);
}

TEST_CASE("Agents hear why a game cannot start, and the editor goes on without it", "[editor][automation][game]")
{
	const Ref<Project> project = CreateGameProject("Automation-Game-NoStart", "Walker");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	fixture.RunFrames(2);

	// Every physics world that there can be is taken, and the scene of a game needs one.
	Scene other;
	std::vector<Scope<PhysicsWorld2D>> worlds;
	for (uint32_t index = 0; index < PhysicsWorld2D::MaxWorlds; index++)
	{
		worlds.push_back(PhysicsWorld2D::Create(other));
		REQUIRE(worlds.back());
	}
	fixture.ExpectErrors(1);
	const ToolResult result = fixture.Call("play_game");
	CHECK(result.IsError);
	REQUIRE(result.Texts.size() == 2);
	CHECK(result.Texts[0] == "The game could not start: the errors of the log say why.");
	CHECK_THAT(result.Texts[1], Catch::Matchers::StartsWith("Logged meanwhile:\nerror: "));

	// No game plays, and the input is the editor's.
	CHECK(fixture.GetEditor().GetGame() == nullptr);
	CHECK(fixture.CallForJson("get_editor_state").at("game") == DescribeGame(R"json({ "playing": false, "paused": false, "waits_for_tools": false, "picture": null, "exit_code": null })json"));
	CHECK(Input::IsEnabled());
	CHECK_FALSE(Input::IsHeldInputHeard());
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "keys": [ "A" ] })json")) == "No game plays to hear the input: play_game starts one.");

	// Once a world is free, the game starts.
	worlds.pop_back();
	CHECK(fixture.CallForJson("play_game").at("game").at("playing") == true);
}

TEST_CASE("Agents see the game while its window is shown", "[editor][automation][game]")
{
	const Ref<Project> project = CreateGameProject("Automation-Game-Hidden", "Walker");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	const Entity ship = fixture.FindEntity("Ship");
	fixture.CallForJson("play_game");
	fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 2 })json"));
	REQUIRE_FALSE(fixture.Call("capture_game").IsError);

	// With the view of the scene in front of it, the game goes on without being drawn.
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Viewport" })json"));
	const float walked = GetPlayedTranslation(fixture, ship).x;
	fixture.CallForJson("run_frames");
	CHECK(GetPlayedTranslation(fixture, ship).x == walked + 1.0f);
	CHECK(fixture.CallForError("capture_game") == c_NotDrawn);
	CHECK(fixture.CallForJson("get_editor_state").at("game").at("picture").is_null());

	// The window itself, an item as large as itself, shows nothing behind the view.
	CHECK(fixture.CallForError("click_ui_item", ParseJson(R"json({ "item": "Game", "window": "Game" })json"))
		== "The window 'Game' that holds the item 'Game' is not shown. A docked window is not while another tab of its dock is in front of it: "
		"click_ui_item on 'Game' clicks its tab, which brings it to the front. A popup that opens, and a window that opens for the first time, can be "
		"shown a frame later: run_frames runs one.");

	// Its tab brings it back.
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Game" })json"));
	fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 2 })json"));
	CHECK_FALSE(fixture.Call("capture_game").IsError);
	CHECK(fixture.CallForJson("get_editor_state").at("game").at("picture").is_array());
}

TEST_CASE("Agents see a game that starts before the editor drew its windows", "[editor][automation][game]")
{
	// The windows of the editor appear with the project: all of them in one frame with the
	// window of the game, when the game starts at once.
	const Ref<Project> project = CreateGameProject("Automation-Game-At-Once", "Walker");
	AutomationFixture fixture;
	Json arguments;
	arguments["project_file"] = FileSystem::ToString(project->GetProjectFile());
	fixture.CallForJson("open_project", arguments);
	fixture.CallForJson("play_game");
	CHECK(fixture.CallForError("capture_game") == c_NotDrawn);

	// Every window takes the focus as it appears. The window of the game keeps it, in front
	// of the view of the scene that shares its dock, and draws the game in the third frame.
	const Json result = fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 3 })json"));
	CHECK(result.at("game").at("picture").is_array());
	CHECK(fixture.GetEditor().GetGamePanel().HasFocus());
	const ToolResult captured = fixture.Call("capture_game");
	REQUIRE_FALSE(captured.IsError);
	CHECK(captured.Images.size() == 1);
}

TEST_CASE("Agents see a game that starts as soon as its project is open again", "[editor][automation][game]")
{
	// The dock of the view of the scene remembers what it showed last while no project is
	// open, which is not the window of the game.
	const Ref<Project> project = CreateGameProject("Automation-Game-Again", "Walker");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	fixture.CallForText("close_project");
	fixture.CallForJson("run_frames");
	Json arguments;
	arguments["project_file"] = FileSystem::ToString(project->GetProjectFile());
	fixture.CallForJson("open_project", arguments);
	fixture.CallForJson("play_game");

	// The window of the game is laid out in the first frame, and shows the game in every
	// frame after it.
	CHECK(fixture.CallForJson("run_frames").at("game").at("picture").is_null());
	for (uint32_t frame = 2; frame <= 4; frame++)
	{
		INFO("In frame " << frame << " of the game");
		CHECK(fixture.CallForJson("run_frames").at("game").at("picture").is_array());
		CHECK_FALSE(fixture.Call("capture_game").IsError);
	}
}

TEST_CASE("The tools of games run no frames while the window of the editor is minimized", "[editor][automation][game]")
{
	const Ref<Project> project = CreateGameProject("Automation-Game-Minimized", "Walker");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	const Entity ship = fixture.FindEntity("Ship");
	Application& application = fixture.GetApplication();
	const glm::uvec2 size = application.GetDrawingSize();
	fixture.CallForJson("play_game");

	WindowResizeEvent minimized(0, 0);
	application.OnEvent(minimized);
	REQUIRE(application.IsMinimized());
	const uint64_t frameCount = application.GetFrameCount();
	const std::string expected = "The window of the editor is minimized, and runs no frames until it is restored.";
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "frames": 3, "keys": [ "A" ] })json")) == expected);
	CHECK(fixture.CallForError("run_frames") == expected);
	fixture.CallForJson("pause_game", ParseJson(R"json({ "paused": true })json"));
	CHECK(fixture.CallForError("step_game") == expected);
	CHECK(application.GetFrameCount() == frameCount);
	CHECK(GetPlayedTranslation(fixture, ship).x == 0.0f);

	// Restored, it runs them again.
	WindowResizeEvent restored(size.x, size.y);
	application.OnEvent(restored);
	REQUIRE_FALSE(application.IsMinimized());
	CHECK(fixture.CallForJson("step_game").at("steps") == 1);
	CHECK(GetPlayedTranslation(fixture, ship).x == 1.0f);

	// A window minimized while the frames run stops them, which the agent hears of.
	fixture.CallForJson("pause_game", ParseJson(R"json({ "paused": false })json"));
	application.SubmitToMainThread([&application]
	{
		WindowResizeEvent event(0, 0);
		application.OnEvent(event);
	});
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "frames": 5 })json"))
		== "The window of the editor was minimized while the call ran its frames, and runs no more until it is restored. Frames that ran: 1.");
	application.OnEvent(restored);
	fixture.CallForJson("pause_game", ParseJson(R"json({ "paused": true })json"));
	application.SubmitToMainThread([&application]
	{
		WindowResizeEvent event(0, 0);
		application.OnEvent(event);
	});
	CHECK(fixture.CallForError("step_game", ParseJson(R"json({ "steps": 5 })json"))
		== "The window of the editor was minimized while the call ran its frames, and runs no more until it is restored. Frames that ran: 1.");
	application.OnEvent(restored);
	CHECK(fixture.CallForJson("run_frames").at("frames") == 1);

	// One minimized in the last frame of a call does not cut it short.
	MinimizingLayer* minimizing = new MinimizingLayer();
	application.PushOverlay(minimizing);
	minimizing->MinimizeIn(2);
	CHECK(fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 2 })json")).at("frames") == 2);
	REQUIRE(application.IsMinimized());
	application.OnEvent(restored);
	minimizing->MinimizeIn(2);
	CHECK(fixture.CallForJson("step_game", ParseJson(R"json({ "steps": 2 })json")).at("steps") == 2);
	REQUIRE(application.IsMinimized());
	application.OnEvent(restored);
}

TEST_CASE("The tools of games need a project, and frames do not", "[editor][automation][game]")
{
	AutomationFixture fixture;
	const char* calls[][2] = {
		{ "play_game", "{}" },
		{ "pause_game", R"json({ "paused": true })json" },
		{ "step_game", "{}" },
		{ "stop_game", "{}" },
		{ "capture_game", "{}" }
	};
	for (const auto& [name, arguments] : calls)
	{
		INFO("The tool is " << name);
		CHECK(fixture.CallForError(name, ParseJson(arguments)) == "No project is open: open one with open_project or make one with new_project.");
	}

	// The editor draws without a project, and input needs a game.
	const uint64_t frameCount = fixture.GetApplication().GetFrameCount();
	const Json result = fixture.CallForJson("run_frames", ParseJson(R"json({ "frames": 2 })json"));
	CHECK(result.at("frames") == 2);
	CHECK(result.at("game") == DescribeGame(R"json({ "playing": false, "paused": false, "waits_for_tools": false, "picture": null, "exit_code": null })json"));
	CHECK(fixture.GetApplication().GetFrameCount() == frameCount + 2);
	CHECK(fixture.CallForError("run_frames", ParseJson(R"json({ "keys": [ "A" ] })json")) == "No game plays to hear the input: play_game starts one.");
}
