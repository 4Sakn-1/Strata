#include "stpch.h"
#include "Strata/Utils/Hash.h"

namespace Strata {

	namespace {

		constexpr std::array<uint32_t, 256> c_Crc32Table = []
		{
			std::array<uint32_t, 256> table = {};
			for (uint32_t i = 0; i < 256; i++)
			{
				uint32_t value = i;
				for (int bit = 0; bit < 8; bit++)
					value = (value & 1) ? (0xEDB88320u ^ (value >> 1)) : (value >> 1);
				table[i] = value;
			}
			return table;
		}();

	}

	uint32_t Hash::Crc32(std::span<const uint8_t> data, uint32_t seed)
	{
		uint32_t crc = ~seed;
		for (const uint8_t byte : data)
			crc = c_Crc32Table[(crc ^ byte) & 0xFF] ^ (crc >> 8);
		return ~crc;
	}

}
