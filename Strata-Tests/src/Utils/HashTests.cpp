#include <Strata/Utils/Hash.h>

#include <catch2/catch_test_macros.hpp>

#include <string_view>
#include <vector>

using namespace Strata;

namespace {

	std::span<const uint8_t> Bytes(std::string_view text)
	{
		return std::span<const uint8_t>((const uint8_t*)text.data(), text.size());
	}

}

TEST_CASE("Crc32 matches the standard checksum", "[utils][hash]")
{
	// The check value every CRC-32 implementation is verified against.
	CHECK(Hash::Crc32(Bytes("123456789")) == 0xCBF43926u);
	CHECK(Hash::Crc32(Bytes("The quick brown fox jumps over the lazy dog")) == 0x414FA339u);
	CHECK(Hash::Crc32({}) == 0u);
	CHECK(Hash::Crc32(Bytes("a")) == 0xE8B7BE43u);
}

TEST_CASE("Crc32 can be continued over several blocks", "[utils][hash]")
{
	const uint32_t whole = Hash::Crc32(Bytes("123456789"));

	uint32_t crc = Hash::Crc32(Bytes("1234"));
	crc = Hash::Crc32(Bytes("56789"), crc);
	CHECK(crc == whole);

	// An empty block changes nothing.
	CHECK(Hash::Crc32({}, whole) == whole);
}

TEST_CASE("Crc32 notices a single changed bit", "[utils][hash]")
{
	std::vector<uint8_t> data(4096);
	for (size_t i = 0; i < data.size(); i++)
		data[i] = (uint8_t)(i * 31 + 7);

	const uint32_t original = Hash::Crc32(data);
	data[1234] ^= 0x10;
	CHECK(Hash::Crc32(data) != original);
}
