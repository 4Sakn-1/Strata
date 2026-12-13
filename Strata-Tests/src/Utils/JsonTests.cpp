#include "TestUtils.h"

#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <thread>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	Json ParseOrFail(std::string_view text)
	{
		Json value;
		std::string error;
		REQUIRE(JsonUtils::Parse(text, value, error));
		return value;
	}

	enum class Fruit
	{
		Apple = 0, Banana, Cherry
	};

	constexpr std::pair<Fruit, std::string_view> c_FruitNames[] = {
		{ Fruit::Apple, "Apple" },
		{ Fruit::Banana, "Banana" },
		{ Fruit::Cherry, "Cherry" }
	};

}

TEST_CASE("JSON text is parsed without throwing", "[utils][json]")
{
	Json value;
	std::string error = "stale";

	SECTION("valid text")
	{
		REQUIRE(JsonUtils::Parse(R"({ "Name": "Player", "Lives": 3 })", value, error));
		CHECK(error.empty());
		CHECK(value["Name"] == "Player");
		CHECK(value["Lives"] == 3);
	}

	SECTION("invalid text reports where it went wrong")
	{
		REQUIRE_FALSE(JsonUtils::Parse(R"({ "Name": "Player", )", value, error));
		CHECK_FALSE(error.empty());
		CHECK(value.is_null());

		CHECK_FALSE(JsonUtils::Parse("", value, error));
		CHECK_FALSE(JsonUtils::Parse("not json", value, error));
		CHECK_FALSE(JsonUtils::Parse("{} trailing", value, error));
	}

	SECTION("invalid UTF-8 is rejected")
	{
		CHECK_FALSE(JsonUtils::Parse("\"\xC3\x28\"", value, error));
	}
}

TEST_CASE("JSON objects keep the order of their members", "[utils][json]")
{
	Json value;
	value["Zebra"] = 1;
	value["Apple"] = 2;
	value["Mango"] = 3;

	const std::string text = JsonUtils::ToString(value);
	CHECK(text == "{\n  \"Zebra\": 1,\n  \"Apple\": 2,\n  \"Mango\": 3\n}\n");

	// And reading keeps it too.
	CHECK(JsonUtils::ToString(ParseOrFail(text)) == text);
}

