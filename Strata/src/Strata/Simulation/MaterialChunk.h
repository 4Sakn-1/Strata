#pragma once

#include "Strata/Simulation/CellRect.h"
#include "Strata/Simulation/MaterialCell.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace Strata {

	/// Cells of a chunk of a MaterialWorld, given by their first and last column and row within
	/// the chunk, both included. Empty when the last column comes before the first.
	struct ChunkArea
	{
		int16_t MinX = 0;
		int16_t MinY = 0;
		int16_t MaxX = -1;
		int16_t MaxY = -1;

		bool IsEmpty() const { return MaxX < MinX; }
		int32_t GetWidth() const { return IsEmpty() ? 0 : MaxX - MinX + 1; }
		int32_t GetHeight() const { return IsEmpty() ? 0 : MaxY - MinY + 1; }

		void Clear() { *this = {}; }

		/// Grows the area to hold the cells from (@p minX, @p minY) to (@p maxX, @p maxY), which
		/// lie within the chunk.
		void Include(int32_t minX, int32_t minY, int32_t maxX, int32_t maxY)
		{
			if (IsEmpty())
			{
				*this = { (int16_t)minX, (int16_t)minY, (int16_t)maxX, (int16_t)maxY };
				return;
			}
			MinX = (int16_t)std::min<int32_t>(MinX, minX);
			MinY = (int16_t)std::min<int32_t>(MinY, minY);
			MaxX = (int16_t)std::max<int32_t>(MaxX, maxX);
			MaxY = (int16_t)std::max<int32_t>(MaxY, maxY);
		}

		void Include(const ChunkArea& other)
		{
			if (!other.IsEmpty())
				Include(other.MinX, other.MinY, other.MaxX, other.MaxY);
		}
	};

	/// A square of cells of a MaterialWorld, which the world allocates when something is
	/// written into it and frees once it is empty again.
	///
	/// The cells are stored row by row from the top, as they are: a chunk can be written to a
	/// file and read back without conversion.
	struct MaterialChunk
	{
		/// How many cells wide and high a chunk is.
		static constexpr int32_t Size = 64;
		static constexpr int32_t SizeShift = 6;
		static constexpr int32_t CellCount = Size * Size;

		std::array<MaterialCell, CellCount> Cells{};

		/// The cells that may move in the step being simulated, and those that may move in the
		/// next: around the cells that changed.
		ChunkArea Current;
		ChunkArea Next;
		/// How many cells are not empty.
		uint32_t FilledCells = 0;
		/// Whether the chunk is in the list of the world of chunks with cells for the next step.
		bool Waking = false;

		/// The rectangles that cover the blocking cells, in cells of the world, and whether they
		/// have to be made again because blocking cells changed since.
		std::vector<CellRect> CollisionRects;
		bool CollisionStale = true;

		static_assert(Size == 1 << SizeShift);
	};

}
