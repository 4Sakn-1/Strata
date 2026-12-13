#include "stpch.h"
#include "Strata/Core/GamepadSlots.h"

#include <algorithm>

namespace Strata {

	GamepadSlots::GamepadSlots()
	{
		m_Devices.fill(NoDevice);
	}

	void GamepadSlots::Update(std::span<const int> devices)
	{
		for (int& device : m_Devices)
		{
			if (device != NoDevice && std::find(devices.begin(), devices.end(), device) == devices.end())
				device = NoDevice;
		}

		for (const int device : devices)
		{
			if (device < 0 || std::find(m_Devices.begin(), m_Devices.end(), device) != m_Devices.end())
				continue;

			const auto free = std::find(m_Devices.begin(), m_Devices.end(), NoDevice);
			if (free == m_Devices.end())
				return;
			*free = device;
		}
	}

	int GamepadSlots::GetDevice(int slot) const
	{
		if (slot < 0 || slot >= Gamepad::MaxGamepads)
			return NoDevice;
		return m_Devices[(size_t)slot];
	}

}
