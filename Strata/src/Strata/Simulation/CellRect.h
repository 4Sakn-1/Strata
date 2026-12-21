#pragma once

#include <algorithm>
#include <cstdint>

namespace Strata {

	/// A rectangle of cells of a MaterialWorld: the cells from (X, Y) on, Width to the right
	/// and Height down. A rectangle without width or height holds no cells.
	struct CellRect
	{
		int32_t X = 0;
		int32_t Y = 0;
		int32_t Width = 0;
		int32_t Height = 0;

		bool IsEmpty() const { return Width <= 0 || Height <= 0; }
		bool Contains(int32_t x, int32_t y) const { return x >= X && y >= Y && x - X < Width && y - Y < Height; }
		/// How many cells it holds.
		int64_t GetArea() const { return IsEmpty() ? 0 : (int64_t)Width * Height; }

		/// The cells that both rectangles hold, empty when they hold none together.
		CellRect Intersect(const CellRect& other) const
		{
			const int64_t left = std::max<int64_t>(X, other.X);
			const int64_t top = std::max<int64_t>(Y, other.Y);
			const int64_t right = std::min<int64_t>((int64_t)X + Width, (int64_t)other.X + other.Width);
			const int64_t bottom = std::min<int64_t>((int64_t)Y + Height, (int64_t)other.Y + other.Height);
			if (right <= left || bottom <= top)
				return {};
			return { (int32_t)left, (int32_t)top, (int32_t)(right - left), (int32_t)(bottom - top) };
		}

		bool operator==(const CellRect&) const = default;
	};

}
