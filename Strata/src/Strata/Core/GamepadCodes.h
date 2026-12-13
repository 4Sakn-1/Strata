#pragma once

#include <cstdint>

namespace Strata {

	using GamepadButtonCode = uint8_t;
	using GamepadAxisCode = uint8_t;

	namespace Gamepad {

		/// Maximum number of gamepads tracked at once.
		inline constexpr int MaxGamepads = 4;
		/// How close to 0 a stick reports 0, unless Input::SetGamepadDeadZone says otherwise.
		inline constexpr float DefaultDeadZone = 0.15f;

		// Standard (Xbox-style) layout. Values match the GLFW gamepad mapping.
		/// The buttons of a gamepad, named as on an Xbox controller.
		enum Button : GamepadButtonCode
		{
			ButtonA               = 0,
			ButtonB               = 1,
			ButtonX               = 2,
			ButtonY               = 3,
			ButtonLeftBumper      = 4,
			ButtonRightBumper     = 5,
			ButtonBack            = 6,
			ButtonStart           = 7,
			ButtonGuide           = 8,
			ButtonLeftThumb       = 9,
			ButtonRightThumb      = 10,
			ButtonDPadUp          = 11,
			ButtonDPadRight       = 12,
			ButtonDPadDown        = 13,
			ButtonDPadLeft        = 14,

			/// One past the highest button code.
			ButtonCount           = 15
		};

		// Sticks range from -1 to 1 (Y is positive downwards); triggers from -1 (released) to 1.
		/// The axes of a gamepad: its two sticks and its two triggers.
		enum Axis : GamepadAxisCode
		{
			AxisLeftX             = 0,
			AxisLeftY             = 1,
			AxisRightX            = 2,
			AxisRightY            = 3,
			AxisLeftTrigger       = 4,
			AxisRightTrigger      = 5,

			/// One past the highest axis code.
			AxisCount             = 6
		};

	}

}
