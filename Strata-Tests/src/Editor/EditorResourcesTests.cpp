#include "TestUtils.h"

#include <Editor/EditorResources.h>
#include <Strata/Core/EmbeddedResources.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <span>
#include <string>

using namespace Strata;
using namespace Strata::Tests;

TEST_CASE("The editor has the fonts of its terminal compiled in", "[editor][resources]")
{
	for (const std::string name : { "Fonts/DejaVuSansMono.ttf", "Fonts/DejaVuSansMono-Bold.ttf", "Fonts/NotoSansSymbols2-Regular.ttf" })
	{
		INFO(name);
		REQUIRE(EditorResources::Exists(name));
		const std::span<const uint8_t> font = EditorResources::Get(name);
		// TrueType files start with the version 1.0 of the format.
		REQUIRE(font.size() > 4);
		CHECK(font[0] == 0x00);
		CHECK(font[1] == 0x01);
		CHECK(font[2] == 0x00);
		CHECK(font[3] == 0x00);

		// The engine, which games contain, does not have them.
		CHECK_FALSE(EmbeddedResources::Exists(name));
	}
}

TEST_CASE("Resources that the editor does not have are refused", "[editor][resources]")
{
	CHECK_FALSE(EditorResources::Exists("Fonts/Missing.ttf"));
	// Names match exactly.
	CHECK_FALSE(EditorResources::Exists("fonts/dejavusansmono.ttf"));
	CHECK_FALSE(EditorResources::Exists(""));
	CHECK_THROWS_AS(EditorResources::Get("Fonts/Missing.ttf"), AssertionException);
}
