#include "Editor/Automation/AutomationTestUtils.h"
#include "Editor/EditorTestUtils.h"
#include "TestUtils.h"

#include <Editor/EditorCommandLine.h>

#include <Strata/Core/FileSystem.h>
#include <Strata/Game/GameExporter.h>
#include <Strata/Project/Project.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;

namespace {

	// The launcher that .mcp.json has agents start the editor with.
	std::filesystem::path GetLauncher()
	{
		return GetSourceDirectory() / "scripts" / "strata_mcp.py";
	}

	std::filesystem::path GetEditorFile(const std::filesystem::path& repository, const std::string& configuration)
	{
		return repository / "build" / "bin" / configuration / FileSystem::ToPath(GameExporter::GetExecutableName("StrataEditor"));
	}

	// Runs the launcher @p launcher with the Python of the build, which writes nothing of
	// its own next to the modules that it imports.
	ProcessResult RunLauncher(const std::filesystem::path& launcher, const std::vector<std::string>& arguments, const ProcessOptions& options = {})
	{
		std::vector<std::string> all = { "-I", "-B", FileSystem::ToString(launcher) };
		all.insert(all.end(), arguments.begin(), arguments.end());
		return RunProcess(GetPythonExecutable(), all, options);
	}

	// A repository of its own in @p directory with a copy of the launcher, whose build has
	// editors of the configurations @p configurations, each built a minute after the one
	// before: files that only have their names. Gives back the copy of the launcher.
	std::filesystem::path CreateRepository(const std::filesystem::path& directory, const std::vector<std::string>& configurations)
	{
		const std::filesystem::path launcher = directory / "scripts" / "strata_mcp.py";
		const std::optional<std::string> script = FileSystem::ReadFileText(GetLauncher());
		REQUIRE(script);
		REQUIRE(FileSystem::WriteFileText(launcher, *script));

		std::filesystem::file_time_type time = std::filesystem::file_time_type::clock::now() - std::chrono::hours(1);
		for (const std::string& configuration : configurations)
		{
			const std::filesystem::path editor = GetEditorFile(directory, configuration);
			REQUIRE(FileSystem::WriteFileText(editor, ""));
			std::filesystem::last_write_time(editor, time);
			time += std::chrono::minutes(1);
		}
		return launcher;
	}

	// The command line that @p launcher runs with @p arguments.
	std::vector<std::string> GetCommandLine(const std::filesystem::path& launcher, std::vector<std::string> arguments)
	{
		arguments.insert(arguments.begin(), "--dry-run");
		const ProcessResult result = RunLauncher(launcher, arguments, ProcessOptions{ .CaptureErrors = false });
		REQUIRE(result.Started);
		INFO("The launcher wrote:\n" << result.Output);
		REQUIRE(result.ExitCode == 0);
		const Json command = ParseJson(result.Output);
		REQUIRE(command.is_array());
		REQUIRE_FALSE(command.empty());
		return command.get<std::vector<std::string>>();
	}

#ifdef ST_PLATFORM_WINDOWS
	// What the launcher made in @p directory for sessions to run: the copies of the editor.
	std::vector<std::filesystem::path> ListSessionCopies(const std::filesystem::path& directory)
	{
		std::vector<std::filesystem::path> copies;
		for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(directory))
		{
			if (FileSystem::ToString(entry.path().filename()).starts_with("StrataEditor-mcp-"))
				copies.push_back(entry.path());
		}
		return copies;
	}

	// Runs the editor that @p launcher finds for its usage, which names the program that
	// prints it, and gives back that name.
	std::string GetServedEditorName(const std::filesystem::path& launcher)
	{
		const ProcessResult result = RunLauncher(launcher, { "--help" }, ProcessOptions{ .CaptureErrors = false });
		REQUIRE(result.Started);
		INFO("The launcher wrote:\n" << result.Output);
		REQUIRE(result.ExitCode == 0);
		const std::string start = "Usage: ";
		const std::string end = " [options]";
		REQUIRE(result.Output.starts_with(start));
		const size_t length = result.Output.find(end);
		REQUIRE(length != std::string::npos);
		const std::string name = result.Output.substr(start.size(), length - start.size());
		REQUIRE(result.Output == EditorCommandLine::GetUsage(name));
		return name;
	}