TEST_CASE("JSON getters fall back on missing or mistyped members", "[utils][json]")
{
	const Json object = ParseOrFail(R"({
		"Flag": true,
		"Count": 42,
		"Negative": -7,
		"Ratio": 0.25,
		"Name": "Strata",
		"Position": [1, 2.5],
		"Scale": [1, 2, 3],
		"Color": [0.1, 0.2, 0.3, 0.4],
		"Fraction": 1.5,
		"Huge": 1e30,
		"Short": [1, 2],
		"Mixed": [1, "two", 3],
		"Nothing": null
	})");

	SECTION("present members")
	{
		CHECK(JsonUtils::GetBool(object, "Flag", false));
		CHECK(JsonUtils::GetInt(object, "Count", 0) == 42);
		CHECK(JsonUtils::GetInt(object, "Negative", 0) == -7);
		CHECK(JsonUtils::GetFloat(object, "Ratio", 0.0f) == 0.25f);
		CHECK(JsonUtils::GetFloat(object, "Count", 0.0f) == 42.0f);
		CHECK(JsonUtils::GetString(object, "Name") == "Strata");
		CHECK(JsonUtils::GetVec2(object, "Position", {}) == glm::vec2(1.0f, 2.5f));
		CHECK(JsonUtils::GetVec3(object, "Scale", {}) == glm::vec3(1.0f, 2.0f, 3.0f));
		CHECK(JsonUtils::GetVec4(object, "Color", {}) == glm::vec4(0.1f, 0.2f, 0.3f, 0.4f));
	}

	SECTION("missing members")
	{
		CHECK(JsonUtils::GetBool(object, "Missing", true));
		CHECK(JsonUtils::GetInt(object, "Missing", -1) == -1);
		CHECK(JsonUtils::GetFloat(object, "Missing", 1.5f) == 1.5f);
		CHECK(JsonUtils::GetString(object, "Missing", "fallback") == "fallback");
		CHECK(JsonUtils::GetString(object, "Missing").empty());
		CHECK(JsonUtils::GetVec2(object, "Missing", { 7.0f, 8.0f }) == glm::vec2(7.0f, 8.0f));
		CHECK(JsonUtils::Find(object, "Missing") == nullptr);
		CHECK_FALSE(JsonUtils::GetUUID(object, "Missing").IsValid());
	}

	SECTION("members of the wrong type")
	{
		CHECK(JsonUtils::GetBool(object, "Count", false) == false);
		CHECK(JsonUtils::GetInt(object, "Name", 5) == 5);
		CHECK(JsonUtils::GetInt(object, "Flag", 5) == 5);
		CHECK(JsonUtils::GetFloat(object, "Name", 2.0f) == 2.0f);
		CHECK(JsonUtils::GetFloat(object, "Nothing", 2.0f) == 2.0f);
		CHECK(JsonUtils::GetString(object, "Count", "x") == "x");
		CHECK(JsonUtils::GetVec3(object, "Short", { 9.0f, 9.0f, 9.0f }) == glm::vec3(9.0f));
		CHECK(JsonUtils::GetVec3(object, "Mixed", { 9.0f, 9.0f, 9.0f }) == glm::vec3(9.0f));
		CHECK(JsonUtils::GetVec2(object, "Name", { 9.0f, 9.0f }) == glm::vec2(9.0f));
	}

	SECTION("integers that are not integers")
	{
		CHECK(JsonUtils::GetInt(object, "Fraction", 5) == 5);
		CHECK(JsonUtils::GetInt(object, "Huge", 5) == 5);
	}

	SECTION("numbers a float cannot hold")
	{
		const Json numbers = ParseOrFail(R"({
			"Large": 1e30,
			"TooLarge": 1e300,
			"TooSmall": -1e300,
			"Position": [1, 1e300],
			"Tiny": 1e-300
		})");

		CHECK(JsonUtils::GetFloat(numbers, "Large", 2.0f) == 1e30f);
		CHECK(JsonUtils::GetFloat(numbers, "TooLarge", 2.0f) == 2.0f);

		// Numbers that round to the largest float are that float, its short form included,
		// which is a little larger; from halfway to the next power of two they round to
		// infinity and are refused.
		const Json edges = ParseOrFail(R"({
			"Short": 3.4028235e38,
			"Below": 3.40282356e38,
			"Beyond": 3.4028236e38,
			"ShortNegative": -3.4028235e38,
			"BeyondNegative": -3.4028236e38
		})");
		CHECK(JsonUtils::GetFloat(edges, "Short", 2.0f) == std::numeric_limits<float>::max());
		CHECK(JsonUtils::GetFloat(edges, "Below", 2.0f) == std::numeric_limits<float>::max());
		CHECK(JsonUtils::GetFloat(edges, "Beyond", 2.0f) == 2.0f);
		CHECK(JsonUtils::GetFloat(edges, "ShortNegative", 2.0f) == std::numeric_limits<float>::lowest());
		CHECK(JsonUtils::GetFloat(edges, "BeyondNegative", 2.0f) == 2.0f);
		CHECK(JsonUtils::GetFloat(numbers, "TooSmall", 2.0f) == 2.0f);
		CHECK(JsonUtils::GetVec2(numbers, "Position", { 7.0f, 8.0f }) == glm::vec2(7.0f, 8.0f));

		// Too close to zero to tell apart from it: that is zero, not an error.
		CHECK(JsonUtils::GetFloat(numbers, "Tiny", 2.0f) == 0.0f);

		// Numbers that did not come from a file can be anything.
		Json computed;
		computed["NotANumber"] = std::numeric_limits<double>::quiet_NaN();
		computed["Infinite"] = std::numeric_limits<double>::infinity();
		CHECK(JsonUtils::GetFloat(computed, "NotANumber", 2.0f) == 2.0f);
		CHECK(JsonUtils::GetFloat(computed, "Infinite", 2.0f) == 2.0f);
		CHECK(JsonUtils::GetInt(computed, "NotANumber", 5) == 5);
		CHECK(JsonUtils::GetInt(computed, "Infinite", 5) == 5);
	}

	SECTION("numbers outside the range the caller accepts")
	{
		CHECK(JsonUtils::GetInt(object, "Count", 5, 0, 100) == 42);
		CHECK(JsonUtils::GetInt(object, "Count", 5, 42, 42) == 42);
		CHECK(JsonUtils::GetInt(object, "Count", 5, 43, 100) == 5);
		CHECK(JsonUtils::GetInt(object, "Count", 5, 0, 41) == 5);
		CHECK(JsonUtils::GetInt(object, "Negative", 5, -10, 10) == -7);
		CHECK(JsonUtils::GetInt(object, "Negative", 5, 0, 10) == 5);
		CHECK(JsonUtils::GetInt(object, "Fraction", 5, 0, 10) == 5);
		CHECK(JsonUtils::GetInt(object, "Huge", 5, 0, std::numeric_limits<int>::max()) == 5);
		CHECK(JsonUtils::GetInt(object, "Name", 5, 0, 10) == 5);

		CHECK(JsonUtils::GetFloat(object, "Ratio", 9.0f, 0.0f, 1.0f) == 0.25f);
		CHECK(JsonUtils::GetFloat(object, "Ratio", 9.0f, 0.25f, 0.25f) == 0.25f);
		CHECK(JsonUtils::GetFloat(object, "Ratio", 9.0f, 0.5f, 1.0f) == 9.0f);
		CHECK(JsonUtils::GetFloat(object, "Ratio", 9.0f, 0.0f, 0.125f) == 9.0f);
		CHECK(JsonUtils::GetFloat(object, "Count", 9.0f, 0.0f, 100.0f) == 42.0f);
		CHECK(JsonUtils::GetFloat(object, "Huge", 9.0f, 0.0f, 1.0f) == 9.0f);
		CHECK(JsonUtils::GetFloat(object, "Name", 9.0f, 0.0f, 1.0f) == 9.0f);

		// A missing member is not checked against anything: the fallback is the caller's.
		CHECK(JsonUtils::GetInt(object, "Missing", -1, 0, 10) == -1);
		CHECK(JsonUtils::GetFloat(object, "Missing", 9.0f, 0.0f, 1.0f) == 9.0f);
	}

	SECTION("values that are not objects")
	{
		const Json array = Json::array({ 1, 2, 3 });
		CHECK(JsonUtils::Find(array, "Count") == nullptr);
		CHECK(JsonUtils::GetInt(array, "Count", 3) == 3);
		CHECK(JsonUtils::GetInt(Json(), "Count", 3) == 3);
		CHECK(JsonUtils::GetString(Json("text"), "Count", "x") == "x");
	}
}

