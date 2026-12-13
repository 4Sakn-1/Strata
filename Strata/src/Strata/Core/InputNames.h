#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace Strata {

	/// A code of the input, such as that of a key, with the name that scripts (strata.Key,
	/// strata.MouseButton and the like) and tools know it by.
	struct InputName
	{
		std::string_view Name;
		uint16_t Code = 0;
	};

	/// The names of the keys, the buttons of the mouse and the buttons and axes of gamepads:
	/// "LEFT", "SPACE", "KP_ENTER". Keys are named as on a US layout. Every code of a kind has
	/// one name, in capitals, and every name one code.
	class InputNames
	{
	public:
		/// Every key of Key with its name, such as "SPACE" and "KP_ENTER".
		static std::span<const InputName> GetKeys();
		/// Every button of the mouse with its name: "LEFT", "RIGHT", "MIDDLE" and "BUTTON_3"
		/// to "BUTTON_7".
		static std::span<const InputName> GetMouseButtons();
		/// Every button of Gamepad::Button with its name, such as "A" and "DPAD_UP".
		static std::span<const InputName> GetGamepadButtons();
		/// Every axis of Gamepad::Axis with its name, such as "LEFT_X" and "RIGHT_TRIGGER".
		static std::span<const InputName> GetGamepadAxes();

		/// The code that @p name names among @p names, spelled as it is there, or no value.
		static std::optional<uint16_t> FindCode(std::span<const InputName> names, std::string_view name);
		/// The name of @p code among @p names, or empty when it has none.
		static std::string_view FindName(std::span<const InputName> names, uint16_t code);
	};

}
