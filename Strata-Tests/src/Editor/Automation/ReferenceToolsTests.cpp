#include "Editor/Automation/AutomationTestUtils.h"

#include <Strata/Core/EmbeddedResources.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cstdint>
#include <span>
#include <string>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;

TEST_CASE("Agents read the whole scripting API", "[editor][automation]")
{
	AutomationFixture fixture;
	const std::span<const uint8_t> stub = EmbeddedResources::Get("Scripting/strata.pyi");
	const std::string text = fixture.CallForText("get_scripting_api");
	CHECK(text == std::string((const char*)stub.data(), stub.size()));
	CHECK_THAT(text, ContainsSubstring("class Script"));
}
