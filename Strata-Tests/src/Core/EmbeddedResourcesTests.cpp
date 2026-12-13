#include "TestUtils.h"

#include <Strata/Core/EmbeddedResources.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using namespace Strata;

TEST_CASE("EmbeddedResources exposes the built-in font", "[core][resources]")
{
	REQUIRE(EmbeddedResources::Exists("Fonts/Roboto-Medium.ttf"));

	const std::span<const uint8_t> font = EmbeddedResources::Get("Fonts/Roboto-Medium.ttf");
	REQUIRE(font.size() > 100000);

	// TrueType files start with the version tag 0x00010000.
	CHECK(font[0] == 0x00);
	CHECK(font[1] == 0x01);
	CHECK(font[2] == 0x00);
	CHECK(font[3] == 0x00);
}

TEST_CASE("EmbeddedResources handles unknown names", "[core][resources]")
{
	CHECK_FALSE(EmbeddedResources::Exists("Fonts/Missing.ttf"));
	CHECK(EmbeddedResources::Get("Fonts/Missing.ttf").empty());
	CHECK_FALSE(EmbeddedResources::Exists(""));
	// Names are case sensitive on every platform.
	CHECK_FALSE(EmbeddedResources::Exists("fonts/roboto-medium.ttf"));
}

TEST_CASE("EmbeddedResources lists its contents sorted", "[core][resources]")
{
	const std::vector<std::string> names = EmbeddedResources::List();
	REQUIRE_FALSE(names.empty());
	CHECK(std::is_sorted(names.begin(), names.end()));
	CHECK(std::find(names.begin(), names.end(), "Fonts/Roboto-Medium.ttf") != names.end());

	for (const std::string& name : names)
	{
		INFO(name);
		CHECK(EmbeddedResources::Exists(name));
		CHECK_FALSE(EmbeddedResources::Get(name).empty());
	}
}
