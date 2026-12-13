#include "TestUtils.h"

#include <Strata/Core/UUID.h>

#include <catch2/catch_test_macros.hpp>

#include <unordered_map>
#include <unordered_set>

using namespace Strata;

TEST_CASE("UUID generates unique, valid identifiers", "[core][uuid]")
{
	std::unordered_set<uint64_t> seen;
	for (int i = 0; i < 10000; i++)
	{
		const UUID uuid;
		REQUIRE(uuid.IsValid());
		REQUIRE(seen.insert((uint64_t)uuid).second);
	}
}

TEST_CASE("UUID wraps explicit values", "[core][uuid]")
{
	const UUID uuid(1234567890123456789ull);
	CHECK((uint64_t)uuid == 1234567890123456789ull);
	CHECK(uuid.IsValid());
	CHECK(uuid.ToString() == "1234567890123456789");

	const UUID copy = uuid;
	CHECK(copy == uuid);
}

TEST_CASE("UUID null value is reserved", "[core][uuid]")
{
	CHECK_FALSE(UUID::Null().IsValid());
	CHECK((uint64_t)UUID::Null() == 0);
	CHECK(UUID::Null().ToString() == "0");
}

TEST_CASE("UUID can be used as a hash map key", "[core][uuid]")
{
	std::unordered_map<UUID, int> map;
	const UUID a, b;
	map[a] = 1;
	map[b] = 2;

	CHECK(map.size() == 2);
	CHECK(map.at(a) == 1);
	CHECK(map.at(b) == 2);
	CHECK(map.find(UUID(42)) == map.end());
}
