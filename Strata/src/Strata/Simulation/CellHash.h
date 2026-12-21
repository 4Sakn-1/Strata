#pragma once

#include <cstdint>

namespace Strata {

	/// The randomness of a MaterialWorld: hashes of the seed, the step and the position of a
	/// cell, so that what happens to a cell depends on nothing else, the threads that simulate
	/// it least of all. The results are the same on every platform.
	class CellHash
	{
	public:
		/// Mixes the bits of @p value so that every bit of the result depends on all of them.
		static constexpr uint32_t Mix(uint32_t value)
		{
			// The integer hash known as lowbias32, which is in the public domain.
			value ^= value >> 16;
			value *= 0x7feb352du;
			value ^= value >> 15;
			value *= 0x846ca68bu;
			value ^= value >> 16;
			return value;
		}

		/// A key of 32 bits made of one of 64, such as a seed.
		static constexpr uint32_t Key(uint64_t value)
		{
			return Mix((uint32_t)value ^ Mix((uint32_t)(value >> 32) ^ 0x9e3779b9u));
		}

		/// The key of a row of cells under @p key.
		static constexpr uint32_t Row(uint32_t key, int32_t y)
		{
			return Mix((uint32_t)y ^ key);
		}

		/// The hash of a cell in the row that @p rowKey names.
		static constexpr uint32_t Cell(uint32_t rowKey, int32_t x)
		{
			return Mix((uint32_t)x * 0x9e3779b1u ^ rowKey);
		}
	};

}
