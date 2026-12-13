#include "TestUtils.h"

#include <Strata/Core/GamepadCodes.h>
#include <Strata/Core/InputNames.h>
#include <Strata/Core/KeyCodes.h>
#include <Strata/Core/MouseCodes.h>

#include <catch2/catch_test_macros.hpp>

#include <set>
#include <span>
#include <string>

using namespace Strata;

namespace {

	// Every name and every code of @p names is there once, every name is in capitals and
	// digits and underscores, and each finds the other.
	void CheckNames(std::span<const InputName> names, uint16_t count)
	{
		std::set<std::string_view> seenNames;
		std::set<uint16_t> seenCodes;
		for (const InputName& entry : names)
		{
			INFO("The name is " << std::string(entry.Name));
			CHECK(seenNames.insert(entry.Name).second);
			CHECK(seenCodes.insert(entry.Code).second);
			CHECK(entry.Code < count);
			REQUIRE_FALSE(entry.Name.empty());
			for (const char c : entry.Name)
				CHECK(((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'));

			CHECK(InputNames::FindCode(names, entry.Name) == entry.Code);
			CHECK(InputNames::FindName(names, entry.Code) == entry.Name);
		}
	}

}

TEST_CASE("Every code of the input has one name, and every name one code", "[core][input][inputnames]")
{
	CheckNames(InputNames::GetKeys(), Key::Count);
	CheckNames(InputNames::GetMouseButtons(), Mouse::Count);
	CheckNames(InputNames::GetGamepadButtons(), Gamepad::ButtonCount);
	CheckNames(InputNames::GetGamepadAxes(), Gamepad::AxisCount);

	// Buttons and axes are all named: their codes count up from 0.
	CHECK(InputNames::GetMouseButtons().size() == Mouse::Count);
	CHECK(InputNames::GetGamepadButtons().size() == Gamepad::ButtonCount);
	CHECK(InputNames::GetGamepadAxes().size() == Gamepad::AxisCount);
}

TEST_CASE("Keys and buttons are found by the names that scripts know them by", "[core][input][inputnames]")
{
	CHECK(InputNames::FindCode(InputNames::GetKeys(), "LEFT") == Key::Left);
	CHECK(InputNames::FindCode(InputNames::GetKeys(), "SPACE") == Key::Space);
	CHECK(InputNames::FindCode(InputNames::GetKeys(), "A") == Key::A);
	CHECK(InputNames::FindCode(InputNames::GetKeys(), "D0") == Key::D0);
	CHECK(InputNames::FindCode(InputNames::GetKeys(), "KP_ENTER") == Key::KPEnter);
	CHECK(InputNames::FindCode(InputNames::GetKeys(), "LEFT_CONTROL") == Key::LeftControl);
	CHECK(InputNames::FindCode(InputNames::GetMouseButtons(), "LEFT") == Mouse::ButtonLeft);
	CHECK(InputNames::FindCode(InputNames::GetMouseButtons(), "BUTTON_7") == Mouse::Button7);
	CHECK(InputNames::FindCode(InputNames::GetGamepadButtons(), "DPAD_UP") == Gamepad::ButtonDPadUp);
	CHECK(InputNames::FindCode(InputNames::GetGamepadAxes(), "RIGHT_TRIGGER") == Gamepad::AxisRightTrigger);

	// Names are spelled as they are, and what names nothing finds nothing.
	CHECK_FALSE(InputNames::FindCode(InputNames::GetKeys(), "left").has_value());
	CHECK_FALSE(InputNames::FindCode(InputNames::GetKeys(), "Left").has_value());
	CHECK_FALSE(InputNames::FindCode(InputNames::GetKeys(), "").has_value());
	CHECK_FALSE(InputNames::FindCode(InputNames::GetKeys(), "LEFT ").has_value());
	CHECK_FALSE(InputNames::FindCode(InputNames::GetMouseButtons(), "SPACE").has_value());
	CHECK(InputNames::FindName(InputNames::GetKeys(), Key::Count).empty());
	CHECK(InputNames::FindName(InputNames::GetKeys(), 0).empty());
}
