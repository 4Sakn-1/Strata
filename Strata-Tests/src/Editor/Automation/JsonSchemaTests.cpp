#include "Editor/Automation/AutomationTestUtils.h"

#include <Editor/Automation/JsonSchema.h>

#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// What is wrong with the value of the JSON text @p value for the schema of the JSON text
	// @p schema, which has to be one that JsonSchema knows all of, or "fits".
	std::string Check(std::string_view schema, std::string_view value)
	{
		const Json schemaValue = ParseJson(schema);
		const std::optional<std::string> schemaProblem = JsonSchema::FindProblem(schemaValue);
		INFO("The schema is " << schema);
		REQUIRE_FALSE(schemaProblem);
		return JsonSchema::Check(schemaValue, ParseJson(value)).value_or("fits");
	}

	std::string FindProblem(std::string_view schema)
	{
		return JsonSchema::FindProblem(ParseJson(schema)).value_or("none");
	}

	constexpr std::string_view c_Entity = R"json({
		"type": "object",
		"properties": {
			"name": { "type": "string", "minLength": 1, "description": "The name." },
			"position": {
				"type": "object",
				"properties": { "x": { "type": "number" }, "y": { "type": "number" } },
				"required": [ "x", "y" ],
				"additionalProperties": false
			},
			"tags": { "type": "array", "items": { "type": "string" }, "maxItems": 2 }
		},
		"required": [ "name" ],
		"additionalProperties": false
	})json";

}

