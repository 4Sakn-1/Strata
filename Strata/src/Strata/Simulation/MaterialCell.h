#pragma once

#include "Strata/Simulation/MaterialTable.h"

#include <cstdint>
#include <type_traits>

namespace Strata {

	/// One cell of a MaterialWorld: four bytes, copied as they are when the cell moves, and
	/// stored as they are in the chunks of the world, so that chunks can be written to files
	/// and read back without conversion.
	///
	/// An empty cell is all zero: every byte of a cell whose material is 0 is 0.
	struct MaterialCell
	{
		/// How many shades a material is drawn in (see MaterialDefinition::ColorVariation).
		static constexpr uint8_t ShadeCount = 16;

		/// Bits of Flags that the steps of the simulation use to move every cell at most once
		/// a step. Cells that are written from outside have none.
		static constexpr uint8_t MovedFlag = 1 << 0;
		static constexpr uint8_t ParityFlag = 1 << 1;

		MaterialId Material = 0;
		/// Which of the ShadeCount shades of its material the cell is drawn in.
		uint8_t Shade = 0;
		/// What is left of the hardness of a breakable solid; 0 for everything else.
		uint8_t Health = 0;
		uint8_t Flags = 0;

		bool operator==(const MaterialCell&) const = default;
	};

	static_assert(sizeof(MaterialCell) == 4 && std::is_trivially_copyable_v<MaterialCell>);

}