#endif

}

TEST_CASE("The launcher of agents runs the editor that was built last", "[editor][automation][launcher]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Mcp-Launcher-Builds");
	const std::filesystem::path launcher = CreateRepository(directory, { "Debug", "Release" });
	const std::filesystem::path debug = GetEditorFile(directory, "Debug");
	const std::filesystem::path release = GetEditorFile(directory, "Release");
	// A configuration whose editor is not built is passed over, and so is an empty name in
	// the environment.
	REQUIRE(FileSystem::CreateDirectories(directory / "build" / "bin" / "Dist"));
	const ScopedEnvironmentValue none("STRATA_EDITOR", "");

	// The editor serves the agent headless, with the options that the launcher passes on.
	std::vector<std::string> command = GetCommandLine(launcher, { "--project", "Game.stproj", "--log=Editor.log" });
	CHECK(std::filesystem::equivalent(FileSystem::ToPath(command[0]), release));
	CHECK(std::vector<std::string>(command.begin() + 1, command.end()) == std::vector<std::string>{ "--mcp", "--headless", "--project", "Game.stproj", "--log=Editor.log" });

	// With its window, which the user watches.
	command = GetCommandLine(launcher, { "--window" });
	CHECK(std::vector<std::string>(command.begin() + 1, command.end()) == std::vector<std::string>{ "--mcp" });

	// The editor of a configuration that is built again takes the place of the other.
	std::filesystem::last_write_time(debug, std::filesystem::file_time_type::clock::now());
	CHECK(std::filesystem::equivalent(FileSystem::ToPath(GetCommandLine(launcher, {})[0]), debug));

	// One that the environment names comes before them.
	const ScopedEnvironmentValue named("STRATA_EDITOR", FileSystem::ToString(release));
	CHECK(std::filesystem::equivalent(FileSystem::ToPath(GetCommandLine(launcher, {})[0]), release));
}

TEST_CASE("The launcher of agents says why it cannot run the editor", "[editor][automation][launcher]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Mcp-Launcher-Missing");
	const std::filesystem::path launcher = CreateRepository(directory, {});
	const ScopedEnvironmentValue none("STRATA_EDITOR", "");

	// What it says goes to the standard error: the standard output belongs to the agent.
	ProcessResult result = RunLauncher(launcher, {}, ProcessOptions{ .CaptureErrors = false });
	REQUIRE(result.Started);
	CHECK(result.ExitCode == 2);
	CHECK(result.Output.empty());
	result = RunLauncher(launcher, {});
	CHECK(result.ExitCode == 2);
	CHECK_THAT(result.Output, ContainsSubstring("No editor has been built below '"));

	const std::filesystem::path missing = directory / "Missing" / FileSystem::ToPath(GameExporter::GetExecutableName("StrataEditor"));
	const ScopedEnvironmentValue named("STRATA_EDITOR", FileSystem::ToString(missing));
	result = RunLauncher(launcher, { "--dry-run" });
	CHECK(result.ExitCode == 2);
	CHECK_THAT(result.Output, ContainsSubstring("STRATA_EDITOR names '" + FileSystem::ToString(missing) + "', which is no file."));

	// A file that is no program is one that the launcher can name, but not run.
	const std::filesystem::path empty = directory / FileSystem::ToPath(GameExporter::GetExecutableName("Empty"));
	REQUIRE(FileSystem::WriteFileText(empty, ""));
	const ScopedEnvironmentValue unusable("STRATA_EDITOR", FileSystem::ToString(empty));
	CHECK(GetCommandLine(launcher, {}).size() == 3);
	result = RunLauncher(launcher, {}, ProcessOptions{ .CaptureErrors = false });
	CHECK(result.ExitCode == 2);
	CHECK(result.Output.empty());
	result = RunLauncher(launcher, {});
	CHECK(result.ExitCode == 2);
	CHECK_THAT(result.Output, ContainsSubstring("strata_mcp: The editor '"));
	CHECK_THAT(result.Output, ContainsSubstring("' could not be started: "));
}