TEST_CASE("JSON schemas of tools are checked in full", "[editor][automation][jsonschema]")
{
	CHECK(FindProblem(c_Entity) == "none");
	CHECK(FindProblem(R"json({
		"$schema": "https://json-schema.org/draft/2020-12/schema",
		"title": "Everything",
		"description": "Every keyword that JsonSchema knows.",
		"type": [ "object", "null" ],
		"properties": {
			"count": { "type": "integer", "minimum": 0, "maximum": 10, "default": 1, "examples": [ 2 ] },
			"mode": { "type": "string", "enum": [ "a", "b" ], "minLength": 1, "maxLength": 1 },
			"list": { "type": "array", "items": { "type": "boolean" }, "minItems": 0, "maxItems": 4 }
		},
		"additionalProperties": { "type": "number" }
	})json") == "none");
	CHECK(FindProblem("{}") == "none");

	// Counts that code stores with a sign, which JSON does not know of, count as well.
	Json signedCounts;
	signedCounts["type"] = "string";
	signedCounts["minLength"] = (int64_t)1;
	signedCounts["maxLength"] = (int64_t)3;
	REQUIRE(signedCounts.at("minLength").is_number_integer());
	REQUIRE_FALSE(signedCounts.at("minLength").is_number_unsigned());
	CHECK_FALSE(JsonSchema::FindProblem(signedCounts).has_value());
	CHECK(JsonSchema::Check(signedCounts, "ab") == std::nullopt);
	CHECK(JsonSchema::Check(signedCounts, "").has_value());
	CHECK(JsonSchema::Check(signedCounts, "abcd").has_value());
	signedCounts["maxLength"] = (int64_t)-1;
	CHECK(JsonSchema::FindProblem(signedCounts) == "The schema has a 'maxLength' that is no count");

	// What it does not check would let values through that the tool does not expect.
	CHECK(FindProblem(R"json({ "type": "string", "pattern": "^a" })json") == "The schema uses 'pattern', which is not checked");
	CHECK(FindProblem(R"json({ "oneOf": [] })json") == "The schema uses 'oneOf', which is not checked");
	CHECK(FindProblem(R"json({ "type": "object", "properties": { "a": { "$ref": "#" } } })json") == "The schema/properties/a uses '$ref', which is not checked");
	CHECK(FindProblem(R"json({ "type": "array", "items": { "format": "date" } })json") == "The schema/items uses 'format', which is not checked");
	CHECK(FindProblem(R"json({ "type": "object", "additionalProperties": { "const": 1 } })json") == "The schema/additionalProperties uses 'const', which is not checked");

	// Keywords with values that cannot be used.
	CHECK(FindProblem("true") == "The schema is no object");
	CHECK(FindProblem(R"json({ "type": "text" })json") == "The schema has the unknown type 'text'");
	CHECK(FindProblem(R"json({ "type": [ "string", "text" ] })json") == "The schema has a list of types with an entry that is no type");
	CHECK(FindProblem(R"json({ "type": [] })json") == "The schema has a 'type' that is neither a type nor a list of them");
	CHECK(FindProblem(R"json({ "type": 1 })json") == "The schema has a 'type' that is neither a type nor a list of them");
	CHECK(FindProblem(R"json({ "properties": [] })json") == "The schema has 'properties' that are no object");
	CHECK(FindProblem(R"json({ "required": "a", "properties": { "a": {} } })json") == "The schema has a 'required' that is no list");
	CHECK(FindProblem(R"json({ "required": [ "b" ], "properties": { "a": {} } })json") == "The schema requires a member that 'properties' does not describe");
	CHECK(FindProblem(R"json({ "required": [ 1 ] })json") == "The schema requires a member that 'properties' does not describe");
	CHECK(FindProblem(R"json({ "minItems": -1 })json") == "The schema has a 'minItems' that is no count");
	CHECK(FindProblem(R"json({ "maxLength": 1.5 })json") == "The schema has a 'maxLength' that is no count");
	CHECK(FindProblem(R"json({ "minLength": "1" })json") == "The schema has a 'minLength' that is no count");
	CHECK(FindProblem(R"json({ "minimum": "0" })json") == "The schema has a 'minimum' that is no number");
	CHECK(FindProblem(R"json({ "enum": [] })json") == "The schema has an 'enum' that is no list of choices");
	CHECK(FindProblem(R"json({ "enum": "a" })json") == "The schema has an 'enum' that is no list of choices");
	CHECK(FindProblem(R"json({ "additionalProperties": 1 })json") == "The schema/additionalProperties is no object");
}

TEST_CASE("JSON values are checked against the types of their schema", "[editor][automation][jsonschema]")
{
	CHECK(Check(R"json({ "type": "string" })json", R"json("text")json") == "fits");
	CHECK(Check(R"json({ "type": "string" })json", "1") == "The value has to be a string, not a number");
	CHECK(Check(R"json({ "type": "number" })json", "1.5") == "fits");
	CHECK(Check(R"json({ "type": "number" })json", "-7") == "fits");
	CHECK(Check(R"json({ "type": "number" })json", "true") == "The value has to be a number, not a boolean");
	CHECK(Check(R"json({ "type": "boolean" })json", "false") == "fits");
	CHECK(Check(R"json({ "type": "boolean" })json", "null") == "The value has to be true or false, not null");
	CHECK(Check(R"json({ "type": "null" })json", "null") == "fits");
	CHECK(Check(R"json({ "type": "null" })json", "{}") == "The value has to be null, not an object");
	CHECK(Check(R"json({ "type": "object" })json", "[]") == "The value has to be an object, not an array");
	CHECK(Check(R"json({ "type": "array" })json", "{}") == "The value has to be an array, not an object");

	// Whole numbers are integers however they are written, as long as 64 bits hold them.
	CHECK(Check(R"json({ "type": "integer" })json", "2") == "fits");
	CHECK(Check(R"json({ "type": "integer" })json", "2.0") == "fits");
	CHECK(Check(R"json({ "type": "integer" })json", "-3e2") == "fits");
	CHECK(Check(R"json({ "type": "integer" })json", "18446744073709551615") == "fits");
	CHECK(Check(R"json({ "type": "integer" })json", "-9223372036854775808") == "fits");
	CHECK(Check(R"json({ "type": "integer" })json", "2.5") == "The value has to be a whole number, not a number");
	CHECK(Check(R"json({ "type": "integer" })json", "1e300") == "The value has to be a whole number, not a number");
	CHECK(Check(R"json({ "type": "integer" })json", "9.3e18") == "The value has to be a whole number, not a number");
	CHECK(Check(R"json({ "type": "integer" })json", R"json("2")json") == "The value has to be a whole number, not a string");

	// Lists of types take any of them.
	CHECK(Check(R"json({ "type": [ "string", "null" ] })json", "null") == "fits");
	CHECK(Check(R"json({ "type": [ "string", "null" ] })json", "1") == "The value has to be a string or null, not a number");
	CHECK(Check(R"json({ "type": [ "string", "integer", "null" ] })json", "true") == "The value has to be a string, a whole number or null, not a boolean");

	// Without a type, anything goes.
	CHECK(Check("{}", R"json([ 1, "a", null ])json") == "fits");
}

TEST_CASE("JSON objects are checked member by member", "[editor][automation][jsonschema]")
{
	CHECK(Check(c_Entity, R"json({ "name": "Ship" })json") == "fits");
	CHECK(Check(c_Entity, R"json({ "name": "Ship", "position": { "x": 1, "y": 2.5 }, "tags": [ "a", "b" ] })json") == "fits");

	CHECK(Check(c_Entity, "{}") == "'name' is missing");
	CHECK(Check(c_Entity, R"json({ "name": "" })json") == "'name' cannot be empty");
	CHECK(Check(c_Entity, R"json({ "name": 3 })json") == "'name' has to be a string, not a number");
	CHECK(Check(c_Entity, R"json({ "name": "Ship", "position": { "x": 1 } })json") == "'position.y' is missing");
	CHECK(Check(c_Entity, R"json({ "name": "Ship", "position": { "x": 1, "y": "2" } })json") == "'position.y' has to be a number, not a string");
	CHECK(Check(c_Entity, R"json({ "name": "Ship", "position": [ 1, 2 ] })json") == "'position' has to be an object, not an array");
	CHECK(Check(c_Entity, R"json({ "name": "Ship", "tags": [ "a", 1 ] })json") == "'tags[1]' has to be a string, not a number");
	CHECK(Check(c_Entity, R"json({ "name": "Ship", "tags": [ "a", "b", "c" ] })json") == "'tags' can hold at most 2 items");

	// Members that the schema does not describe are named, with those it takes.
	CHECK(Check(c_Entity, R"json({ "name": "Ship", "speed": 1 })json") == "'speed' is unknown: the value takes name, position, tags");
	CHECK(Check(c_Entity, R"json({ "name": "Ship", "position": { "x": 1, "y": 2, "z": 3 } })json") == "'position.z' is unknown: 'position' takes x, y");
	CHECK(Check(R"json({ "type": "object", "additionalProperties": false })json", R"json({ "a": 1 })json") == "The value takes no members, and so not 'a'");
	CHECK(Check(R"json({ "type": "object", "additionalProperties": false })json", "{}") == "fits");

	// Other members fit a schema of their own, or anything.
	CHECK(Check(R"json({ "type": "object", "additionalProperties": { "type": "number" } })json", R"json({ "a": 1, "b": 2 })json") == "fits");
	CHECK(Check(R"json({ "type": "object", "additionalProperties": { "type": "number" } })json", R"json({ "a": 1, "b": "x" })json") == "'b' has to be a number, not a string");
	CHECK(Check(R"json({ "type": "object", "properties": { "a": { "type": "number" } } })json", R"json({ "a": 1, "b": "x" })json") == "fits");

	// Items of arrays are named by their index.
	CHECK(Check(R"json({ "type": "array", "items": { "type": "array", "items": { "type": "number" } } })json", "[ [ 1 ], [ 2, true ] ]") == "'value[1][1]' has to be a number, not a boolean");
	CHECK(Check(R"json({ "type": "array", "items": { "type": "object", "required": [ "a" ], "properties": { "a": {} } } })json", R"json([ { "a": 1 }, {} ])json") == "'value[1].a' is missing");
}

TEST_CASE("JSON values are checked against the limits of their schema", "[editor][automation][jsonschema]")
{
	constexpr std::string_view count = R"json({ "type": "integer", "minimum": 1, "maximum": 1000 })json";
	CHECK(Check(count, "1") == "fits");
	CHECK(Check(count, "1000") == "fits");
	CHECK(Check(count, "0") == "The value has to be at least 1");
	CHECK(Check(count, "1001") == "The value can be at most 1000");
	CHECK(Check(R"json({ "type": "number", "minimum": -0.5 })json", "-0.75") == "The value has to be at least -0.5");

	// Limits that are whole numbers read as such, however they were written.
	CHECK(Check(R"json({ "type": "number", "maximum": 100000.0 })json", "100001") == "The value can be at most 100000");
	CHECK(Check(R"json({ "type": "number", "minimum": -2.0 })json", "-3") == "The value has to be at least -2");
	CHECK(Check(R"json({ "type": "number", "maximum": 1e300 })json", "1e301") == "The value can be at most 1e+300");

	constexpr std::string_view mode = R"json({ "type": "string", "enum": [ "text", "base64" ] })json";
	CHECK(Check(mode, R"json("base64")json") == "fits");
	CHECK(Check(mode, R"json("hex")json") == "The value has to be one of text, base64");
	CHECK(Check(R"json({ "enum": [ 1, "two", null ] })json", "2") == "The value has to be one of 1, two, null");

	// Lengths count bytes: "ü" takes two.
	constexpr std::string_view code = R"json({ "type": "string", "minLength": 2, "maxLength": 3 })json";
	CHECK(Check(code, R"json("ab")json") == "fits");
	CHECK(Check(code, R"json("ü")json") == "fits");
	CHECK(Check(code, R"json("a")json") == "The value has to be at least 2 bytes long");
	CHECK(Check(code, R"json("aü1")json") == "The value can be at most 3 bytes long");

	CHECK(Check(R"json({ "type": "array", "minItems": 1 })json", "[]") == "The value has to hold at least 1 item");
	CHECK(Check(R"json({ "type": "array", "minItems": 2 })json", "[ 1 ]") == "The value has to hold at least 2 items");
	CHECK(Check(R"json({ "type": "array", "maxItems": 1 })json", "[ 1, 2 ]") == "The value can hold at most 1 item");

	// Limits apply to the values of their kind only.
	CHECK(Check(R"json({ "minimum": 5, "minLength": 5, "minItems": 5 })json", "true") == "fits");
}
