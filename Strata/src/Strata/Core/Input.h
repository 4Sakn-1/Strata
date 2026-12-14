#pragma once

#include "Strata/Core/GamepadCodes.h"
#include "Strata/Core/KeyCodes.h"
#include "Strata/Core/MouseCodes.h"

#include <glm/glm.hpp>

#include <array>
#include <optional>
#include <string>

namespace Strata {

	class Event;

	/// Snapshot of one gamepad using the standard (Xbox-style) layout.
	struct GamepadState
	{
		bool Connected = false;
		/// What the system calls the gamepad, such as the name of its model, in UTF-8.
		std::string Name = {};
		std::array<bool, Gamepad::ButtonCount> Buttons = {};
		/// Stick axes rest at 0; trigger axes rest at -1.
		std::array<float, Gamepad::AxisCount> Axes = { 0.0f, 0.0f, 0.0f, 0.0f, -1.0f, -1.0f };
	};

	/// Polled keyboard, mouse and gamepad state.
	///
	/// The state is derived from the event stream rather than read from the operating system,
	/// so real input, automated tests and AI-driven sessions all go through the same path:
	/// whoever produces events (a window or an automation script) calls Input::OnEvent.
	///
	/// "Just pressed" and "just released" queries are true for exactly one frame.
	class Input
	{
	public:
		/// True while @p key is held down.
		static bool IsKeyPressed(KeyCode key);
		/// True only during the frame in which @p key went down.
		static bool IsKeyJustPressed(KeyCode key);
		/// True only during the frame in which @p key was released.
		static bool IsKeyJustReleased(KeyCode key);

		/// True while @p button is held down.
		static bool IsMouseButtonPressed(MouseCode button);
		/// True only during the frame in which @p button went down.
		static bool IsMouseButtonJustPressed(MouseCode button);
		/// True only during the frame in which @p button was released.
		static bool IsMouseButtonJustReleased(MouseCode button);

		/// Cursor position in pixels, relative to the top-left corner of the game viewport.
		static glm::vec2 GetMousePosition();
		/// The horizontal part of GetMousePosition.
		static float GetMouseX();
		/// The vertical part of GetMousePosition, which grows downwards.
		static float GetMouseY();
		/// Cursor movement since the previous frame, in viewport pixels.
		static glm::vec2 GetMouseDelta();
		/// Scroll wheel movement accumulated during this frame.
		static glm::vec2 GetMouseScroll();

		/// UTF-8 text typed during this frame.
		static const std::string& GetTypedText();

		/// Whether @p gamepad is connected, or held in place of its device (SetGamepadHeld). A
		/// disabled Input reports it as well: it is no input.
		static bool IsGamepadConnected(int gamepad = 0);
		/// What the system calls @p gamepad, or what is held in its place, while it is
		/// connected; empty otherwise. A disabled Input reports it as well, as it does the
		/// connection.
		static std::string GetGamepadName(int gamepad = 0);
		/// True while @p button is held down on @p gamepad.
		static bool IsGamepadButtonPressed(GamepadButtonCode button, int gamepad = 0);
		/// True only during the frame in which @p button went down on @p gamepad.
		static bool IsGamepadButtonJustPressed(GamepadButtonCode button, int gamepad = 0);
		/// True only during the frame in which @p button was released on @p gamepad.
		static bool IsGamepadButtonJustReleased(GamepadButtonCode button, int gamepad = 0);
		/// Axis value in the range [-1, 1]; triggers rest at -1. A stick reports 0 on both of its
		/// axes while it is less than the dead zone away from its middle, and beyond that how far
		/// it is between the dead zone and its rim, in its direction: it moves on from 0 without
		/// a jump, and never further than 1 from its middle.
		static float GetGamepadAxis(GamepadAxisCode axis, int gamepad = 0);

		// -- Engine facing ------------------------------------------------------------------

		/// Updates the state from a window or synthesized event. Does not mark it handled.
		static void OnEvent(Event& e);
		/// Holds @p key down, or lets go of it, for something other than the keyboard, such as
		/// a tool that gives a game its input. A held key stays down when the window loses the
		/// focus, which lets go of the keys of the keyboard, until this or a release lets go of
		/// it. Pressing and letting go count as for events. A key at or past Key::Count is a
		/// mistake of the caller.
		static void SetKeyHeld(KeyCode key, bool held);
		/// Like SetKeyHeld, for a button of the mouse, which has to be below Mouse::Count.
		static void SetMouseButtonHeld(MouseCode button, bool held);
		/// Replaces the state of a gamepad as its device reports it, deriving button transitions
		/// from the previous state. While SetGamepadHeld holds a state in place of the device,
		/// the gamepad reports that one.
		static void SetGamepadState(int gamepad, const GamepadState& state);
		/// Holds @p state for @p gamepad in place of what its device reports, for something
		/// other than the gamepad, such as a tool that gives a game its input, or lets go of
		/// what is held with no state, after which the gamepad reports its device again. The
		/// device goes on reporting to SetGamepadState meanwhile, unheard. Buttons go down and
		/// up as for SetGamepadState. A gamepad that is not from 0 to Gamepad::MaxGamepads - 1
		/// is a mistake of the caller.
		static void SetGamepadHeld(int gamepad, const std::optional<GamepadState>& state);
		/// Ends the current frame: clears one-frame transitions, deltas and typed text.
		/// Called by the application after all layers have updated, and by code that starts
		/// something which should hear nothing of the frame before, as the editor does for a
		/// game that starts.
		static void TransitionFrame();
		/// Clears all input state, as if no key or button had ever been touched.
		static void Reset();
		/// Has the next position of the mouse only establish where it is, as the first one
		/// does, rather than count as a movement. Windows call it when they put the cursor
		/// back where it was as they let go of a locked one, which is no movement of the mouse.
		static void RestartMousePosition();

		/// Maps window cursor coordinates to viewport coordinates:
		/// viewport = (window - offset) * scale. Used by the editor's game viewport and by
		/// runtimes that present the game at a different size than they render it.
		static void SetMouseTransform(const glm::vec2& offset, const glm::vec2& scale);
		/// Like SetMouseTransform, but the cursor stays where it is in the viewport and its
		/// position in the window moves along, which is no motion of the mouse: for a cursor
		/// that something other than the window moves for a while, such as a tool that gives a
		/// game its input. A cursor that has not moved yet stays where it is too, and its first
		/// move is still no motion. Both parts of @p scale have to be other than zero.
		static void SetMouseTransformKeepingPosition(const glm::vec2& offset, const glm::vec2& scale);
		/// While disabled every query reports "nothing pressed", except for what SetHeldInputHeard
		/// has it report still. The state keeps tracking events.
		static void SetEnabled(bool enabled);
		/// Whether the queries report the devices (SetEnabled). On at first and after Reset.
		static bool IsEnabled();
		/// Has a disabled Input still report the keys and the mouse buttons that SetKeyHeld and
		/// SetMouseButtonHeld hold, press and let go, and the buttons and the axes of the
		/// gamepads that SetGamepadHeld holds, but none of the keys and the buttons of the
		/// devices, nor the axes of their gamepads: for a game that hears what the tools that
		/// give it input hold, its release included, whatever else it hears. Off at first and
		/// after Reset.
		static void SetHeldInputHeard(bool heard);
		/// Whether a disabled Input still reports what is held (SetHeldInputHeard).
		static bool IsHeldInputHeard();

		/// How far from its middle a stick reports 0 (GetGamepadAxis), kept from 0 to 0.95.
		static void SetGamepadDeadZone(float deadZone);
	};

}