TEST_CASE("The launcher of agents exits as the editor does", "[editor][automation][launcher]")
{
	// An option that the editor does not take: the editor says so itself, and the launcher
	// gives back what it exits with.
	const ScopedEnvironmentValue editor("STRATA_EDITOR", FileSystem::ToString(GetEditorExecutable()));
	const ProcessResult result = RunLauncher(GetLauncher(), { "--speed", "2" });
	REQUIRE(result.Started);
	CHECK(result.ExitCode == 2);
	CHECK_THAT(result.Output, ContainsSubstring("'--speed' is not an option of the editor"));
	CHECK_THAT(result.Output, !ContainsSubstring("strata_mcp:"));
}

TEST_CASE("Claude Code starts the launcher of agents as the server of the repository", "[editor][automation][launcher]")
{
	const std::optional<std::string> text = FileSystem::ReadFileText(GetSourceDirectory() / ".mcp.json");
	REQUIRE(text);
	const Json servers = ParseJson(*text).at("mcpServers");
	REQUIRE(servers.contains("strata"));
	const Json& server = servers.at("strata");
	CHECK(server.at("type") == "stdio");
	// The Python of the computer, unless the environment names another.
	CHECK(server.at("command") == "${STRATA_PYTHON:-python}");

	// The launcher, from the root of the repository, where sessions begin.
	const std::vector<std::string> arguments = server.at("args").get<std::vector<std::string>>();
	REQUIRE(arguments.size() == 1);
	const std::string root = "${CLAUDE_PROJECT_DIR:-.}/";
	REQUIRE(arguments[0].starts_with(root));
	const std::filesystem::path script = GetSourceDirectory() / FileSystem::ToPath(arguments[0].substr(root.size()));
	REQUIRE(FileSystem::IsFile(script));
	CHECK(std::filesystem::equivalent(script, GetLauncher()));
}

