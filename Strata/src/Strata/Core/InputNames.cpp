#include "stpch.h"
#include "Strata/Core/InputNames.h"

#include "Strata/Core/GamepadCodes.h"
#include "Strata/Core/KeyCodes.h"
#include "Strata/Core/MouseCodes.h"

#include <algorithm>

namespace Strata {

	namespace {

		constexpr InputName c_Keys[] = {
			{ "SPACE", Key::Space }, { "APOSTROPHE", Key::Apostrophe }, { "COMMA", Key::Comma }, { "MINUS", Key::Minus },
			{ "PERIOD", Key::Period }, { "SLASH", Key::Slash },
			{ "D0", Key::D0 }, { "D1", Key::D1 }, { "D2", Key::D2 }, { "D3", Key::D3 }, { "D4", Key::D4 },
			{ "D5", Key::D5 }, { "D6", Key::D6 }, { "D7", Key::D7 }, { "D8", Key::D8 }, { "D9", Key::D9 },
			{ "SEMICOLON", Key::Semicolon }, { "EQUAL", Key::Equal },
			{ "A", Key::A }, { "B", Key::B }, { "C", Key::C }, { "D", Key::D }, { "E", Key::E }, { "F", Key::F }, { "G", Key::G },
			{ "H", Key::H }, { "I", Key::I }, { "J", Key::J }, { "K", Key::K }, { "L", Key::L }, { "M", Key::M }, { "N", Key::N },
			{ "O", Key::O }, { "P", Key::P }, { "Q", Key::Q }, { "R", Key::R }, { "S", Key::S }, { "T", Key::T }, { "U", Key::U },
			{ "V", Key::V }, { "W", Key::W }, { "X", Key::X }, { "Y", Key::Y }, { "Z", Key::Z },
			{ "LEFT_BRACKET", Key::LeftBracket }, { "BACKSLASH", Key::Backslash }, { "RIGHT_BRACKET", Key::RightBracket },
			{ "GRAVE_ACCENT", Key::GraveAccent }, { "WORLD_1", Key::World1 }, { "WORLD_2", Key::World2 },
			{ "ESCAPE", Key::Escape }, { "ENTER", Key::Enter }, { "TAB", Key::Tab }, { "BACKSPACE", Key::Backspace },
			{ "INSERT", Key::Insert }, { "DELETE", Key::Delete }, { "RIGHT", Key::Right }, { "LEFT", Key::Left },
			{ "DOWN", Key::Down }, { "UP", Key::Up }, { "PAGE_UP", Key::PageUp }, { "PAGE_DOWN", Key::PageDown },
			{ "HOME", Key::Home }, { "END", Key::End }, { "CAPS_LOCK", Key::CapsLock }, { "SCROLL_LOCK", Key::ScrollLock },
			{ "NUM_LOCK", Key::NumLock }, { "PRINT_SCREEN", Key::PrintScreen }, { "PAUSE", Key::Pause },
			{ "F1", Key::F1 }, { "F2", Key::F2 }, { "F3", Key::F3 }, { "F4", Key::F4 }, { "F5", Key::F5 }, { "F6", Key::F6 },
			{ "F7", Key::F7 }, { "F8", Key::F8 }, { "F9", Key::F9 }, { "F10", Key::F10 }, { "F11", Key::F11 }, { "F12", Key::F12 },
			{ "F13", Key::F13 }, { "F14", Key::F14 }, { "F15", Key::F15 }, { "F16", Key::F16 }, { "F17", Key::F17 },
			{ "F18", Key::F18 }, { "F19", Key::F19 }, { "F20", Key::F20 }, { "F21", Key::F21 }, { "F22", Key::F22 },
			{ "F23", Key::F23 }, { "F24", Key::F24 }, { "F25", Key::F25 },
			{ "KP_0", Key::KP0 }, { "KP_1", Key::KP1 }, { "KP_2", Key::KP2 }, { "KP_3", Key::KP3 }, { "KP_4", Key::KP4 },
			{ "KP_5", Key::KP5 }, { "KP_6", Key::KP6 }, { "KP_7", Key::KP7 }, { "KP_8", Key::KP8 }, { "KP_9", Key::KP9 },
			{ "KP_DECIMAL", Key::KPDecimal }, { "KP_DIVIDE", Key::KPDivide }, { "KP_MULTIPLY", Key::KPMultiply },
			{ "KP_SUBTRACT", Key::KPSubtract }, { "KP_ADD", Key::KPAdd }, { "KP_ENTER", Key::KPEnter }, { "KP_EQUAL", Key::KPEqual },
			{ "LEFT_SHIFT", Key::LeftShift }, { "LEFT_CONTROL", Key::LeftControl }, { "LEFT_ALT", Key::LeftAlt },
			{ "LEFT_SUPER", Key::LeftSuper }, { "RIGHT_SHIFT", Key::RightShift }, { "RIGHT_CONTROL", Key::RightControl },
			{ "RIGHT_ALT", Key::RightAlt }, { "RIGHT_SUPER", Key::RightSuper }, { "MENU", Key::Menu }
		};