TEST_CASE("JSON masks are read as unsigned 32-bit numbers", "[utils][json]")
{
	const Json object = ParseOrFail(R"({
		"Zero": 0,
		"One": 1,
		"All": 4294967295,
		"Written": 4294967295.0,
		"TooLarge": 4294967296,
		"Negative": -1,
		"Fraction": 2.5,
		"Huge": 1e30,
		"Text": "255",
		"Flag": true,
		"Nothing": null
	})");
	const ScopedWarningCounter warnings;

	SECTION("every value from 0 to the largest")
	{
		CHECK(JsonUtils::GetUInt32(object, "Zero", 7) == 0);
		CHECK(JsonUtils::GetUInt32(object, "One", 7) == 1);
		CHECK(JsonUtils::GetUInt32(object, "All", 7) == std::numeric_limits<uint32_t>::max());
		CHECK(JsonUtils::GetUInt32(object, "Written", 7) == std::numeric_limits<uint32_t>::max());
		CHECK(JsonUtils::GetUInt32(object, "Missing", 7) == 7);
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("other values keep the fallback and say why")
	{
		for (const char* key : { "TooLarge", "Negative", "Fraction", "Huge", "Text", "Flag", "Nothing" })
		{
			INFO(key);
			CHECK(JsonUtils::GetUInt32(object, key, 7) == 7);
		}
		CHECK(warnings.GetWarningCount() == 7);

		JsonUtils::GetUInt32(object, "Negative", 7);
		CHECK(warnings.GetLastWarning() == "'Negative' is -1, not a whole number from 0 to 4294967295; the default is used");
	}

	SECTION("numbers that did not come from a file")
	{
		Json computed;
		computed["NotANumber"] = std::numeric_limits<double>::quiet_NaN();
		computed["Infinite"] = std::numeric_limits<double>::infinity();
		computed["Unsigned"] = uint64_t(1) << 40;
		CHECK(JsonUtils::GetUInt32(computed, "NotANumber", 7) == 7);
		CHECK(JsonUtils::GetUInt32(computed, "Infinite", 7) == 7);
		CHECK(JsonUtils::GetUInt32(computed, "Unsigned", 7) == 7);
		CHECK(warnings.GetWarningCount() == 3);
	}

	SECTION("what is written is read back")
	{
		Json written;
		written["Mask"] = uint32_t(0xA5A5A5A5);
		CHECK(JsonUtils::GetUInt32(ParseOrFail(JsonUtils::ToString(written)), "Mask", 7) == 0xA5A5A5A5);
	}
}

TEST_CASE("JSON floats are written with the digits that matter", "[utils][json]")
{
	CHECK(JsonUtils::FromFloat(0.1f).dump() == "0.1");
	CHECK(JsonUtils::FromFloat(1.0f).dump() == "1.0");
	CHECK(JsonUtils::FromFloat(-2.5f).dump() == "-2.5");
	CHECK(JsonUtils::FromFloat(0.0f).dump() == "0.0");
	CHECK(JsonUtils::FromFloat(1280.0f).dump() == "1280.0");
	CHECK(JsonUtils::FromVec3({ 0.1f, 0.2f, 0.3f }).dump() == "[0.1,0.2,0.3]");
	CHECK(JsonUtils::FromVec2({ 1.5f, -4.0f }).dump() == "[1.5,-4.0]");
	CHECK(JsonUtils::FromVec4({ 1.0f, 0.5f, 0.25f, 0.125f }).dump() == "[1.0,0.5,0.25,0.125]");

	// The same digits on every platform, also where they are few or many.
	CHECK(JsonUtils::FromFloat(3.14159274f).dump() == "3.1415927");
	CHECK(JsonUtils::FromFloat(16777216.0f).dump() == "16777216.0");
	CHECK(JsonUtils::FromFloat(-0.0f).dump() == "-0.0");
	CHECK(JsonUtils::FromFloat(1e20f).dump() == "1e+20");
	CHECK(JsonUtils::FromFloat(1e-20f).dump() == "1e-20");
	CHECK(JsonUtils::FromFloat(std::numeric_limits<float>::denorm_min()).dump() == "1e-45");
	CHECK(JsonUtils::FromFloat(std::numeric_limits<float>::max()).dump() == "3.4028235e+38");
	CHECK(JsonUtils::FromFloat(std::numeric_limits<float>::lowest()).dump() == "-3.4028235e+38");

	SECTION("every float reads back exactly")
	{
		const float values[] = {
			0.0f, -0.0f, 0.1f, -0.1f, 1.0f / 3.0f, 3.14159274f, 1e-20f, 6.02214076e23f, 16777217.0f, 1e20f,
			std::numeric_limits<float>::min(), std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest(),
			std::numeric_limits<float>::denorm_min(), std::numeric_limits<float>::epsilon()
		};

		for (const float value : values)
		{
			CAPTURE(value);
			Json object;
			object["Value"] = JsonUtils::FromFloat(value);

			const Json reloaded = ParseOrFail(JsonUtils::ToString(object));
			const float result = JsonUtils::GetFloat(reloaded, "Value", 12345.0f);

			// Bit for bit, which also tells negative zero from zero.
			CHECK(std::memcmp(&result, &value, sizeof(float)) == 0);
		}
	}

	SECTION("a sweep of floats reads back exactly")
	{
		// Deterministic pseudo-random bit patterns across the whole range of float.
		uint32_t bits = 0x12345678u;
		for (int i = 0; i < 20000; i++)
		{
			bits = bits * 1664525u + 1013904223u;

			float value = 0.0f;
			std::memcpy(&value, &bits, sizeof(float));
			if (!std::isfinite(value))
				continue;

			Json object;
			object["Value"] = JsonUtils::FromFloat(value);

			const Json reloaded = ParseOrFail(JsonUtils::ToString(object));
			const float result = JsonUtils::GetFloat(reloaded, "Value", 12345.0f);
			if (std::memcmp(&result, &value, sizeof(float)) != 0)
				FAIL("The float with the bits " << bits << " was written as " << object["Value"].dump() << " and read back differently");
		}
	}

	SECTION("values JSON cannot express become null")
	{
		CHECK(JsonUtils::FromFloat(std::numeric_limits<float>::quiet_NaN()).is_null());
		CHECK(JsonUtils::FromFloat(std::numeric_limits<float>::infinity()).is_null());
		CHECK(JsonUtils::FromFloat(-std::numeric_limits<float>::infinity()).is_null());

		Json object;
		object["Value"] = JsonUtils::FromFloat(std::numeric_limits<float>::quiet_NaN());
		CHECK(JsonUtils::GetFloat(object, "Value", 1.0f) == 1.0f);
	}
}