#ifdef ST_PLATFORM_WINDOWS
TEST_CASE("The launcher of agents runs a copy of the editor of the build on Windows", "[editor][automation][launcher]")
{
	// Windows links no program again while it runs: a session that ran the editor of the
	// build itself would keep the build from making the next one.
	const std::filesystem::path directory = CreateCleanDirectory("Mcp-Launcher-Copy");
	const std::filesystem::path launcher = CreateRepository(directory, {});
	const ScopedEnvironmentValue none("STRATA_EDITOR", "");

	// An editor that runs: that of the tests, with the libraries that it starts with.
	const std::filesystem::path editor = GetEditorFile(directory, "Debug");
	const std::filesystem::path bin = editor.parent_path();
	REQUIRE(FileSystem::CreateDirectories(bin));
	REQUIRE(std::filesystem::copy_file(GetEditorExecutable(), editor));
	for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(GetEditorExecutable().parent_path()))
	{
		if (entry.path().extension() == ".dll")
			REQUIRE(std::filesystem::copy_file(entry.path(), bin / entry.path().filename()));
	}

	// The command line names the editor of the build, and makes no copy.
	CHECK(std::filesystem::equivalent(FileSystem::ToPath(GetCommandLine(launcher, {})[0]), editor));
	CHECK(ListSessionCopies(bin).empty());

	// A session runs a copy next to the editor, where it finds what the editor runs with.
	std::string name = GetServedEditorName(launcher);
	std::vector<std::filesystem::path> copies = ListSessionCopies(bin);
	REQUIRE(copies.size() == 1);
	const std::filesystem::path first = copies[0];
	CHECK(first.extension() == ".exe");
	CHECK(FileSystem::ToString(first.stem()) == name);
	CHECK(std::filesystem::file_size(first) == std::filesystem::file_size(editor));

	// Another session of the same build runs the same copy.
	CHECK(GetServedEditorName(launcher) == name);
	CHECK(ListSessionCopies(bin) == copies);

	// An editor that is built again is copied anew. The copy of a session that still runs,
	// which Windows removes as little as a file that is open, stays where it is.
	std::filesystem::path second;
	{
		const std::ifstream running(first, std::ios::binary);
		REQUIRE(running.is_open());
		std::filesystem::last_write_time(editor, std::filesystem::last_write_time(editor) + std::chrono::seconds(2));
		name = GetServedEditorName(launcher);
		copies = ListSessionCopies(bin);
		REQUIRE(copies.size() == 2);
		second = copies[0] == first ? copies[1] : copies[0];
		CHECK(FileSystem::ToString(second.stem()) == name);
		CHECK(FileSystem::IsFile(first));
	}

	// The next session clears away the copy that no session runs any more.
	CHECK(GetServedEditorName(launcher) == name);
	CHECK(ListSessionCopies(bin) == std::vector<std::filesystem::path>{ second });

	// Where the copy cannot be made, as with a directory in its place, the editor of the
	// build runs itself, and the launcher says what that means.
	REQUIRE(std::filesystem::remove(second));
	REQUIRE(std::filesystem::create_directory(second));
	CHECK(GetServedEditorName(launcher) == "StrataEditor");
	CHECK(ListSessionCopies(bin) == std::vector<std::filesystem::path>{ second });
	const ProcessResult result = RunLauncher(launcher, { "--help" });
	CHECK(result.ExitCode == 0);
	CHECK_THAT(result.Output, ContainsSubstring("runs where it is, and cannot be built again meanwhile: it could not be copied: "));
}
#endif

TEST_CASE("The launcher of agents serves the editor to them", "[editor][automation][launcher]")
{
	const Ref<Project> project = CreateTestProject("Mcp-Launcher-Serve", "Space Game");
	const std::filesystem::path log = project->GetProjectDirectory() / "Editor.log";
	const std::filesystem::path input = project->GetProjectDirectory() / "Messages.jsonl";
	REQUIRE(FileSystem::WriteFileText(input,
		R"json({ "jsonrpc": "2.0", "id": 1, "method": "initialize", "params": { "protocolVersion": "2025-11-25", "capabilities": {}, "clientInfo": { "name": "Test", "version": "1" } } })json" "\n"
		R"json({ "jsonrpc": "2.0", "method": "notifications/initialized" })json" "\n"
		R"json({ "jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": { "name": "get_editor_state" } })json" "\n"));

	const ScopedEnvironmentValue editor("STRATA_EDITOR", FileSystem::ToString(GetEditorExecutable()));
	const ProcessResult result = RunLauncher(GetLauncher(), {
		"--project", FileSystem::ToString(project->GetProjectFile()), "--log", FileSystem::ToString(log) },
		ProcessOptions{ .Input = input, .CaptureErrors = false });
	REQUIRE(result.Started);
	INFO("The launcher wrote:\n" << result.Output);
	CHECK(result.ExitCode == 0);

	const std::vector<Json> responses = ParseMessages(result.Output);
	REQUIRE(responses.size() == 2);
	CHECK(responses[0].at("result").at("serverInfo").at("name") == "Strata Editor");
	CHECK(responses[1].at("id") == 2);
	const Json state = ParseJson(responses[1].at("result").at("content")[0].at("text").get<std::string>());
	CHECK(state.at("project").at("name") == "Space Game");
	// It logged no errors, into the file that the launcher passed on.
	const std::optional<std::string> text = FileSystem::ReadFileText(log);
	REQUIRE(text);
	CHECK_THAT(*text, !ContainsSubstring("] [error] "));
}
