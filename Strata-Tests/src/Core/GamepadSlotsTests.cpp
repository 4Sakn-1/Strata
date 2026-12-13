#include <Strata/Core/GamepadSlots.h>

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace Strata;

namespace {

	// The devices in the slots, from the first slot to the last.
	std::vector<int> GetDevices(const GamepadSlots& slots)
	{
		std::vector<int> devices;
		for (int slot = 0; slot < Gamepad::MaxGamepads; slot++)
			devices.push_back(slots.GetDevice(slot));
		return devices;
	}

	constexpr int None = GamepadSlots::NoDevice;

}

TEST_CASE("Gamepads take the lowest free numbers and keep them while they are connected", "[core][input][gamepad]")
{
	static_assert(Gamepad::MaxGamepads == 4);
	GamepadSlots slots;
	CHECK(GetDevices(slots) == std::vector<int>{ None, None, None, None });

	// The first gamepad is 0, whatever number the system gives its device, as when a joystick
	// without a gamepad mapping comes first.
	slots.Update(std::vector<int>{ 3 });
	CHECK(GetDevices(slots) == std::vector<int>{ 3, None, None, None });

	// Others follow in the order of the system.
	slots.Update(std::vector<int>{ 1, 3, 7 });
	CHECK(GetDevices(slots) == std::vector<int>{ 3, 1, 7, None });

	// One that goes leaves a gap that the others do not close: they keep their numbers.
	slots.Update(std::vector<int>{ 3, 7 });
	CHECK(GetDevices(slots) == std::vector<int>{ 3, None, 7, None });

	// The next takes the gap, even with a lower number of the system than another.
	slots.Update(std::vector<int>{ 0, 3, 7 });
	CHECK(GetDevices(slots) == std::vector<int>{ 3, 0, 7, None });

	// A device that goes and comes back is a new gamepad, which takes the lowest free number.
	slots.Update(std::vector<int>{ 0, 7 });
	slots.Update(std::vector<int>{ 0, 2, 3, 7 });
	CHECK(GetDevices(slots) == std::vector<int>{ 2, 0, 7, 3 });

	// Without devices every slot is free.
	slots.Update(std::vector<int>{});
	CHECK(GetDevices(slots) == std::vector<int>{ None, None, None, None });
}

TEST_CASE("Gamepads beyond the last number wait until one is free", "[core][input][gamepad]")
{
	GamepadSlots slots;
	slots.Update(std::vector<int>{ 0, 1, 2, 3, 4, 5 });
	CHECK(GetDevices(slots) == std::vector<int>{ 0, 1, 2, 3 });

	slots.Update(std::vector<int>{ 0, 2, 3, 4, 5 });
	CHECK(GetDevices(slots) == std::vector<int>{ 0, 4, 2, 3 });

	// Devices listed twice or below 0 take no slot, and slots out of range have no device.
	slots.Update(std::vector<int>{ -1, 6, 6 });
	CHECK(GetDevices(slots) == std::vector<int>{ 6, None, None, None });
	CHECK(slots.GetDevice(-1) == None);
	CHECK(slots.GetDevice(Gamepad::MaxGamepads) == None);
}