TEST_CASE("JSON identifiers survive as strings", "[utils][json]")
{
	// Larger than a double can count exactly: written as a number it would come back changed
	// from tools that read JSON numbers as doubles.
	const UUID id(18446744073709551557ull);

	const Json value = JsonUtils::FromUUID(id);
	REQUIRE(value.is_string());
	CHECK(value == "18446744073709551557");
	CHECK(JsonUtils::ToUUID(value) == id);

	Json object;
	object["ID"] = value;
	CHECK(JsonUtils::GetUUID(object, "ID") == id);

	SECTION("anything else is the null identifier")
	{
		CHECK_FALSE(JsonUtils::ToUUID(Json(12345)).IsValid());
		CHECK_FALSE(JsonUtils::ToUUID(Json("")).IsValid());
		CHECK_FALSE(JsonUtils::ToUUID(Json("12abc")).IsValid());
		CHECK_FALSE(JsonUtils::ToUUID(Json("-5")).IsValid());
		CHECK_FALSE(JsonUtils::ToUUID(Json(" 5")).IsValid());
		CHECK_FALSE(JsonUtils::ToUUID(Json("99999999999999999999999")).IsValid());
		CHECK_FALSE(JsonUtils::ToUUID(Json()).IsValid());

		// Including the null identifier itself, which is not worth a warning.
		const ScopedWarningCounter warnings;
		object["ID"] = JsonUtils::FromUUID(UUID::Null());
		CHECK(object["ID"] == "0");
		CHECK_FALSE(JsonUtils::GetUUID(object, "ID").IsValid());
		CHECK(warnings.GetWarningCount() == 0);
	}
}

TEST_CASE("JSON enumerations are written by name", "[utils][json]")
{
	CHECK(JsonUtils::FromEnum(Fruit::Banana, c_FruitNames) == "Banana");
	CHECK(JsonUtils::FromEnum((Fruit)42, c_FruitNames).is_null());

	const Json object = ParseOrFail(R"({ "Exact": "Cherry", "OtherCase": "bANANA", "Unknown": "Durian", "Number": 1 })");
	const ScopedWarningCounter warnings;

	CHECK(JsonUtils::GetEnum(object, "Exact", c_FruitNames, Fruit::Apple) == Fruit::Cherry);
	CHECK(JsonUtils::GetEnum(object, "OtherCase", c_FruitNames, Fruit::Apple) == Fruit::Banana);
	CHECK(JsonUtils::GetEnum(object, "Missing", c_FruitNames, Fruit::Banana) == Fruit::Banana);
	CHECK(warnings.GetWarningCount() == 0);

	CHECK(JsonUtils::GetEnum(object, "Unknown", c_FruitNames, Fruit::Apple) == Fruit::Apple);
	REQUIRE(warnings.GetWarningCount() == 1);
	CHECK(warnings.GetLastWarning() == "'Unknown' is \"Durian\", not one of Apple, Banana, Cherry; the default is used");

	CHECK(JsonUtils::GetEnum(object, "Number", c_FruitNames, Fruit::Cherry) == Fruit::Cherry);
	CHECK(warnings.GetWarningCount() == 2);
}

TEST_CASE("JSON members that hold objects and arrays are found", "[utils][json]")
{
	const Json object = ParseOrFail(R"({ "Window": { "Width": 800 }, "Entities": [1, 2], "Name": "x" })");
	const ScopedWarningCounter warnings;

	const Json* window = JsonUtils::FindObject(object, "Window");
	REQUIRE(window);
	CHECK(JsonUtils::GetInt(*window, "Width", 0) == 800);

	const Json* entities = JsonUtils::FindArray(object, "Entities");
	REQUIRE(entities);
	CHECK(entities->size() == 2);

	CHECK(JsonUtils::FindObject(object, "Missing") == nullptr);
	CHECK(JsonUtils::FindArray(object, "Missing") == nullptr);
	CHECK(JsonUtils::FindObject(Json::array(), "Window") == nullptr);
	CHECK(warnings.GetWarningCount() == 0);

	// Members of the wrong kind are reported and treated as missing.
	CHECK(JsonUtils::FindObject(object, "Entities") == nullptr);
	CHECK(JsonUtils::FindArray(object, "Window") == nullptr);
	CHECK(JsonUtils::FindArray(object, "Name") == nullptr);
	CHECK(warnings.GetWarningCount() == 3);
}

