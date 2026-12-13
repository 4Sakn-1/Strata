#include "Core/InputTestUtils.h"
#include "ScriptTestUtils.h"

#include <Strata/Core/Input.h>
#include <Strata/Events/KeyEvent.h>
#include <Strata/Events/MouseEvent.h>

#include <catch2/catch_test_macros.hpp>

using namespace Strata;
using namespace Strata::Tests;

TEST_CASE_METHOD(InputFixture, "Scripts read the keyboard and the mouse", "[scripting][bindings][input]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Send<KeyPressedEvent>(Key::W);
	Send<KeyPressedEvent>(Key::LeftShift);
	Send<MouseButtonPressedEvent>(Mouse::ButtonRight);
	Send<MouseMovedEvent>(100.0f, 50.0f);
	Send<MouseMovedEvent>(110.0f, 45.0f);
	Send<MouseScrolledEvent>(0.5f, -2.0f);
	Send<KeyTypedEvent>((uint32_t)'H');
	Send<KeyTypedEvent>(0xE9u);

	CHECK(RunPython(R"py(
		from strata import Input, Key, MouseButton, Vec2

		assert Input.is_key_pressed(Key.W) and Input.is_key_just_pressed(Key.W) and not Input.is_key_just_released(Key.W)
		assert Input.is_key_pressed(Key.LEFT_SHIFT) and not Input.is_key_pressed(Key.S)
		assert Input.is_mouse_button_pressed(MouseButton.RIGHT) and Input.is_mouse_button_just_pressed(MouseButton.RIGHT)
		assert not Input.is_mouse_button_pressed(MouseButton.LEFT) and not Input.is_mouse_button_just_released(MouseButton.RIGHT)
		assert Input.mouse_position() == Vec2(110, 45) and Input.mouse_delta() == Vec2(10, -5)
		assert Input.mouse_scroll() == Vec2(0.5, -2)
		assert Input.typed_text() == "Hé"

		# Codes are numbers as well.
		assert Input.is_key_pressed(int(Key.W)) and Key.W == 87
	)py"));

	Input::TransitionFrame();
	Send<KeyReleasedEvent>(Key::W);
	Send<MouseButtonReleasedEvent>(Mouse::ButtonRight);

	CHECK(RunPython(R"py(
		from strata import Input, Key, MouseButton, Vec2

		assert not Input.is_key_pressed(Key.W) and Input.is_key_just_released(Key.W) and not Input.is_key_just_pressed(Key.W)
		assert Input.is_key_pressed(Key.LEFT_SHIFT) and not Input.is_key_just_pressed(Key.LEFT_SHIFT)
		assert Input.is_mouse_button_just_released(MouseButton.RIGHT) and not Input.is_mouse_button_pressed(MouseButton.RIGHT)
		assert Input.mouse_delta() == Vec2.ZERO and Input.mouse_scroll() == Vec2.ZERO and Input.typed_text() == ""
	)py"));

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE_METHOD(InputFixture, "Scripts read gamepads", "[scripting][bindings][input]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	GamepadState state;
	state.Connected = true;
	state.Name = "Pad \xC3\xA9";
	state.Buttons[Gamepad::ButtonA] = true;
	state.Buttons[Gamepad::ButtonDPadLeft] = true;
	state.Axes[Gamepad::AxisLeftX] = 1.0f;
	state.Axes[Gamepad::AxisRightX] = 0.0625f;
	state.Axes[Gamepad::AxisRightTrigger] = 0.25f;
	Input::SetGamepadState(1, state);

	CHECK(RunPython(R"py(
		from strata import GamepadAxis, GamepadButton, Input

		assert not Input.is_gamepad_connected() and Input.is_gamepad_connected(1) and not Input.is_gamepad_connected(gamepad=3)
		assert Input.is_gamepad_button_pressed(GamepadButton.A, 1) and Input.is_gamepad_button_just_pressed(GamepadButton.A, gamepad=1)
		assert Input.is_gamepad_button_pressed(GamepadButton.DPAD_LEFT, 1) and not Input.is_gamepad_button_pressed(GamepadButton.B, 1)
		assert not Input.is_gamepad_button_pressed(GamepadButton.A) and not Input.is_gamepad_button_just_released(GamepadButton.A, 1)

		# Gamepads have names while they are connected, and there are MAX_GAMEPADS of them.
		assert Input.gamepad_name(1) == "Pad \u00e9" and Input.gamepad_name() == "" and Input.gamepad_name(gamepad=3) == ""
		assert Input.MAX_GAMEPADS == 4

		# A stick at its rim reports it, one inside its dead zone nothing; triggers rest at -1.
		assert Input.gamepad_axis(GamepadAxis.LEFT_X, 1) == 1 and Input.gamepad_axis(GamepadAxis.LEFT_Y, 1) == 0
		assert Input.gamepad_axis(GamepadAxis.RIGHT_X, 1) == 0
		assert Input.gamepad_axis(GamepadAxis.RIGHT_TRIGGER, 1) == 0.25 and Input.gamepad_axis(GamepadAxis.LEFT_TRIGGER, 1) == -1
		assert Input.gamepad_axis(GamepadAxis.LEFT_X) == 0 and Input.gamepad_axis(GamepadAxis.RIGHT_TRIGGER) == -1
	)py"));

	Input::TransitionFrame();
	state.Buttons[Gamepad::ButtonA] = false;
	Input::SetGamepadState(1, state);

	CHECK(RunPython(R"py(
		from strata import GamepadButton, Input

		assert Input.is_gamepad_button_just_released(GamepadButton.A, 1) and not Input.is_gamepad_button_pressed(GamepadButton.A, 1)
		assert Input.is_gamepad_button_pressed(GamepadButton.DPAD_LEFT, 1) and not Input.is_gamepad_button_just_pressed(GamepadButton.DPAD_LEFT, 1)
	)py"));

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE_METHOD(InputFixture, "Scripts name keys, buttons and axes with the enumerations of strata", "[scripting][bindings][input]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	CHECK(RunPython(R"py(
		import enum
		import strata
		from strata import GamepadAxis, GamepadButton, Input, Key, MouseButton
		from strata_tests import check_raises

		for kind in (Key, MouseButton, GamepadButton, GamepadAxis):
			assert issubclass(kind, enum.IntEnum) and kind.__module__ == "strata" and kind.__doc__
			assert getattr(strata, kind.__name__) is kind
		assert len(Key) == 120 and len(MouseButton) == 8 and len(GamepadButton) == 15 and len(GamepadAxis) == 6
		assert (Key.SPACE, Key.A, Key.D0, Key.F25, Key.KP_ENTER, Key.MENU) == (32, 65, 48, 314, 335, 348)
		assert (MouseButton.LEFT, MouseButton.RIGHT, MouseButton.MIDDLE, MouseButton.BUTTON_7) == (0, 1, 2, 7)
		assert (GamepadButton.A, GamepadButton.DPAD_LEFT) == (0, 14) and (GamepadAxis.LEFT_X, GamepadAxis.RIGHT_TRIGGER) == (0, 5)
		assert repr(Key.ESCAPE) == "<Key.ESCAPE: 256>"

		check_raises(ValueError, "1000 is not one of strata.Key", Input.is_key_pressed, 1000)
		check_raises(ValueError, "-1 is not one of strata.Key", Input.is_key_just_pressed, -1)
		check_raises(ValueError, "33 is not one of strata.Key", Input.is_key_just_released, 33)
		check_raises(ValueError, "8 is not one of strata.MouseButton", Input.is_mouse_button_pressed, 8)
		check_raises(ValueError, "15 is not one of strata.GamepadButton", Input.is_gamepad_button_pressed, 15)
		check_raises(ValueError, "6 is not one of strata.GamepadAxis", Input.gamepad_axis, 6)
		check_raises(ValueError, "gamepads are numbered from 0 to 3, not 4", Input.is_gamepad_connected, 4)
		check_raises(ValueError, "gamepads are numbered from 0 to 3, not 4", Input.gamepad_name, 4)
		check_raises(ValueError, "gamepads are numbered from 0 to 3, not -1", Input.gamepad_axis, GamepadAxis.LEFT_X, -1)
		check_raises(ValueError, "gamepads are numbered from 0 to 3, not 9", Input.is_gamepad_button_just_pressed, GamepadButton.A, 9)
		check_raises(TypeError, None, Input.is_key_pressed, "W")
		check_raises(TypeError, None, Input)
	)py"));

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE_METHOD(InputFixture, "Scripts read no input while input is off", "[scripting][bindings][input]")
{
	const ScopedScriptEngine engine;

	Send<KeyPressedEvent>(Key::Space);
	Input::SetEnabled(false);

	CHECK(RunPython(R"py(
		from strata import Input, Key

		assert not Input.is_key_pressed(Key.SPACE) and not Input.is_key_just_pressed(Key.SPACE)
	)py"));
}
