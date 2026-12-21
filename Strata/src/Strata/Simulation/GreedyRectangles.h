#pragma once

#include "Strata/Simulation/CellRect.h"

#include <cstdint>
#include <span>
#include <vector>

namespace Strata {

	/// Covers the set cells of a grid of up to 64 columns with few rectangles that do not
	/// overlap: every run of set cells in a row is merged with the rows below it for as long as
	/// they have the same run, neither shorter nor longer, which keeps wide rows under narrow
	/// ones whole.
	class GreedyRectangles
	{
	public:
		/// Appends rectangles to @p rects that together cover exactly the cells whose bits are set
		/// in @p rows, one row of up to 64 cells a value from the top, bit 0 the left cell. The
		/// cell of bit x in row y is the cell (@p originX + x, @p originY + y). Clears the rows.
		static void Cover(std::span<uint64_t> rows, int32_t originX, int32_t originY, std::vector<CellRect>& rects);
	};

}
