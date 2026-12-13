#include "stpch.h"
#include "Strata/Scripting/ScriptGlue.h"

#include "Strata/Core/GamepadCodes.h"
#include "Strata/Core/Input.h"
#include "Strata/Core/InputNames.h"

#include <algorithm>

namespace Strata {

	namespace {

		// A code a script passes, which has to be one of @p codes: those of the enumeration
		// @p kind.
		uint16_t RequireCode(int64_t value, std::span<const InputName> codes, const char* kind)
		{
			RequireScriptThread();
			const bool known = std::any_of(codes.begin(), codes.end(), [value](const InputName& code) { return code.Code == value; });
			if (!known)
				throw py::value_error(fmt::format("{0} is not one of strata.{1}", value, kind));

			return (uint16_t)value;
		}

		int RequireGamepad(int64_t gamepad)
		{
			if (gamepad < 0 || gamepad >= Gamepad::MaxGamepads)
				throw py::value_error(fmt::format("gamepads are numbered from 0 to {0}, not {1}", Gamepad::MaxGamepads - 1, gamepad));

			return (int)gamepad;
		}

		// An enum.IntEnum of the module, whose members are the codes.
		void BindCodes(py::module_& module, const char* name, std::span<const InputName> codes, const char* documentation)
		{
			py::list members;
			for (const InputName& code : codes)
				members.append(py::make_tuple(py::str(code.Name.data(), code.Name.size()), code.Code));

			py::object type = py::module_::import("enum").attr("IntEnum")(name, members, py::arg("module") = "strata", py::arg("qualname") = name);
			type.attr("__doc__") = documentation;
			module.attr(name) = type;
		}

		// The class strata.Input, which holds nothing.
		struct ScriptInput
		{
		};

	}

	void BindInput(py::module_& module)
	{
		BindCodes(module, "Key", InputNames::GetKeys(), "The keys of the keyboard, named as on a US layout.");
		BindCodes(module, "MouseButton", InputNames::GetMouseButtons(), "The buttons of the mouse.");
		BindCodes(module, "GamepadButton", InputNames::GetGamepadButtons(), "The buttons of a gamepad, laid out as on an Xbox controller.");
		BindCodes(module, "GamepadAxis", InputNames::GetGamepadAxes(),
			"The axes of a gamepad: sticks from -1 to 1, with y positive downwards, and triggers from -1, released, to 1.");

		py::class_<ScriptInput> input(module, "Input",
			"The keyboard, the mouse and the gamepads as they are in the current frame. \"Just\" pressed or released holds for the one frame in which it happened.",
			py::is_final());
		input.def_static("is_key_pressed", [](int64_t key) { return Input::IsKeyPressed(RequireCode(key, InputNames::GetKeys(), "Key")); },
			py::arg("key"), "Whether a key is held down.");
		input.def_static("is_key_just_pressed", [](int64_t key) { return Input::IsKeyJustPressed(RequireCode(key, InputNames::GetKeys(), "Key")); },
			py::arg("key"), "Whether a key went down in this frame.");
		input.def_static("is_key_just_released", [](int64_t key) { return Input::IsKeyJustReleased(RequireCode(key, InputNames::GetKeys(), "Key")); },
			py::arg("key"), "Whether a key was released in this frame.");
		input.def_static("is_mouse_button_pressed", [](int64_t button)
		{
			return Input::IsMouseButtonPressed(RequireCode(button, InputNames::GetMouseButtons(), "MouseButton"));
		}, py::arg("button"), "Whether a mouse button is held down.");
		input.def_static("is_mouse_button_just_pressed", [](int64_t button)
		{
			return Input::IsMouseButtonJustPressed(RequireCode(button, InputNames::GetMouseButtons(), "MouseButton"));
		}, py::arg("button"), "Whether a mouse button went down in this frame.");
		input.def_static("is_mouse_button_just_released", [](int64_t button)
		{
			return Input::IsMouseButtonJustReleased(RequireCode(button, InputNames::GetMouseButtons(), "MouseButton"));
		}, py::arg("button"), "Whether a mouse button was released in this frame.");
		input.def_static("mouse_position", []()
		{
			RequireScriptThread();
			return Input::GetMousePosition();
		}, "Where the cursor is, in pixels from the top left corner of the view of the game.");
		input.def_static("mouse_delta", []()
		{
			RequireScriptThread();
			return Input::GetMouseDelta();
		}, "How far the cursor moved since the last frame, in pixels.");
		input.def_static("mouse_scroll", []()
		{
			RequireScriptThread();
			return Input::GetMouseScroll();
		}, "How far the wheels of the mouse turned in this frame.");
		input.def_static("typed_text", []()
		{
			RequireScriptThread();
			return Input::GetTypedText();
		}, "The text typed in this frame.");
		input.def_static("is_gamepad_connected", [](int64_t gamepad)
		{
			RequireScriptThread();
			return Input::IsGamepadConnected(RequireGamepad(gamepad));
		}, py::arg("gamepad") = 0, "Whether a gamepad, numbered from 0, is connected. The first gamepad that connects is 0, the next the lowest number that is free, and a gamepad keeps its number while it stays connected.");
		input.def_static("gamepad_name", [](int64_t gamepad)
		{
			RequireScriptThread();
			return Input::GetGamepadName(RequireGamepad(gamepad));
		}, py::arg("gamepad") = 0, "What the system calls a gamepad, such as the name of its model, while it is connected; an empty text otherwise.");
		input.def_static("is_gamepad_button_pressed", [](int64_t button, int64_t gamepad)
		{
			const uint16_t code = RequireCode(button, InputNames::GetGamepadButtons(), "GamepadButton");
			return Input::IsGamepadButtonPressed((GamepadButtonCode)code, RequireGamepad(gamepad));
		}, py::arg("button"), py::arg("gamepad") = 0, "Whether a button of a gamepad is held down.");
		input.def_static("is_gamepad_button_just_pressed", [](int64_t button, int64_t gamepad)
		{
			const uint16_t code = RequireCode(button, InputNames::GetGamepadButtons(), "GamepadButton");
			return Input::IsGamepadButtonJustPressed((GamepadButtonCode)code, RequireGamepad(gamepad));
		}, py::arg("button"), py::arg("gamepad") = 0, "Whether a button of a gamepad went down in this frame.");
		input.def_static("is_gamepad_button_just_released", [](int64_t button, int64_t gamepad)
		{
			const uint16_t code = RequireCode(button, InputNames::GetGamepadButtons(), "GamepadButton");
			return Input::IsGamepadButtonJustReleased((GamepadButtonCode)code, RequireGamepad(gamepad));
		}, py::arg("button"), py::arg("gamepad") = 0, "Whether a button of a gamepad was released in this frame.");
		input.def_static("gamepad_axis", [](int64_t axis, int64_t gamepad)
		{
			const uint16_t code = RequireCode(axis, InputNames::GetGamepadAxes(), "GamepadAxis");
			return Input::GetGamepadAxis((GamepadAxisCode)code, RequireGamepad(gamepad));
		}, py::arg("axis"), py::arg("gamepad") = 0, "Where an axis of a gamepad is. A stick reports 0 on both axes near its middle, within its dead zone, and beyond it how far it is towards its rim, from 0 without a jump and never further than 1 from the middle.");
		input.attr("MAX_GAMEPADS") = Gamepad::MaxGamepads;
	}

}
