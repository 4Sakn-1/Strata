#include "Editor/Automation/GameTools.h"

#include "Editor/Automation/EditorAutomation.h"
#include "Editor/EditorLayer.h"
#include "Editor/GamePanel.h"

#include <Strata/Core/Application.h>
#include <Strata/Core/Assert.h>
#include <Strata/Core/Input.h>
#include <Strata/Core/InputNames.h>
#include <Strata/Core/KeyCodes.h>
#include <Strata/Core/Log.h>
#include <Strata/Core/MouseCodes.h>
#include <Strata/Core/Timestep.h>
#include <Strata/Events/KeyEvent.h>
#include <Strata/Events/MouseEvent.h>
#include <Strata/Game/Game.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Renderer/Renderer.h>
#include <Strata/Utils/Utf8.h>

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Strata {

	namespace {

		// A gamepad that a call of run_frames holds in place of the one of the computer.
		struct GivenGamepad
		{
			int Number = 0;
			GamepadState State;
		};

		// The input that a call of run_frames gives the game.
		struct GivenInput
		{
			std::vector<KeyCode> Keys;
			std::vector<MouseCode> Buttons;
			std::vector<GivenGamepad> Gamepads;
			std::optional<glm::vec2> MousePosition;
			std::optional<glm::vec2> Scroll;
			std::string Text;

			// Whether it gives the game nothing, as empty lists, empty text and a turn of the
			// wheels by nothing do. A gamepad that holds nothing down is still connected.
			bool IsEmpty() const
			{
				return Keys.empty() && Buttons.empty() && Gamepads.empty() && !MousePosition && (!Scroll || *Scroll == glm::vec2(0.0f)) && Text.empty();
			}
		};

		// The names of @p names, for the 'enum' of a schema.
		Json ListNames(std::span<const InputName> names)
		{
			Json list = Json::array();
			for (const InputName& name : names)
				list.push_back(std::string(name.Name));
			return list;
		}

		// The code that @p name names among @p names, which a schema lists.
		uint16_t GetListedCode(std::span<const InputName> names, std::string_view name)
		{
			const std::optional<uint16_t> code = InputNames::FindCode(names, name);
			ST_ASSERT(code, "'{0}' is no name that the schema lists", name);
			return code.value_or(0);
		}

		// The gamepads of @p arguments, each of which they may give once.
		bool ReadGamepads(const Json& arguments, std::vector<GivenGamepad>& gamepads, std::string& error)
		{
			const Json* given = JsonUtils::Find(arguments, "gamepads");
			if (!given)
				return true;

			for (size_t i = 0; i < given->size(); i++)
			{
				const Json& gamepad = given->at(i);
				GivenGamepad result;
				result.Number = gamepad.value("gamepad", 0);
				for (const GivenGamepad& other : gamepads)
				{
					if (other.Number == result.Number)
					{
						error = fmt::format("'gamepads[{0}]' gives gamepad {1} again: every gamepad comes once.", i, result.Number);
						return false;
					}
				}

				result.State.Connected = true;
				result.State.Name = gamepad.value("name", std::string(GameTools::GivenGamepadName));
				if (const Json* buttons = JsonUtils::Find(gamepad, "buttons"))
				{
					for (const Json& button : *buttons)
						result.State.Buttons[GetListedCode(InputNames::GetGamepadButtons(), button.get_ref<const std::string&>())] = true;
				}
				if (const Json* axes = JsonUtils::Find(gamepad, "axes"))
				{
					for (const auto& [name, value] : axes->items())
						result.State.Axes[GetListedCode(InputNames::GetGamepadAxes(), name)] = (float)value.get<double>();
				}
				gamepads.push_back(result);
			}
			return true;
		}

		// A pair of numbers of @p arguments, which a float has to hold.
		bool ReadVec2(const Json& arguments, const char* name, std::optional<glm::vec2>& result, std::string& error)
		{
			const Json* given = JsonUtils::Find(arguments, name);
			if (!given)
				return true;

			result = JsonUtils::ToVec2(*given);
			if (!result)
				error = fmt::format("'{0}' holds a number that is too large.", name);
			return result.has_value();
		}

		std::optional<GivenInput> ReadInput(const Json& arguments, std::string& error)
		{
			GivenInput input;
			if (const Json* keys = JsonUtils::Find(arguments, "keys"))
			{
				for (size_t i = 0; i < keys->size(); i++)
				{
					const std::optional<KeyCode> key = GameTools::FindKey(fmt::format("keys[{0}]", i), keys->at(i).get_ref<const std::string&>(), error);
					if (!key)
						return std::nullopt;
					input.Keys.push_back(*key);
				}
			}
			if (const Json* buttons = JsonUtils::Find(arguments, "mouse_buttons"))
			{
				for (const Json& button : *buttons)
					input.Buttons.push_back(GameTools::GetMouseButton(button.get_ref<const std::string&>()));
			}
			if (!ReadGamepads(arguments, input.Gamepads, error))
				return std::nullopt;

			if (!ReadVec2(arguments, "mouse_position", input.MousePosition, error) || !ReadVec2(arguments, "scroll", input.Scroll, error))
				return std::nullopt;
			if (const Json* text = JsonUtils::Find(arguments, "text"))
				input.Text = text->get<std::string>();
			return input;
		}

		// What comes before the first frame: the mouse moves, to a pixel of the picture while
		// the game panel has tool input, the buttons and the keys go down, the gamepads are
		// held in place of those of the computer, the wheels turn and the text is typed. Only
		// Input hears of it, so that it reaches the game and nothing of the editor. The keys
		// and the buttons are held, which a loss of focus of the window does not let go.
		void BeginInput(const GivenInput& input)
		{
			if (input.MousePosition)
			{
				MouseMovedEvent event(input.MousePosition->x, input.MousePosition->y);
				Input::OnEvent(event);
			}
			for (const MouseCode button : input.Buttons)
				Input::SetMouseButtonHeld(button, true);
			for (const KeyCode key : input.Keys)
				Input::SetKeyHeld(key, true);
			for (const GivenGamepad& gamepad : input.Gamepads)
				Input::SetGamepadHeld(gamepad.Number, gamepad.State);
			if (input.Scroll)
			{
				MouseScrolledEvent event(input.Scroll->x, input.Scroll->y);
				Input::OnEvent(event);
			}
			for (const char32_t codepoint : Utf8::Decode(input.Text))
			{
				KeyTypedEvent event((uint32_t)codepoint);
				Input::OnEvent(event);
			}
		}

		// What comes after the last frame: the keys, the buttons and the gamepads are let go.
		void EndInput(const GivenInput& input)
		{
			for (const KeyCode key : input.Keys)
				Input::SetKeyHeld(key, false);
			for (const MouseCode button : input.Buttons)
				Input::SetMouseButtonHeld(button, false);
			for (const GivenGamepad& gamepad : input.Gamepads)
				Input::SetGamepadHeld(gamepad.Number, std::nullopt);
		}

		// The length of a frame or a step that @p arguments give as @p name, or that of a
		// frame of 60 a second.
		Timestep ReadFrameTime(const Json& arguments, const char* name)
		{
			// The schema keeps it to the lengths of frames that the clock measures.
			const Json* given = JsonUtils::Find(arguments, name);
			return Timestep(given ? (float)given->get<double>() : EditorLayer::GameStepTime);
		}

		// Frames that stop once the game that played, if any, stops, once the application
		// closes and once its window is minimized, which updates no layers. A game that starts
		// meanwhile, as the user can start one, plays on in the frames that are left. @p before
		// goes before each, while the game is as it was.
		uint32_t RunFrames(EditorLayer& editor, uint32_t count, Timestep frameTime, const std::function<bool()>& before = {})
		{
			Application& application = Application::Get();
			const Game* game = editor.GetGame();
			uint32_t frames = 0;
			while (frames < count && application.IsRunning() && !application.IsMinimized() && (!game || editor.GetGame() == game)
				&& (!before || before()))
			{
				application.RunFrame(frameTime);
				frames++;
			}
			return frames;
		}

		Json DescribeGameResult(EditorLayer& editor)
		{
			Json result;
			result["game"] = GameTools::DescribeGame(editor);
			return result;
		}

		std::optional<McpToolResult> RequireGame(EditorAutomation& automation)
		{
			if (std::optional<McpToolResult> error = automation.RequireProject())
				return error;
			if (!automation.GetEditor().GetGame())
				return McpToolResult::Error("No game plays: play_game starts one.");
			return std::nullopt;
		}

		// The schema of the length of a frame or a step, which the clock never makes longer.
		Json GetFrameTimeSchema(std::string_view description)
		{
			Json schema = EditorAutomation::ParseSchema(R"json({ "type": "number", "minimum": 0 })json");
			schema["maximum"] = JsonUtils::FromFloat(Application::MaxFrameTime);
			schema["description"] = description;
			return schema;
		}

		Json GetCountSchema(std::string_view description)
		{
			Json schema = EditorAutomation::ParseSchema(R"json({ "type": "integer", "minimum": 1 })json");
			schema["maximum"] = GameTools::MaxFrames;
			schema["description"] = description;
			return schema;
		}

		Json GetHeldSchema(Json item, std::string_view description)
		{
			Json schema;
			schema["type"] = "array";
			schema["items"] = std::move(item);
			schema["maxItems"] = GameTools::MaxHeldInputs;
			schema["description"] = description;
			return schema;
		}

		// The schema of the gamepads that run_frames holds, which names their buttons and axes
		// as strata.GamepadButton and strata.GamepadAxis do.
		Json GetGamepadsSchema()
		{
			Json number = EditorAutomation::ParseSchema(R"json({
				"type": "integer",
				"minimum": 0,
				"description": "Which gamepad, numbered as strata.Input numbers them: 0 without it."
			})json");
			number["maximum"] = Gamepad::MaxGamepads - 1;

			Json button;
			button["type"] = "string";
			button["enum"] = ListNames(InputNames::GetGamepadButtons());

			Json axes;
			axes["type"] = "object";
			axes["properties"] = Json::object();
			for (const InputName& axis : InputNames::GetGamepadAxes())
			{
				Json value = EditorAutomation::ParseSchema(R"json({ "type": "number", "minimum": -1, "maximum": 1 })json");
				value["description"] = fmt::format("Where the axis {0} is.", axis.Name);
				axes["properties"][std::string(axis.Name)] = std::move(value);
			}
			axes["additionalProperties"] = false;
			axes["description"] = fmt::format("Where axes are, by their names in strata.GamepadAxis, from -1 to 1: sticks with y positive "
				"downwards, and triggers from -1, released, to 1. The others rest: sticks at 0 and triggers at -1. The game reads a stick "
				"closer to its middle than {0}, its dead zone, as 0, and one further out as how far it is from there to its rim.", Gamepad::DefaultDeadZone);

			Json gamepad;
			gamepad["type"] = "object";
			gamepad["properties"]["gamepad"] = std::move(number);
			gamepad["properties"]["buttons"] = GetHeldSchema(std::move(button), "The buttons held down, by their names in strata.GamepadButton, such as 'A' or 'DPAD_UP'.");
			gamepad["properties"]["axes"] = std::move(axes);
			Json name;
			name["type"] = "string";
			name["maxLength"] = GameTools::MaxTextLength;
			name["description"] = fmt::format("What the game hears the gamepad called (strata.Input.gamepad_name): '{0}' without it.", GameTools::GivenGamepadName);
			gamepad["properties"]["name"] = std::move(name);
			gamepad["additionalProperties"] = false;

			Json schema;
			schema["type"] = "array";
			schema["items"] = std::move(gamepad);
			schema["maxItems"] = Gamepad::MaxGamepads;
			schema["description"] = "The gamepads that the game hears connected in the frames, in place of those of the computer, "
				"each with its buttons held down and its axes where they are given. Every gamepad comes once.";
			return schema;
		}

	}

	Json GameTools::DescribeGame(EditorLayer& editor)
	{
		const Game* game = editor.GetGame();
		const GamePanel& panel = editor.GetGamePanel();
		Json json;
		json["playing"] = game != nullptr;
		json["paused"] = game != nullptr && game->IsPaused();
		json["waits_for_tools"] = editor.DoesGameWaitForTools();
		if (game && panel.HasPicture())
			json["picture"] = Json::array({ panel.GetFramebuffer()->GetWidth(), panel.GetFramebuffer()->GetHeight() });
		else
			json["picture"] = nullptr;
		const std::optional<int> exitCode = editor.GetGameExitCode();
		json["exit_code"] = exitCode ? Json(*exitCode) : Json(nullptr);
		return json;
	}

	Json GameTools::GetKeySchema(std::string_view description)
	{
		Json schema;
		schema["type"] = "string";
		schema["minLength"] = 1;
		schema["description"] = description;
		return schema;
	}

	std::optional<KeyCode> GameTools::FindKey(std::string_view where, std::string_view name, std::string& error)
	{
		if (const std::optional<uint16_t> code = InputNames::FindCode(InputNames::GetKeys(), name))
			return *code;

		error = fmt::format("'{0}' is '{1}', which names no key: keys have the names of strata.Key, such as 'A', 'SPACE', 'LEFT' or 'LEFT_CONTROL'.", where, name);
		return std::nullopt;
	}

	Json GameTools::GetMouseButtonSchema(std::string_view description)
	{
		Json names = Json::array();
		for (const InputName& button : InputNames::GetMouseButtons())
			names.push_back(std::string(button.Name));

		Json schema;
		schema["type"] = "string";
		schema["enum"] = std::move(names);
		schema["description"] = description;
		return schema;
	}

	MouseCode GameTools::GetMouseButton(std::string_view name)
	{
		const std::optional<uint16_t> code = InputNames::FindCode(InputNames::GetMouseButtons(), name);
		ST_ASSERT(code, "'{0}' is no name that the schema of mouse buttons lists", name);
		return code.value_or(Mouse::ButtonLeft);
	}

	void GameTools::Add(EditorAutomation& automation)
	{
		EditorLayer& editor = automation.GetEditor();

		automation.AddTool({
			.Name = "play_game",
			.Title = "Play game",
			.Description =
				"Plays the scene as the button Play of the editor does: a copy of the scene as it is, unsaved changes "
				"included, as the game plays it, in the window Game, while the scene that is edited stays as it was "
				"and can be changed meanwhile. A game that plays already starts over. The game moves on with the "
				"frames of the editor: in a headless editor only with those that tools run, such as run_frames; with a "
				"window also with those that run by themselves, as time passes, unless 'wait_for_tools' says otherwise. "
				"With 'paused' it stands still until pause_game lets it go on. It stops when it quits (strata.quit), when the scene or the project "
				"changes, and with stop_game. Gives back 'game' as get_editor_state does.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"paused": { "type": "boolean", "description": "Whether the game starts paused. False without it." },
					"wait_for_tools": {
						"type": "boolean",
						"description": "Whether the game moves on only in the frames that tools run, such as run_frames and step_game, and stands still with its sounds held between their calls, while the editor goes on drawing it: for testing a game with a window, whose frames otherwise move it on by themselves while you look at it. The user sees in the window Game that it waits. Until the game stops; a headless editor runs only the frames of tools anyway. False without it."
					}
				},
				"additionalProperties": false
			})json"),
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;

				if (!editor.PlayGame())
					return McpToolResult::Error("The game could not start: the errors of the log say why.");
				if (arguments.value("paused", false))
					editor.SetGamePaused(true);
				if (arguments.value("wait_for_tools", false))
					editor.SetGameWaitsForTools(true);
				return EditorAutomation::JsonResult(DescribeGameResult(editor));
			}
		});

		automation.AddTool({
			.Name = "pause_game",
			.Title = "Pause game",
			.Description =
				"Pauses the game that plays, or with 'paused' false has it go on, as the button Pause does. A paused "
				"game stands still, holds its sounds and hears no input; step_game moves it on. Gives back 'game' as "
				"get_editor_state does.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"paused": { "type": "boolean", "description": "Whether the game is paused from now on." }
				},
				"required": [ "paused" ],
				"additionalProperties": false
			})json"),
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = RequireGame(automation))
					return *error;

				editor.SetGamePaused(arguments.at("paused").get<bool>());
				return EditorAutomation::JsonResult(DescribeGameResult(editor));
			}
		});

		Json stepSchema = EditorAutomation::ParseSchema(R"json({ "type": "object", "properties": {}, "additionalProperties": false })json");
		stepSchema["properties"]["steps"] = GetCountSchema("How many steps the game takes: 1 without it.");
		stepSchema["properties"]["step_time"] = GetFrameTimeSchema("How long each step is, in seconds: 1/60 without it.");

		automation.AddTool({
			.Name = "step_game",
			.Title = "Step game",
			.Description =
				"Moves the paused game on by 'steps' updates of 'step_time' seconds each, as the button Step does, "
				"each followed by a frame of the editor that draws it. The game stays paused, holds its sounds and "
				"hears no input, though it reads where the mouse is; run_frames gives input to a game that is not "
				"paused. Stops early when the game ends. Gives back how many 'steps' it took and 'game' as "
				"get_editor_state does.",
			.InputSchema = std::move(stepSchema),
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = RequireGame(automation))
					return *error;
				if (!editor.GetGame()->IsPaused())
					return McpToolResult::Error("The game is not paused: pause_game pauses it, and run_frames moves on a game that plays.");
				if (std::optional<McpToolResult> error = EditorAutomation::RequireFrames())
					return *error;

				// The steps hear what tools give the game, as the frames of run_frames do: a
				// paused game nothing but where the mouse is, at pixels of its picture.
				const uint32_t count = arguments.value("steps", (uint32_t)1);
				const Timestep stepTime = ReadFrameTime(arguments, "step_time");
				GamePanel& panel = editor.GetGamePanel();
				panel.SetToolInput(true);
				const uint32_t steps = RunFrames(editor, count, stepTime, [&editor, stepTime]
				{
					// The game takes the step before the frame that draws it.
					if (!editor.GetGame()->IsPaused())
						return false;
					editor.StepGame(stepTime);
					return true;
				});
				panel.SetToolInput(false);
				if (steps < count)
				{
					if (std::optional<McpToolResult> error = EditorAutomation::RequireFrames(steps))
						return *error;
				}

				Json result = DescribeGameResult(editor);
				result["steps"] = steps;
				return EditorAutomation::JsonResult(result);
			}
		});

		automation.AddTool({
			.Name = "stop_game",
			.Title = "Stop game",
			.Description =
				"Stops the game that plays, as the button Stop does. The scene that is edited is as it was before. "
				"Gives back 'game' as get_editor_state does.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({ "type": "object", "additionalProperties": false })json"),
			.Call = [&automation, &editor](const Json&)
			{
				if (std::optional<McpToolResult> error = RequireGame(automation))
					return *error;

				editor.StopGame();
				return EditorAutomation::JsonResult(DescribeGameResult(editor));
			}
		});

		Json framesSchema = EditorAutomation::ParseSchema(R"json({
			"type": "object",
			"properties": {
				"mouse_position": {
					"type": "array",
					"items": { "type": "number" },
					"minItems": 2,
					"maxItems": 2,
					"description": "Where the mouse is from the first frame on, in pixels of the picture of the game (see capture_game) from its top left corner. It stays there until a call moves it."
				},
				"scroll": {
					"type": "array",
					"items": { "type": "number" },
					"minItems": 2,
					"maxItems": 2,
					"description": "How far the wheels of the mouse turn in the first frame, [horizontal, vertical]: [0, 1] is a notch up."
				},
				"text": { "type": "string", "description": "Text typed in the first frame, which strata.Input.typed_text gives." }
			},
			"additionalProperties": false
		})json");
		Json& frameProperties = framesSchema["properties"];
		frameProperties["frames"] = GetCountSchema("How many frames run: 1 without it.");
		frameProperties["frame_time"] = GetFrameTimeSchema("How long each frame is, in seconds: 1/60 without it.");
		frameProperties["keys"] = GetHeldSchema(GetKeySchema("A key by its name in strata.Key, such as 'A', 'SPACE', 'LEFT' or 'LEFT_CONTROL'."),
			"The keys that the game hears held down in the frames.");
		frameProperties["mouse_buttons"] = GetHeldSchema(GetMouseButtonSchema("A mouse button by its name in strata.MouseButton."),
			"The mouse buttons that the game hears held down in the frames.");
		frameProperties["gamepads"] = GetGamepadsSchema();
		frameProperties["text"]["maxLength"] = MaxTextLength;

		automation.AddTool({
			.Name = "run_frames",
			.Title = "Run frames",
			.Description =
				"Runs frames of the editor, each 'frame_time' seconds long: the user interface is drawn and acts on "
				"its input, and the game that plays moves on by an update a frame, unless it is paused. A headless "
				"editor runs frames only when tools do; with a window, frames also run by themselves between calls, as "
				"time passes, and move on a game unless it waits for tools (see play_game). The game hears the input that the call gives, whatever window has the focus: 'keys' and "
				"'mouse_buttons' held down from the first frame to the last and let go after it, which the next frame "
				"tells, 'gamepads' connected for as long in place of those of the computer, with their buttons held "
				"down and their axes as given, the mouse at 'mouse_position', where it stays until it moves again, as "
				"click_ui_item and send_ui_input move it too, and 'scroll' and 'text' in the first frame. A paused game "
				"hears no input. With a window, what the user does reaches the game as well. Stops early when the game "
				"that played stops, by quitting or otherwise; a game that the user starts meanwhile plays the frames "
				"that are left. Needs no project while no game plays. Gives back how many 'frames' ran and 'game' as "
				"get_editor_state does; capture_game shows the game afterwards, and capture_editor the whole editor.",
			.InputSchema = std::move(framesSchema),
			.Call = [&editor](const Json& arguments)
			{
				std::string problem;
				const std::optional<GivenInput> input = ReadInput(arguments, problem);
				if (!input)
					return McpToolResult::Error(problem);

				const bool hasInput = !input->IsEmpty();
				Game* game = editor.GetGame();
				if (hasInput && !game)
					return McpToolResult::Error("No game plays to hear the input: play_game starts one.");
				if (hasInput && game->IsPaused())
					return McpToolResult::Error("The game is paused and hears no input: pause_game with 'paused' false has it go on.");
				if (std::optional<McpToolResult> error = EditorAutomation::RequireFrames())
					return *error;

				// The game hears what tools give it in the frames that they run, with or without
				// input, so that the mouse stays where the last call put it.
				GamePanel& panel = editor.GetGamePanel();
				const bool playing = game != nullptr;
				if (playing)
				{
					panel.SetToolInput(true);
					BeginInput(*input);
				}

				const uint32_t count = arguments.value("frames", (uint32_t)1);
				const uint32_t frames = RunFrames(editor, count, ReadFrameTime(arguments, "frame_time"));

				// The game may have stopped meanwhile: what was held goes up all the same.
				if (playing)
				{
					EndInput(*input);
					panel.SetToolInput(false);
				}
				if (frames < count)
				{
					if (std::optional<McpToolResult> error = EditorAutomation::RequireFrames(frames))
						return *error;
				}

				Json result = DescribeGameResult(editor);
				result["frames"] = frames;
				return EditorAutomation::JsonResult(result);
			}
		});

		automation.AddTool({
			.Name = "capture_game",
			.Title = "Capture game",
			.Description =
				"Gives back a picture of the game that plays, as its window showed it in the last frame of the "
				"editor, and 'game' as get_editor_state does, whose 'picture' is its size: that of the pixels of "
				"'mouse_position' of run_frames. The frames that run_frames runs draw the game while the window Game "
				"is shown: from the third frame after play_game at the latest, as a window takes its first frames to "
				"appear, and not while another tab is in front of it or it is collapsed.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({ "type": "object", "additionalProperties": false })json"),
			.ReadOnly = true,
			.Call = [&automation, &editor](const Json&)
			{
				if (std::optional<McpToolResult> error = RequireGame(automation))
					return *error;
				if (!Renderer::IsInitialized())
					return McpToolResult::Error("The editor has no graphics device to draw with, and so makes no pictures.");

				const GamePanel& panel = editor.GetGamePanel();
				if (!panel.HasPicture())
					return McpToolResult::Error("The last frame did not draw the game. The window Game draws it from the third frame after play_game at the "
						"latest: run_frames runs them. After those it does not while another tab is in front of it: click_ui_item on the tab 'Game' brings "
						"that window to the front. Nor does a window that is collapsed: capture_editor shows the editor as it is.");
				return EditorAutomation::PictureResult(DescribeGameResult(editor), *panel.GetFramebuffer());
			}
		});
	}

}
