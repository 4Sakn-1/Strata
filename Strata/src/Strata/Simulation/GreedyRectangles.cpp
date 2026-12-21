#include "stpch.h"
#include "Strata/Simulation/GreedyRectangles.h"

#include <bit>

namespace Strata {

	void GreedyRectangles::Cover(std::span<uint64_t> rows, int32_t originX, int32_t originY, std::vector<CellRect>& rects)
	{
		const size_t height = rows.size();
		for (size_t y = 0; y < height; y++)
		{
			while (rows[y] != 0)
			{
				const int32_t start = std::countr_zero(rows[y]);
				const int32_t length = std::countr_one(rows[y] >> start);
				const uint64_t run = length == 64 ? ~uint64_t(0) : ((uint64_t(1) << length) - 1) << start;
				// The cells on either side of the run, which a row below must not have set.
				uint64_t sides = 0;
				if (start > 0)
					sides |= uint64_t(1) << (start - 1);
				if (start + length < 64)
					sides |= uint64_t(1) << (start + length);

				size_t bottom = y + 1;
				while (bottom < height && (rows[bottom] & (run | sides)) == run)
				{
					rows[bottom] &= ~run;
					bottom++;
				}
				rows[y] &= ~run;
				rects.push_back({ originX + start, originY + (int32_t)y, length, (int32_t)(bottom - y) });
			}
		}
	}

}
