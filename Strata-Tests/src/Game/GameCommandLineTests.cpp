#include "TestUtils.h"

#include <Strata/Core/FileSystem.h>
#include <Strata/Game/GameCommandLine.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Arguments = std::vector<std::string>;

	std::string Join(const Arguments& arguments)
	{
		std::string text;
		for (const std::string& argument : arguments)
			text += "[" + argument + "] ";
		return text;
	}

}

TEST_CASE("Game command lines without options play the exported game", "[game][commandline]")
{
	const ScopedErrorCounter errors;
	const std::optional<GameCommandLine> commandLine = GameCommandLine::Parse(Arguments{});
	REQUIRE(commandLine);
	CHECK(commandLine->ProjectFile.empty());
	CHECK(commandLine->LogPath.empty());
	CHECK_FALSE(commandLine->Headless);
	CHECK(commandLine->MaxFrames == 0);
	CHECK(commandLine->FixedTimestep == 0.0f);
	CHECK_FALSE(commandLine->ShowHelp);
	CHECK_FALSE(commandLine->ShowVersion);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Game command lines take the options of games", "[game][commandline]")
{
	const ScopedErrorCounter errors;

	SECTION("with their values in the next argument")
	{
		const std::optional<GameCommandLine> commandLine = GameCommandLine::Parse(Arguments{
			"--project", "Games/Space Game.stproj", "--log", "Logs/Grüße ✓.log", "--headless", "--frames", "120",
			"--fixed-timestep", "0.015625", "--help", "--version" });
		REQUIRE(commandLine);
		CHECK(commandLine->ProjectFile == FileSystem::ToPath("Games/Space Game.stproj"));
		CHECK(commandLine->LogPath == FileSystem::ToPath("Logs/Grüße ✓.log"));
		CHECK(commandLine->Headless);
		CHECK(commandLine->MaxFrames == 120);
		CHECK(commandLine->FixedTimestep == 0.015625f);
		CHECK(commandLine->ShowHelp);
		CHECK(commandLine->ShowVersion);
	}

	SECTION("with their values after an equals sign")
	{
		const std::optional<GameCommandLine> commandLine = GameCommandLine::Parse(Arguments{
			"--frames=7", "--fixed-timestep=1e-3", "--project=Game=1.stproj", "--log=Game.log" });
		REQUIRE(commandLine);
		CHECK(commandLine->MaxFrames == 7);
		CHECK(commandLine->FixedTimestep == 1e-3f);
		CHECK(commandLine->ProjectFile == FileSystem::ToPath("Game=1.stproj"));
		CHECK(commandLine->LogPath == FileSystem::ToPath("Game.log"));
		CHECK_FALSE(commandLine->Headless);
	}

	SECTION("with values that look like options")
	{
		const std::optional<GameCommandLine> commandLine = GameCommandLine::Parse(Arguments{ "--log", "--headless" });
		REQUIRE(commandLine);
		CHECK(commandLine->LogPath == FileSystem::ToPath("--headless"));
		CHECK_FALSE(commandLine->Headless);
	}

	SECTION("with the largest number of frames")
	{
		const std::optional<GameCommandLine> commandLine = GameCommandLine::Parse(Arguments{ "--frames", "18446744073709551615" });
		REQUIRE(commandLine);
		CHECK(commandLine->MaxFrames == std::numeric_limits<uint64_t>::max());
	}

	SECTION("with seconds written in any way that C++ reads them")
	{
		for (const auto& [text, seconds] : { std::pair{ "2", 2.0f }, std::pair{ ".25", 0.25f }, std::pair{ "0.5", 0.5f }, std::pair{ "5E-1", 0.5f } })
		{
			INFO("The seconds are written '" << text << "'");
			const std::optional<GameCommandLine> commandLine = GameCommandLine::Parse(Arguments{ "--fixed-timestep", text });
			REQUIRE(commandLine);
			CHECK(commandLine->FixedTimestep == seconds);
		}
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Game command lines refuse what they cannot use", "[game][commandline]")
{
	const std::vector<Arguments> refused = {
		// Not options of games
		{ "Game.stproj" }, { "-h" }, { "--Headless" }, { "--" }, { "" },
		// Options given twice
		{ "--headless", "--headless" }, { "--frames", "1", "--frames=2" },
		// Flags with values, and options without them
		{ "--headless=yes" }, { "--help=" }, { "--frames" }, { "--headless", "--log" },
		// Frame counts that are not whole numbers greater than 0
		{ "--frames", "0" }, { "--frames", "-1" }, { "--frames", "+5" }, { "--frames", "1.5" }, { "--frames", "ten" },
		{ "--frames", "" }, { "--frames", " 5" }, { "--frames", "5 " }, { "--frames", "18446744073709551616" },
		// Seconds that are not finite numbers greater than 0
		{ "--fixed-timestep", "0" }, { "--fixed-timestep", "-0.25" }, { "--fixed-timestep", "nan" }, { "--fixed-timestep", "inf" },
		{ "--fixed-timestep", "1e40" }, { "--fixed-timestep", "0.5s" }, { "--fixed-timestep", "0,5" }, { "--fixed-timestep=" },
		// Files without names
		{ "--project", "" }, { "--project=" }, { "--log=" },
	};

	for (const Arguments& arguments : refused)
	{
		INFO("The arguments are " << Join(arguments));
		const ScopedErrorCounter errors;
		CHECK_FALSE(GameCommandLine::Parse(arguments));
		CHECK(errors.GetErrorCount() == 1);
	}
}

TEST_CASE("Games tell how to use their options", "[game][commandline]")
{
	const std::string usage = GameCommandLine::GetUsage("Space Game");
	CHECK(usage.starts_with("Usage: Space Game [options]\n"));
	CHECK(usage.ends_with("\n"));

	for (const std::string_view option : { "--project <file>", "--log <file>", "--headless", "--frames <count>", "--fixed-timestep <seconds>", "--help", "--version" })
	{
		INFO("The option is " << option);
		CHECK(usage.find(option) != std::string::npos);
	}
}
