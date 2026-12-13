#pragma once

#include "Strata/Core/GamepadCodes.h"

#include <array>
#include <span>

namespace Strata {

	/// Gives the gamepads of the system the numbers that games know them by, from 0 to
	/// Gamepad::MaxGamepads - 1. A gamepad keeps its number while it stays connected, and one
	/// that connects takes the lowest number that is free, so that the first gamepad is 0
	/// whatever devices the system counts before it. Gamepads beyond the last number wait
	/// until one is free.
	class GamepadSlots
	{
	public:
		/// The device of the system that no slot has.
		static constexpr int NoDevice = -1;

		GamepadSlots();

		/// Takes on the devices that are gamepads now, in the order of the system: the slots of
		/// those that are gone are freed first, then those that are new take the free ones.
		/// Devices are numbers of the system from 0, each listed once.
		void Update(std::span<const int> devices);
		/// The device in @p slot, or NoDevice. A slot that is not from 0 to
		/// Gamepad::MaxGamepads - 1 has none.
		int GetDevice(int slot) const;
	private:
		std::array<int, Gamepad::MaxGamepads> m_Devices;
	};

}
