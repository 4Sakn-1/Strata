#include "Editor/Automation/AutomationTestUtils.h"
#include "TestUtils.h"

#include <Editor/Automation/LogTools.h>

#include <Strata/Core/Log.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Texts = std::vector<std::string>;

	Texts GetTexts(const Json& log)
	{
		Texts texts;
		for (const Json& message : log.at("messages"))
			texts.push_back(message.at("text").get<std::string>());
		return texts;
	}

}

TEST_CASE("Agents read what the editor logged", "[editor][automation][log]")
{
	AutomationFixture fixture;
	const uint64_t start = Log::GetMessageCount();
	ST_INFO("Automation log: first");
	ST_CORE_WARN("Automation log: second");
	fixture.ExpectErrors(1);
	ST_ERROR("Automation log: third");

	Json arguments;
	arguments["since"] = start;
	Json log = fixture.CallForJson("get_log", arguments);
	CHECK(log.at("next") == start + 3);
	CHECK(log.at("messages") == ParseJson(R"json([
		{ "level": "info", "source": "application", "text": "Automation log: first" },
		{ "level": "warning", "source": "engine", "text": "Automation log: second" },
		{ "level": "error", "source": "application", "text": "Automation log: third" }
	])json"));
	CHECK(log.at("omitted") == 0);
	CHECK(log.at("complete") == true);

	// What was logged after a call.
	arguments["since"] = log.at("next");
	log = fixture.CallForJson("get_log", arguments);
	CHECK(log.at("messages").empty());
	CHECK(log.at("next") == start + 3);

	// The levels asked for, and of those the newest.
	arguments["since"] = start;
	arguments["min_level"] = "warning";
	CHECK(GetTexts(fixture.CallForJson("get_log", arguments)) == Texts{ "Automation log: second", "Automation log: third" });
	arguments["min_level"] = "error";
	CHECK(GetTexts(fixture.CallForJson("get_log", arguments)) == Texts{ "Automation log: third" });
	arguments["min_level"] = "trace";
	CHECK(GetTexts(fixture.CallForJson("get_log", arguments)).size() == 3);
	arguments.erase("min_level");
	arguments["limit"] = 2;
	log = fixture.CallForJson("get_log", arguments);
	CHECK(GetTexts(log) == Texts{ "Automation log: second", "Automation log: third" });
	CHECK(log.at("omitted") == 1);

	// Without a start, what the log holds.
	log = fixture.CallForJson("get_log");
	REQUIRE_FALSE(log.at("messages").empty());
	CHECK(log.at("messages").back().at("text") == "Automation log: third");
	CHECK(log.at("complete") == true);

	// A start from the future is now.
	arguments = Json::object();
	arguments["since"] = start + 1000;
	log = fixture.CallForJson("get_log", arguments);
	CHECK(log.at("messages").empty());
	CHECK(log.at("next") == start + 3);

	// What the log no longer holds is said to be missing.
	Log::ClearHistory();
	ST_INFO("Automation log: fourth");
	arguments["since"] = start;
	log = fixture.CallForJson("get_log", arguments);
	CHECK(GetTexts(log) == Texts{ "Automation log: fourth" });
	CHECK(log.at("complete") == false);
}

TEST_CASE("Agents ask for parts of the log that there can be", "[editor][automation][log]")
{
	AutomationFixture fixture;
	CHECK(fixture.CallForError("get_log", ParseJson(R"json({ "since": -1 })json")) == "The arguments do not fit the tool 'get_log': 'since' has to be at least 0.");
	CHECK(fixture.CallForError("get_log", ParseJson(R"json({ "since": 1.5 })json")) == "The arguments do not fit the tool 'get_log': 'since' has to be a whole number, not a number.");
	CHECK(fixture.CallForError("get_log", ParseJson(R"json({ "limit": 0 })json")) == "The arguments do not fit the tool 'get_log': 'limit' has to be at least 1.");
	CHECK(fixture.CallForError("get_log", ParseJson(R"json({ "limit": 1001 })json")) == "The arguments do not fit the tool 'get_log': 'limit' can be at most 1000.");
	CHECK(fixture.CallForError("get_log", ParseJson(R"json({ "min_level": "debug" })json")) == "The arguments do not fit the tool 'get_log': 'min_level' has to be one of trace, info, warning, error.");

	// The schema says the limit that the tool keeps.
	const Json tools = fixture.Request("tools/list").at("result").at("tools");
	bool found = false;
	for (const Json& tool : tools)
	{
		if (tool.at("name") != "get_log")
			continue;
		found = true;
		CHECK(tool.at("inputSchema").at("properties").at("limit").at("maximum") == LogTools::MaxLimit);
	}
	CHECK(found);

	// As many messages as the limit takes come back when it is not given.
	const uint64_t start = Log::GetMessageCount();
	for (size_t i = 0; i <= LogTools::DefaultLimit; i++)
		ST_INFO("Automation log: {0}", i);
	Json arguments;
	arguments["since"] = start;
	const Json log = fixture.CallForJson("get_log", arguments);
	CHECK(log.at("messages").size() == LogTools::DefaultLimit);
	CHECK(log.at("omitted") == 1);
	CHECK(log.at("messages").back().at("text") == "Automation log: " + std::to_string(LogTools::DefaultLimit));
}