TEST_CASE("JSON getters warn about members they cannot use", "[utils][json]")
{
	const Json object = ParseOrFail(R"({
		"Rotation": "fast",
		"Count": 1.5,
		"Level": 12,
		"Name": "ok",
		"Tags": ["one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten"],
		"Accent": "Héros"
	})");
	const ScopedWarningCounter warnings;

	SECTION("usable and missing members are not worth a word")
	{
		CHECK(JsonUtils::GetFloat(object, "Missing", 1.0f) == 1.0f);
		CHECK(JsonUtils::GetString(object, "Name") == "ok");
		CHECK_FALSE(JsonUtils::GetUUID(object, "Missing").IsValid());
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("every kind of getter says what it expected")
	{
		CHECK(JsonUtils::GetFloat(object, "Rotation", 1.0f) == 1.0f);
		CHECK(warnings.GetLastWarning() == "'Rotation' is \"fast\", not a number; the default is used");

		CHECK(JsonUtils::GetInt(object, "Count", 3) == 3);
		CHECK(warnings.GetLastWarning() == "'Count' is 1.5, not a whole number; the default is used");

		CHECK(JsonUtils::GetBool(object, "Name", true));
		CHECK(warnings.GetLastWarning() == "'Name' is \"ok\", not true or false; the default is used");

		CHECK(JsonUtils::GetString(object, "Count", "x") == "x");
		CHECK(warnings.GetLastWarning() == "'Count' is 1.5, not text; the default is used");

		CHECK(JsonUtils::GetVec2(object, "Count", { 1.0f, 2.0f }) == glm::vec2(1.0f, 2.0f));
		CHECK(warnings.GetLastWarning() == "'Count' is 1.5, not 2 numbers; the default is used");

		CHECK_FALSE(JsonUtils::GetUUID(object, "Name").IsValid());
		CHECK(warnings.GetLastWarning() == "'Name' is \"ok\", not an identifier; the default is used");

		CHECK(JsonUtils::GetInt(object, "Level", 1, 1, 10) == 1);
		CHECK(warnings.GetLastWarning() == "'Level' is 12, not a whole number from 1 to 10; the default is used");

		CHECK(JsonUtils::GetFloat(object, "Level", 0.5f, 0.0f, 1.0f) == 0.5f);
		CHECK(warnings.GetLastWarning() == "'Level' is 12, not a number from 0 to 1; the default is used");

		CHECK(warnings.GetWarningCount() == 8);
	}

	SECTION("numbers that a float cannot hold are told apart from what is no number")
	{
		const Json numbers = ParseOrFail(R"({
			"Far": 1e39,
			"Corner": [1, -1e39],
			"Scale": [1, 2, 1e300],
			"Color": [1, 1, 1, 1e39],
			"Short": [1e39]
		})");

		const JsonContext request("Request", JsonContext::Problems::Collect);
		CHECK(JsonUtils::GetFloat(numbers, "Far", 1.0f) == 1.0f);
		CHECK(JsonUtils::GetVec2(numbers, "Corner", { 1.0f, 2.0f }) == glm::vec2(1.0f, 2.0f));
		CHECK(JsonUtils::GetVec3(numbers, "Scale", glm::vec3(1.0f)) == glm::vec3(1.0f));
		CHECK(JsonUtils::GetVec4(numbers, "Color", glm::vec4(1.0f)) == glm::vec4(1.0f));
		CHECK(JsonUtils::GetVec2(numbers, "Short", { 1.0f, 2.0f }) == glm::vec2(1.0f, 2.0f));

		const std::string range = "from -3.4028235e+38 to 3.4028235e+38";
		CHECK(request.GetProblems() == std::vector<std::string>{
			"Request: 'Far' is 1e+39, not a number " + range,
			"Request: 'Corner' is [1,-1e+39], not 2 numbers " + range,
			"Request: 'Scale' is [1,2,1e+300], not 3 numbers " + range,
			"Request: 'Color' is [1,1,1,1e+39], not 4 numbers " + range,
			"Request: 'Short' is [1e+39], not 2 numbers" });
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("a context says which file the member is in")
	{
		const JsonContext scene("Scenes/Main.stscene");
		JsonUtils::GetInt(object, "Count", 3);
		CHECK(warnings.GetLastWarning() == "Scenes/Main.stscene: 'Count' is 1.5, not a whole number; the default is used");

		{
			const JsonContext prefab("Prefabs/Enemy.stprefab");
			JsonUtils::GetInt(object, "Count", 3);
			CHECK(warnings.GetLastWarning() == "Prefabs/Enemy.stprefab: 'Count' is 1.5, not a whole number; the default is used");
		}

		// The outer context is back.
		JsonUtils::GetInt(object, "Count", 3);
		CHECK(warnings.GetLastWarning() == "Scenes/Main.stscene: 'Count' is 1.5, not a whole number; the default is used");
	}

	SECTION("a context collects what it is told to, from the contexts inside it as well")
	{
		const JsonContext outer("Request", JsonContext::Problems::Collect);
		CHECK(JsonUtils::GetInt(object, "Count", 3) == 3);
		{
			const JsonContext inner("Request, Transform");
			CHECK(JsonUtils::GetFloat(object, "Rotation", 1.0f) == 1.0f);
			CHECK(inner.GetProblems().empty());
		}
		JsonUtils::WarnUnusable(object, "Level", "a number from 1 to 10");
		JsonUtils::WarnUnusable(object, "Missing", "a number from 1 to 10");

		CHECK(outer.GetProblems() == std::vector<std::string>{
			"Request: 'Count' is 1.5, not a whole number",
			"Request, Transform: 'Rotation' is \"fast\", not a number",
			"Request: 'Level' is 12, not a number from 1 to 10" });
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("a context that collects keeps what is reported inside it")
	{
		const JsonContext scene("Scenes/Main.stscene");
		{
			const JsonContext request("Request", JsonContext::Problems::Collect);
			JsonUtils::GetInt(object, "Count", 3);
			CHECK(request.GetProblems().size() == 1);
		}

		// Outside of it, problems are logged again.
		JsonUtils::GetInt(object, "Count", 3);
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(warnings.GetLastWarning() == "Scenes/Main.stscene: 'Count' is 1.5, not a whole number; the default is used");
	}

	SECTION("contexts belong to the thread that made them")
	{
		const JsonContext request("Request", JsonContext::Problems::Collect);
		std::thread([&object]
		{
			JsonUtils::GetInt(object, "Count", 3);
		}).join();
		CHECK(request.GetProblems().empty());
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(warnings.GetLastWarning() == "'Count' is 1.5, not a whole number; the default is used");
	}

	SECTION("values are quoted the way they are written")
	{
		JsonUtils::GetFloat(object, "Accent", 1.0f);
		CHECK(warnings.GetLastWarning() == "'Accent' is \"H\xC3\xA9ros\", not a number; the default is used");
	}

	SECTION("long values are shortened")
	{
		// The first 48 bytes are enough to find the value in the file.
		JsonUtils::GetFloat(object, "Tags", 1.0f);
		CHECK(warnings.GetLastWarning() == "'Tags' is [\"one\",\"two\",\"three\",\"four\",\"five\",\"six\",\"seven\"..., not a number; the default is used");

		// The cut never lands inside a character: wherever one of four bytes starts, it is
		// quoted whole or not at all.
		const std::string character = "\xF0\x9F\x8E\xAE";
		for (size_t padding = 38; padding <= 50; padding++)
		{
			INFO("Characters in front: " << padding);

			Json text;
			text["Text"] = std::string(padding, 'a') + character + std::string(60, 'b');
			JsonUtils::GetFloat(text, "Text", 1.0f);

			// With the opening quote, the character ends at byte padding + 5.
			std::string quoted = "\"";
			if (padding + 5 <= 48)
				quoted += std::string(padding, 'a') + character + std::string(48 - (padding + 5), 'b');
			else
				quoted += std::string(std::min<size_t>(padding, 47), 'a');

			CHECK(warnings.GetLastWarning() == "'Text' is " + quoted + "..., not a number; the default is used");
		}
	}
}

TEST_CASE("JSON output replaces invalid UTF-8 instead of failing", "[utils][json]")
{
	Json object;
	object["Name"] = std::string("bad \xFF byte");

	const std::string text = JsonUtils::ToString(object);
	CHECK(text.find("bad \xEF\xBF\xBD byte") != std::string::npos);
}

TEST_CASE("JSON output is laid out for reading", "[utils][json]")
{
	Json child;
	child["Color"] = JsonUtils::FromVec3({ 1.0f, 0.5f, 0.25f });
	child["Visible"] = false;

	Json value;
	value["Name"] = "Level";
	value["Size"] = Json::array({ 16, 9 });
	value["Empty"] = Json::array();
	value["Nothing"] = Json::object();
	value["Rows"] = Json::array({ Json::array({ 1, 2 }), Json::array({ 3, 4 }) });
	value["Mixed"] = Json::array({ 1, Json::object({ { "A", true } }), nullptr });
	value["Child"] = child;

	// One member to a line, except for lists of plain values: a position or a color reads
	// best as one line.
	CHECK(JsonUtils::ToString(value) ==
		"{\n"
		"  \"Name\": \"Level\",\n"
		"  \"Size\": [16, 9],\n"
		"  \"Empty\": [],\n"
		"  \"Nothing\": {},\n"
		"  \"Rows\": [\n"
		"    [1, 2],\n"
		"    [3, 4]\n"
		"  ],\n"
		"  \"Mixed\": [\n"
		"    1,\n"
		"    {\n"
		"      \"A\": true\n"
		"    },\n"
		"    null\n"
		"  ],\n"
		"  \"Child\": {\n"
		"    \"Color\": [1.0, 0.5, 0.25],\n"
		"    \"Visible\": false\n"
		"  }\n"
		"}\n");

	// What is not an object ends with a line break as well.
	CHECK(JsonUtils::ToString(Json(5)) == "5\n");
	CHECK(JsonUtils::ToString(Json("text")) == "\"text\"\n");
	CHECK(JsonUtils::ToString(Json()) == "null\n");
	CHECK(JsonUtils::ToString(Json::array()) == "[]\n");
	CHECK(JsonUtils::ToString(Json::object()) == "{}\n");

	// And everything reads back as what it was.
	CHECK(ParseOrFail(JsonUtils::ToString(value)) == value);
}

TEST_CASE("JSON values are written the way the JSON library writes them", "[utils][json]")
{
	// The engine writes most values itself, which is a great deal faster than asking the
	// library for one value at a time. What it writes has to be what the library would.
	const auto writtenByLibrary = [](const Json& value)
	{
		return value.dump(-1, ' ', false, Json::error_handler_t::replace) + "\n";
	};

	SECTION("numbers")
	{
		const double numbers[] = {
			0.0, -0.0, 1.0, -1.0, 0.5, -2.75, 0.1, 1.0 / 3.0, 1280.0, 123456789.0, 0.0001, 0.00001, 1e-7,
			999999999999999.0, -999999999999999.0, 1e15, -1e15, 1e15 + 2.0, 1e16, 9007199254740992.0, 1e22, 1e300,
			std::numeric_limits<double>::max(), std::numeric_limits<double>::lowest(), std::numeric_limits<double>::min(),
			std::numeric_limits<double>::denorm_min(), std::numeric_limits<double>::epsilon(),
			std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()
		};

		for (const double number : numbers)
		{
			CAPTURE(number);
			CHECK(JsonUtils::ToString(Json(number)) == writtenByLibrary(Json(number)));
		}

		const int64_t integers[] = { 0, 1, -1, 42, -42, std::numeric_limits<int64_t>::max(), std::numeric_limits<int64_t>::min() };
		for (const int64_t integer : integers)
		{
			CAPTURE(integer);
			CHECK(JsonUtils::ToString(Json(integer)) == writtenByLibrary(Json(integer)));
		}

		const uint64_t largest = std::numeric_limits<uint64_t>::max();
		CHECK(JsonUtils::ToString(Json(largest)) == "18446744073709551615\n");
		CHECK(JsonUtils::ToString(Json(largest)) == writtenByLibrary(Json(largest)));
	}

	SECTION("a sweep of numbers")
	{
		// Deterministic pseudo-random bit patterns: numbers of every size, and for each a
		// whole number of some size, which is what the engine writes differently.
		uint64_t bits = 0x9E3779B97F4A7C15ull;
		for (int i = 0; i < 20000; i++)
		{
			bits = bits * 6364136223846793005ull + 1442695040888963407ull;

			double number = 0.0;
			std::memcpy(&number, &bits, sizeof(double));

			const double whole = (double)(bits >> ((bits >> 8) % 64)) * ((bits & 1) != 0 ? -1.0 : 1.0);

			for (const double candidate : { number, whole })
			{
				const std::string written = JsonUtils::ToString(Json(candidate));
				if (written != writtenByLibrary(Json(candidate)))
					FAIL("The number with the bits " << bits << " was written as " << written << "and not as " << writtenByLibrary(Json(candidate)));
			}
		}
	}

	SECTION("text")
	{
		const std::string texts[] = {
			"", "plain", "with space", "quote \" inside", "back\\slash", "line\nbreak", "tab\there", std::string("nul\0byte", 8),
			"\x01\x1F", "delete \x7F", "caf\xC3\xA9", "\xF0\x9F\x8E\xAE", "bad \xFF byte", "cut short \xC3", "slash / slash"
		};

		for (const std::string& text : texts)
		{
			CAPTURE(text);
			CHECK(JsonUtils::ToString(Json(text)) == writtenByLibrary(Json(text)));

			// The names of members are text like any other.
			Json object;
			object[text] = 1;
			CHECK(JsonUtils::ToString(object) == "{\n  " + Json(text).dump(-1, ' ', false, Json::error_handler_t::replace) + ": 1\n}\n");
		}
	}

	SECTION("the rest")
	{
		CHECK(JsonUtils::ToString(Json(true)) == writtenByLibrary(Json(true)));
		CHECK(JsonUtils::ToString(Json(false)) == writtenByLibrary(Json(false)));
		CHECK(JsonUtils::ToString(Json(nullptr)) == writtenByLibrary(Json(nullptr)));
	}
}

TEST_CASE("JSON text is not nested deeper than the engine can follow", "[utils][json]")
{
	Json value;
	std::string error;

	const auto nest = [](size_t levels)
	{
		return std::string(levels, '[') + std::string(levels, ']');
	};

	const size_t deepest = (size_t)JsonUtils::MaxDepth;

	SECTION("the deepest text there is")
	{
		REQUIRE(JsonUtils::Parse(nest(deepest), value, error));
		CHECK(error.empty());
		CHECK(value.is_array());

		// Written out and read again, it is what it was.
		CHECK(ParseOrFail(JsonUtils::ToString(value)) == value);
	}

	SECTION("one level more is refused")
	{
		value = 5;
		REQUIRE_FALSE(JsonUtils::Parse(nest(deepest + 1), value, error));
		CHECK(error == "objects and arrays are nested more than 64 levels deep");
		CHECK(value.is_null());
	}

	SECTION("objects count like arrays")
	{
		std::string text;
		for (size_t i = 0; i < deepest; i++)
			text += "{\"A\":";
		text += "1" + std::string(deepest, '}');

		CHECK(JsonUtils::Parse(text, value, error));
		CHECK_FALSE(JsonUtils::Parse("[" + text + "]", value, error));
	}

	SECTION("levels that are closed again do not add up")
	{
		std::string text = "[";
		for (int i = 0; i < 1000; i++)
			text += "[{}], ";
		text += "[]]";

		REQUIRE(JsonUtils::Parse(text, value, error));
		CHECK(value.size() == 1001);
	}

	SECTION("brackets inside text are text")
	{
		const std::string brackets(1000, '[');

		REQUIRE(JsonUtils::Parse("[\"" + brackets + "\"]", value, error));
		CHECK(value[0] == brackets);

		// A quote with a backslash in front of it does not end the text.
		REQUIRE(JsonUtils::Parse("[\"\\\"" + brackets + "\"]", value, error));
		CHECK(value[0] == "\"" + brackets);

		// A backslash with a backslash in front of it is no such backslash: the text ends
		// at the quote after it, and what follows counts.
		REQUIRE(JsonUtils::Parse("[\"\\\\\", " + nest(deepest - 1) + "]", value, error));
		CHECK(value[0] == "\\");
		CHECK_FALSE(JsonUtils::Parse("[\"\\\\\", " + nest(deepest) + "]", value, error));
	}

	SECTION("a hundred thousand opening brackets are refused rather than followed")
	{
		CHECK_FALSE(JsonUtils::Parse(std::string(100000, '['), value, error));
		CHECK(error == "objects and arrays are nested more than 64 levels deep");
		CHECK_FALSE(JsonUtils::Parse(std::string(100000, '{'), value, error));
		CHECK_FALSE(JsonUtils::Parse(nest(100000), value, error));
	}
}

TEST_CASE("Files of the engine are objects with a version", "[utils][json]")
{
	Json root;
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	SECTION("a file of this version or an older one is read")
	{
		REQUIRE(JsonUtils::ParseFile(R"({ "Version": 3, "Name": "New" })", "level", "Levels/One.level", 3, root));
		CHECK(root["Name"] == "New");

		REQUIRE(JsonUtils::ParseFile(R"({ "Version": 1, "Name": "Old" })", "level", "Levels/One.level", 3, root));
		CHECK(root["Name"] == "Old");

		CHECK(errors.GetErrorCount() == 0);
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("a file without a version is taken to have the newest")
	{
		REQUIRE(JsonUtils::ParseFile("{}", "level", "Levels/One.level", 3, root));
		CHECK(root.is_object());
		CHECK(errors.GetErrorCount() == 0);
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("a version that is not a whole number is not held against the file")
	{
		REQUIRE(JsonUtils::ParseFile(R"({ "Version": "2" })", "level", "Levels/One.level", 3, root));
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(warnings.GetLastWarning() == "Levels/One.level: 'Version' is \"2\", not a whole number; the default is used");
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("anything else is refused")
	{
		// Nothing, half an object, values that are not objects, a version from the future
		// and versions that never were.
		const char* texts[] = { "", "{ \"Version\": ", "[1, 2]", "\"text\"", "null", R"({ "Version": 4 })", R"({ "Version": 0 })", R"({ "Version": -1 })" };
		for (const char* text : texts)
		{
			INFO("Text: " << text);

			const ScopedErrorCounter refused;
			CHECK_FALSE(JsonUtils::ParseFile(text, "level", "Levels/One.level", 3, root));
			CHECK(refused.GetErrorCount() == 1);
		}

		CHECK(warnings.GetWarningCount() == 0);
	}
}

TEST_CASE("A reader that asks more of a value than its kind warns like the getters", "[utils][json]")
{
	const Json object = ParseOrFail(R"({ "Size": -3, "Name": "x" })");
	const ScopedWarningCounter warnings;

	JsonUtils::WarnUnusable(object, "Size", "a number greater than 0");
	CHECK(warnings.GetWarningCount() == 1);
	CHECK(warnings.GetLastWarning() == "'Size' is -3, not a number greater than 0; the default is used");

	{
		const JsonContext context("Scenes/Main.stscene, entity 'Camera'");
		JsonUtils::WarnUnusable(object, "Size", "a number greater than 0");
		CHECK(warnings.GetLastWarning() == "Scenes/Main.stscene, entity 'Camera': 'Size' is -3, not a number greater than 0; the default is used");
	}

	// A member that is not there has nothing wrong with it.
	JsonUtils::WarnUnusable(object, "Missing", "a number greater than 0");
	JsonUtils::WarnUnusable(Json::array(), "Size", "a number greater than 0");
	CHECK(warnings.GetWarningCount() == 2);
}

TEST_CASE("JSON values are read as enumerations and vectors without a word", "[utils][json]")
{
	const ScopedWarningCounter warnings;

	CHECK(JsonUtils::ToEnum(Json("Cherry"), c_FruitNames) == Fruit::Cherry);
	CHECK(JsonUtils::ToEnum(Json("bAnAnA"), c_FruitNames) == Fruit::Banana);
	CHECK_FALSE(JsonUtils::ToEnum(Json("Durian"), c_FruitNames).has_value());
	CHECK_FALSE(JsonUtils::ToEnum(Json(1), c_FruitNames).has_value());
	CHECK_FALSE(JsonUtils::ToEnum(Json(), c_FruitNames).has_value());

	CHECK(JsonUtils::ToVec2(ParseOrFail("[1.5, -2]")) == glm::vec2(1.5f, -2.0f));
	CHECK(JsonUtils::ToVec3(ParseOrFail("[0.1, 0.2, 0.3]")) == glm::vec3(0.1f, 0.2f, 0.3f));
	CHECK(JsonUtils::ToVec4(ParseOrFail("[1, 0.5, 0.25, 0.125]")) == glm::vec4(1.0f, 0.5f, 0.25f, 0.125f));

	// What FromVec writes is read back unchanged.
	const glm::vec3 written(0.1f, -1e-30f, 3.4e38f);
	CHECK(JsonUtils::ToVec3(JsonUtils::FromVec3(written)) == written);

	// Not as many numbers as the vector has parts, something else than numbers, or numbers
	// that no float holds.
	CHECK_FALSE(JsonUtils::ToVec2(ParseOrFail("[1, 2, 3]")).has_value());
	CHECK_FALSE(JsonUtils::ToVec3(ParseOrFail("[1, 2]")).has_value());
	CHECK_FALSE(JsonUtils::ToVec4(ParseOrFail(R"([1, 2, 3, "4"])")).has_value());
	CHECK_FALSE(JsonUtils::ToVec2(ParseOrFail("[1, 1e39]")).has_value());
	CHECK_FALSE(JsonUtils::ToVec2(ParseOrFail(R"({ "x": 1, "y": 2 })")).has_value());
	CHECK_FALSE(JsonUtils::ToVec2(ParseOrFail("12")).has_value());
	CHECK_FALSE(JsonUtils::ToVec4(Json()).has_value());

	CHECK(warnings.GetWarningCount() == 0);
}