		constexpr InputName c_MouseButtons[] = {
			{ "LEFT", Mouse::ButtonLeft }, { "RIGHT", Mouse::ButtonRight }, { "MIDDLE", Mouse::ButtonMiddle },
			{ "BUTTON_3", Mouse::Button3 }, { "BUTTON_4", Mouse::Button4 }, { "BUTTON_5", Mouse::Button5 },
			{ "BUTTON_6", Mouse::Button6 }, { "BUTTON_7", Mouse::Button7 }
		};

		constexpr InputName c_GamepadButtons[] = {
			{ "A", Gamepad::ButtonA }, { "B", Gamepad::ButtonB }, { "X", Gamepad::ButtonX }, { "Y", Gamepad::ButtonY },
			{ "LEFT_BUMPER", Gamepad::ButtonLeftBumper }, { "RIGHT_BUMPER", Gamepad::ButtonRightBumper },
			{ "BACK", Gamepad::ButtonBack }, { "START", Gamepad::ButtonStart }, { "GUIDE", Gamepad::ButtonGuide },
			{ "LEFT_THUMB", Gamepad::ButtonLeftThumb }, { "RIGHT_THUMB", Gamepad::ButtonRightThumb },
			{ "DPAD_UP", Gamepad::ButtonDPadUp }, { "DPAD_RIGHT", Gamepad::ButtonDPadRight },
			{ "DPAD_DOWN", Gamepad::ButtonDPadDown }, { "DPAD_LEFT", Gamepad::ButtonDPadLeft }
		};

		constexpr InputName c_GamepadAxes[] = {
			{ "LEFT_X", Gamepad::AxisLeftX }, { "LEFT_Y", Gamepad::AxisLeftY }, { "RIGHT_X", Gamepad::AxisRightX },
			{ "RIGHT_Y", Gamepad::AxisRightY }, { "LEFT_TRIGGER", Gamepad::AxisLeftTrigger }, { "RIGHT_TRIGGER", Gamepad::AxisRightTrigger }
		};

		static_assert(std::size(c_MouseButtons) == Mouse::Count, "Every mouse button has a name");
		static_assert(std::size(c_GamepadButtons) == Gamepad::ButtonCount, "Every gamepad button has a name");
		static_assert(std::size(c_GamepadAxes) == Gamepad::AxisCount, "Every gamepad axis has a name");

	}

	std::span<const InputName> InputNames::GetKeys()
	{
		return c_Keys;
	}

	std::span<const InputName> InputNames::GetMouseButtons()
	{
		return c_MouseButtons;
	}

	std::span<const InputName> InputNames::GetGamepadButtons()
	{
		return c_GamepadButtons;
	}

	std::span<const InputName> InputNames::GetGamepadAxes()
	{
		return c_GamepadAxes;
	}

	std::optional<uint16_t> InputNames::FindCode(std::span<const InputName> names, std::string_view name)
	{
		const auto found = std::find_if(names.begin(), names.end(), [name](const InputName& entry) { return entry.Name == name; });
		if (found == names.end())
			return std::nullopt;
		return found->Code;
	}

	std::string_view InputNames::FindName(std::span<const InputName> names, uint16_t code)
	{
		const auto found = std::find_if(names.begin(), names.end(), [code](const InputName& entry) { return entry.Code == code; });
		return found == names.end() ? std::string_view() : found->Name;
	}

}
