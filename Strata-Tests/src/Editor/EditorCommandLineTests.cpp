#include "TestUtils.h"

#include <Editor/EditorCommandLine.h>

#include <Strata/Core/FileSystem.h>
#include <Strata/ImGui/ImGuiLayer.h>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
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

TEST_CASE("Editor command lines without options start without a project", "[editor][commandline]")
{
	const ScopedErrorCounter errors;
	const std::optional<EditorCommandLine> commandLine = EditorCommandLine::Parse(Arguments{});
	REQUIRE(commandLine);
	CHECK(commandLine->ProjectFile.empty());
	CHECK(commandLine->LogPath.empty());
	CHECK_FALSE(commandLine->Headless);
	CHECK_FALSE(commandLine->Mcp);
	CHECK(commandLine->MaxFrames == 0);
	CHECK(commandLine->FixedTimestep == 0.0f);
	CHECK_FALSE(commandLine->ShowHelp);
	CHECK_FALSE(commandLine->ShowVersion);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Editor command lines take the options of the editor", "[editor][commandline]")
{
	const ScopedErrorCounter errors;

	SECTION("with their values in the next argument")
	{
		const std::optional<EditorCommandLine> commandLine = EditorCommandLine::Parse(Arguments{
			"--project", "Games/Space Game.stproj", "--log", "Logs/Grüße ✓.log", "--headless", "--frames", "120",
			"--fixed-timestep", "0.015625", "--help", "--version" });
		REQUIRE(commandLine);
		CHECK(commandLine->ProjectFile == FileSystem::ToPath("Games/Space Game.stproj"));
		CHECK(commandLine->LogPath == FileSystem::ToPath("Logs/Grüße ✓.log"));
		CHECK(commandLine->Headless);
		CHECK_FALSE(commandLine->Mcp);
		CHECK(commandLine->MaxFrames == 120);
		CHECK(commandLine->FixedTimestep == 0.015625f);
		CHECK(commandLine->ShowHelp);
		CHECK(commandLine->ShowVersion);
	}

	SECTION("with their values after an equals sign")
	{
		const std::optional<EditorCommandLine> commandLine = EditorCommandLine::Parse(Arguments{
			"--frames=7", "--fixed-timestep=1e-3", "--project=Game=1.stproj", "--log=Editor.log", "--mcp" });
		REQUIRE(commandLine);
		CHECK(commandLine->MaxFrames == 7);
		CHECK(commandLine->FixedTimestep == 1e-3f);
		CHECK(commandLine->ProjectFile == FileSystem::ToPath("Game=1.stproj"));
		CHECK(commandLine->LogPath == FileSystem::ToPath("Editor.log"));
		CHECK_FALSE(commandLine->Headless);
		CHECK(commandLine->Mcp);
	}

	SECTION("serving agents without a window")
	{
		const std::optional<EditorCommandLine> commandLine = EditorCommandLine::Parse(Arguments{ "--mcp", "--headless", "--project", "Game.stproj" });
		REQUIRE(commandLine);
		CHECK(commandLine->Mcp);
		CHECK(commandLine->Headless);
		CHECK(commandLine->MaxFrames == 0);
		CHECK(commandLine->FixedTimestep == 0.0f);
		CHECK(commandLine->ConnectPort == 0);
	}

	SECTION("connecting an agent to an editor that runs")
	{
		std::optional<EditorCommandLine> commandLine = EditorCommandLine::Parse(Arguments{ "--connect", "51234" });
		REQUIRE(commandLine);
		CHECK(commandLine->ConnectPort == 51234);
		CHECK_FALSE(commandLine->Mcp);

		commandLine = EditorCommandLine::Parse(Arguments{ "--connect=65535" });
		REQUIRE(commandLine);
		CHECK(commandLine->ConnectPort == 65535);
		commandLine = EditorCommandLine::Parse(Arguments{ "--connect", "1" });
		REQUIRE(commandLine);
		CHECK(commandLine->ConnectPort == 1);
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Editor command lines refuse what they cannot use", "[editor][commandline]")
{
	const std::vector<Arguments> refused = {
		// Not options of the editor
		{ "Game.stproj" }, { "-h" }, { "--Headless" }, { "--MCP" }, { "--stdio" }, { "" },
		// Options given twice
		{ "--headless", "--headless" }, { "--mcp", "--mcp" }, { "--project", "A.stproj", "--project=B.stproj" },
		// Flags with values, and options without them
		{ "--headless=yes" }, { "--mcp=stdio" }, { "--version=" }, { "--frames" }, { "--log" },
		// Values that cannot be used
		{ "--frames", "0" }, { "--frames", "-1" }, { "--frames", "ten" }, { "--fixed-timestep", "0" },
		{ "--fixed-timestep", "0,5" }, { "--project", "" }, { "--log=" },
		// Frames that a headless editor that serves agents does not run
		{ "--mcp", "--headless", "--frames", "3" }, { "--headless", "--fixed-timestep=0.5", "--mcp" },
		// Ports that are none, and bridges with options of the editor
		{ "--connect" }, { "--connect", "0" }, { "--connect", "65536" }, { "--connect", "port" }, { "--connect", "-80" },
		{ "--connect", "5000", "--mcp" }, { "--headless", "--connect=5000" }, { "--connect", "5000", "--log", "Bridge.log" },
	};

	for (const Arguments& arguments : refused)
	{
		INFO("The arguments are " << Join(arguments));
		const ScopedErrorCounter errors;
		CHECK_FALSE(EditorCommandLine::Parse(arguments));
		CHECK(errors.GetErrorCount() == 1);
	}
}

TEST_CASE("Only editors with a window keep what they remember for the user", "[editor][commandline]")
{
	const std::filesystem::path data = FileSystem::ToPath("Strata Editor");
	const std::optional<EditorCommandLine> windowed = EditorCommandLine::Parse(Arguments{});
	REQUIRE(windowed);
	EditorUserFiles files = windowed->GetUserFiles(data);
	CHECK(files.Layout == data / "Layout.ini");
	CHECK(files.RecentProjects == data / "RecentProjects.json");
	CHECK(files.Agents == data / "Agents");

	// Without a data directory there is nowhere to keep it.
	files = windowed->GetUserFiles({});
	CHECK(files.Layout.empty());
	CHECK(files.RecentProjects.empty());
	CHECK(files.Agents.empty());

	// Tools and tests run the editor headless, which leaves what the user keeps alone.
	const std::optional<EditorCommandLine> headless = EditorCommandLine::Parse(Arguments{ "--headless" });
	REQUIRE(headless);
	files = headless->GetUserFiles(data);
	CHECK(files.Layout.empty());
	CHECK(files.RecentProjects.empty());
	CHECK(files.Agents.empty());
}

TEST_CASE("The user interface of an editor that can serve agents records its items", "[editor][commandline]")
{
	// Agents find their way through it by its items: Claude Code can start in an editor with
	// a window.
	EditorUserFiles files;
	files.Layout = FileSystem::ToPath("Strata Editor/Layout.ini");
	const std::optional<EditorCommandLine> windowed = EditorCommandLine::Parse(Arguments{});
	REQUIRE(windowed);
	ImGuiLayerSpecification specification = windowed->GetInterface(files);
	CHECK(specification.SettingsPath == files.Layout);
	CHECK(specification.RecordItems);

	const std::optional<EditorCommandLine> served = EditorCommandLine::Parse(Arguments{ "--mcp", "--headless" });
	REQUIRE(served);
	specification = served->GetInterface(EditorUserFiles());
	CHECK(specification.SettingsPath.empty());
	CHECK(specification.RecordItems);

	// Nobody uses the interface of a headless editor that serves no agent.
	const std::optional<EditorCommandLine> headless = EditorCommandLine::Parse(Arguments{ "--headless" });
	REQUIRE(headless);
	CHECK_FALSE(headless->GetInterface(EditorUserFiles()).RecordItems);
}

TEST_CASE("The editor tells how to use its options", "[editor][commandline]")
{
	const std::string usage = EditorCommandLine::GetUsage("StrataEditor");
	CHECK(usage.starts_with("Usage: StrataEditor [options]\n"));
	CHECK(usage.ends_with("\n"));

	for (const std::string_view option : { "--project <file>", "--log <file>", "--headless", "--mcp", "--connect <port>", "--frames <count>", "--fixed-timestep <seconds>", "--help", "--version" })
	{
		INFO("The option is " << option);
		CHECK(usage.find(option) != std::string::npos);
	}
}
