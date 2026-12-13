#include "Editor/EditorTestUtils.h"
#include "TestUtils.h"

#include <Editor/ConsolePanel.h>
#include <Editor/EditorLayer.h>
#include <Strata/Core/Log.h>

#include <catch2/catch_test_macros.hpp>
#include <imgui.h>

#include <string>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	std::vector<std::string> GetShownTexts(ConsolePanel& console)
	{
		std::vector<std::string> texts;
		for (const LogMessage& message : console.GetShownMessages())
			texts.push_back(message.Message);
		return texts;
	}

	using Texts = std::vector<std::string>;

}

TEST_CASE("The console shows the messages of the log since it was cleared", "[editor][console]")
{
	ConsolePanel console;
	console.Clear();
	CHECK(console.GetShownMessages().empty());

	const ScopedErrorCounter errors;
	ST_INFO("Console: the ship starts");
	ST_CORE_WARN("Console: the engine warns");
	ST_ERROR("Console: the script fails");
	ST_CORE_CRITICAL("Console: the engine gives up");
	CHECK(errors.GetErrorCount() == 2);

	CHECK(GetShownTexts(console) == Texts{ "Console: the ship starts", "Console: the engine warns", "Console: the script fails", "Console: the engine gives up" });
	const std::vector<LogMessage> messages = console.GetShownMessages();
	CHECK(messages[0].Level == LogLevel::Info);
	CHECK(messages[0].Logger == "APP");
	CHECK(messages[1].Logger == "STRATA");

	SECTION("Levels are shown or not, critical messages with errors")
	{
		console.SetLevelShown(LogLevel::Info, false);
		console.SetLevelShown(LogLevel::Error, false);
		CHECK_FALSE(console.IsLevelShown(LogLevel::Critical));
		CHECK(GetShownTexts(console) == Texts{ "Console: the engine warns" });

		console.SetLevelShown(LogLevel::Critical, true);
		CHECK(console.IsLevelShown(LogLevel::Error));
		CHECK(GetShownTexts(console) == Texts{ "Console: the engine warns", "Console: the script fails", "Console: the engine gives up" });
	}

	SECTION("A filter shows the messages with its text, whatever its case")
	{
		console.SetFilter("THE ENGINE");
		CHECK(GetShownTexts(console) == Texts{ "Console: the engine warns", "Console: the engine gives up" });
		console.SetFilter("");
		CHECK(console.GetShownMessages().size() == 4);
	}

	SECTION("Clearing hides what was logged, and the log keeps it")
	{
		console.Clear();
		CHECK(console.GetShownMessages().empty());
		ST_INFO("Console: after the clear");
		CHECK(GetShownTexts(console) == Texts{ "Console: after the clear" });

		bool kept = false;
		for (const LogMessage& message : Log::GetHistory())
			kept |= message.Message == "Console: the ship starts";
		CHECK(kept);
	}
}

TEST_CASE("The console of the editor is driven with its switches", "[editor][console]")
{
	EditorFixture fixture;
	fixture.RunFrames(2);
	ConsolePanel& console = fixture.GetEditor().GetConsole();
	fixture.ClickItem("Clear", ConsolePanel::Title);
	fixture.RunFrames();
	CHECK(console.GetShownMessages().empty());

	ST_WARN("Console: a warning to hide");
	ST_INFO("Console: a message to keep");
	fixture.RunFrames();
	CHECK(console.GetShownMessages().size() == 2);

	fixture.ClickItem("Warnings", ConsolePanel::Title);
	fixture.RunFrames();
	CHECK_FALSE(console.IsLevelShown(LogLevel::Warn));
	CHECK(GetShownTexts(console) == Texts{ "Console: a message to keep" });

	fixture.ClickItem("##Filter", ConsolePanel::Title);
	fixture.Type("nothing like it");
	fixture.RunFrames();
	CHECK(console.GetShownMessages().empty());
	fixture.Capture("Editor-Console");
}

TEST_CASE("The menu of a message in the console copies it, also while older messages leave the log", "[editor][console]")
{
	EditorFixture fixture;
	fixture.RunFrames(2);

	// The history of the log is full, so that every message that follows pushes the oldest
	// one out of it.
	for (int i = 0; i < 5000; i++)
		ST_TRACE("Console: filler {0}", i);
	fixture.GetEditor().GetConsole().Clear();
	ST_INFO("Console: copy me");
	// The list keeps the scroll of the messages before the clear for a frame.
	fixture.RunFrames(2);

	fixture.ClickItem("##Message", ConsolePanel::Title, Mouse::ButtonRight);
	fixture.RunFrames();
	for (int i = 0; i < 10; i++)
	{
		ST_INFO("Console: a later message {0}", i);
		fixture.RunFrames();
	}
	fixture.ClickItem("Copy");
	fixture.RunFrames();

	const char* clipboard = ImGui::GetClipboardText();
	REQUIRE(clipboard);
	CHECK(std::string(clipboard) == "Console: copy me");
	fixture.Capture("Editor-Console-Copy");
}
