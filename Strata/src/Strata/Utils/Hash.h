#pragma once

#include <cstdint>
#include <span>

namespace Strata {

	/// Hash functions whose results are the same on every platform and in every version of the
	/// engine, so they can be stored in files.
	class Hash
	{
	public:
		/// CRC-32 as used by zip and PNG. Pass an earlier result as @p seed to continue the
		/// checksum over more data.
		static uint32_t Crc32(std::span<const uint8_t> data, uint32_t seed = 0);
	};

}
