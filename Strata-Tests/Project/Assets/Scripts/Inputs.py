"""Checks the keyboard, the mouse and the gamepads as scripts see them, and shows them."""

import os

import strata
from strata import CursorMode, GamepadAxis, GamepadButton, Input, Key, MouseButton, Script, Text, Vec2

from Scripts.Checks import Check, raises


def numbers(vector):
    """A vector as text that reads the same on every computer."""
    return ", ".join(f"{part:g}" for part in vector)


class InputCheck(Check):
    """Asks everything that Input answers. Nobody has to press anything for that: the
    readout of the scene shows what is pressed."""

    def on_update(self, timestep):
        if self.finished:
            return

        for key in Key:
            assert isinstance(Input.is_key_pressed(key), bool)
            assert isinstance(Input.is_key_just_pressed(key), bool)
            assert isinstance(Input.is_key_just_released(key), bool)
        for button in MouseButton:
            assert isinstance(Input.is_mouse_button_pressed(button), bool)
            assert isinstance(Input.is_mouse_button_just_pressed(button), bool)
            assert isinstance(Input.is_mouse_button_just_released(button), bool)
        for vector in (Input.mouse_position(), Input.mouse_delta(), Input.mouse_scroll()):
            assert isinstance(vector, Vec2)
        assert isinstance(Input.typed_text(), str)

        # The first gamepad is the one that is asked about unless another is named.
        assert Input.is_gamepad_connected() == Input.is_gamepad_connected(0)
        for gamepad in range(Input.MAX_GAMEPADS):
            connected = Input.is_gamepad_connected(gamepad)
            name = Input.gamepad_name(gamepad)
            assert isinstance(name, str) and (connected or name == "")
            for button in GamepadButton:
                pressed = Input.is_gamepad_button_pressed(button, gamepad)
                assert isinstance(pressed, bool) and (connected or not pressed)
                assert isinstance(Input.is_gamepad_button_just_pressed(button, gamepad), bool)
                assert isinstance(Input.is_gamepad_button_just_released(button, gamepad), bool)
            for axis in GamepadAxis:
                assert -1 <= Input.gamepad_axis(axis, gamepad) <= 1

        # Codes are numbers as well, as long as they are those of a key or a button.
        assert Input.is_key_pressed(int(Key.SPACE)) == Input.is_key_pressed(Key.SPACE)
        assert raises(ValueError, Input.is_key_pressed, 1)
        assert raises(ValueError, Input.is_mouse_button_pressed, 99)
        assert raises(ValueError, Input.is_gamepad_button_pressed, 99)
        assert raises(ValueError, Input.gamepad_axis, 99)
        assert raises(ValueError, Input.is_gamepad_connected, -1)
        assert raises(ValueError, Input.gamepad_axis, GamepadAxis.LEFT_X, 1000)
        assert raises(ValueError, Input.gamepad_name, Input.MAX_GAMEPADS)
        assert raises(TypeError, Input.is_key_pressed, "A")

        # The game starts with the normal cursor and keeps the one it asks for. It gives the
        # normal one back, for those who play the project.
        assert strata.cursor_mode() is CursorMode.NORMAL
        strata.set_cursor_mode(CursorMode.HIDDEN)
        assert strata.cursor_mode() is CursorMode.HIDDEN
        strata.set_cursor_mode(CursorMode.LOCKED)
        assert strata.cursor_mode() is CursorMode.LOCKED
        assert raises(TypeError, strata.set_cursor_mode, 1)
        strata.set_cursor_mode(CursorMode.NORMAL)

        # The project plays in a window, as its settings say, and could fill the screen. It
        # asks for its window again in the same frame, which the window follows only then.
        assert strata.is_fullscreen() is False
        strata.set_fullscreen(True)
        assert strata.is_fullscreen() is True
        strata.set_fullscreen(False)
        assert strata.is_fullscreen() is False

        # Saved games go into the data directory named after the game, which is only made
        # when a game writes into it.
        assert os.path.basename(strata.data_directory()) == "Features"
        self.finish()


class InputReadout(Script):
    """Writes what is pressed, where the mouse is and what the first gamepad does into the
    text of its entity, a line for each, for people and for tests to read."""

    def on_create(self):
        self.typed = ""

    def on_update(self, timestep):
        held = [key.name for key in Key if Input.is_key_pressed(key)]
        down = [key.name for key in Key if Input.is_key_just_pressed(key)]
        up = [key.name for key in Key if Input.is_key_just_released(key)]
        buttons = [button.name for button in MouseButton if Input.is_mouse_button_pressed(button)]
        clicked = [button.name for button in MouseButton if Input.is_mouse_button_just_pressed(button)]
        let_go = [button.name for button in MouseButton if Input.is_mouse_button_just_released(button)]
        # What was typed stays, so that it can be read: the last characters of it.
        self.typed = (self.typed + Input.typed_text())[-16:]

        lines = [
            f"Keys: {' '.join(held) or '-'} | down: {' '.join(down) or '-'} | up: {' '.join(up) or '-'}",
            f"Mouse: {numbers(Input.mouse_position())} | moved: {numbers(Input.mouse_delta())}"
            f" | scrolled: {numbers(Input.mouse_scroll())}",
            f"Buttons: {' '.join(buttons) or '-'} | down: {' '.join(clicked) or '-'} | up: {' '.join(let_go) or '-'}",
            f"Typed: {self.typed or '-'}",
            self.gamepad_line(),
        ]
        self.entity.get_component(Text).text = "\n".join(lines)

    def gamepad_line(self):
        if not Input.is_gamepad_connected():
            return "Gamepad: -"

        held = [button.name for button in GamepadButton if Input.is_gamepad_button_pressed(button)]
        down = [button.name for button in GamepadButton if Input.is_gamepad_button_just_pressed(button)]
        up = [button.name for button in GamepadButton if Input.is_gamepad_button_just_released(button)]
        # The axes that are not where they rest: sticks rest at 0, and triggers at -1.
        triggers = (GamepadAxis.LEFT_TRIGGER, GamepadAxis.RIGHT_TRIGGER)
        axes = [f"{axis.name} {Input.gamepad_axis(axis):g}" for axis in GamepadAxis
            if Input.gamepad_axis(axis) != (-1 if axis in triggers else 0)]
        return (f"Gamepad: {' '.join(held) or '-'} | down: {' '.join(down) or '-'} | up: {' '.join(up) or '-'}"
            f" | {' '.join(axes) or '-'} | {Input.gamepad_name() or '-'}")
