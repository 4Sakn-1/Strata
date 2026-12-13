#include "Editor/Automation/AutomationTestUtils.h"
#include "Editor/EditorTestUtils.h"
#include "GraphicsTestUtils.h"
#include "NoticesTestUtils.h"
#include "TestUtils.h"

#include <Editor/EditorCommandLine.h>

#include <Strata/Core/FileSystem.h>
#include <Strata/Project/Project.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;

namespace {

	// Runs a headless editor that serves an agent whose messages are @p messages, one a line,
	// with the project @p project and the log @p log, and gives back the responses it wrote.
	std::vector<Json> ServeAgent(const Project& project, const std::filesystem::path& log, const std::vector<std::string>& messages)
	{
		std::string input;
		for (const std::string& message : messages)
			input += message + "\n";
		const std::filesystem::path inputFile = project.GetProjectDirectory() / "Messages.jsonl";
		REQUIRE(FileSystem::WriteFileText(inputFile, input));

		// The log goes to the standard error, which is not the agent's.
		const ProcessResult result = RunProcess(GetEditorExecutable(), {
			"--mcp", "--headless", "--project", FileSystem::ToString(project.GetProjectFile()), "--log", FileSystem::ToString(log) },
			ProcessOptions{ .Input = inputFile, .CaptureErrors = false });
		REQUIRE(result.Started);
		INFO("The editor wrote:\n" << result.Output);
		CHECK(result.ExitCode == 0);

		// One line for each response, and nothing else.
		return ParseMessages(result.Output);
	}

}

TEST_CASE("The editor answers its command line before it opens", "[editor][app]")
{
	SECTION("with how to use it")
	{
		const ProcessResult result = RunProcess(GetEditorExecutable(), { "--help" });
		REQUIRE(result.Started);
		CHECK(result.ExitCode == 0);
		CHECK(result.Output == EditorCommandLine::GetUsage(FileSystem::ToString(GetEditorExecutable().stem())));
	}

	SECTION("with its version")
	{
		const ProcessResult result = RunProcess(GetEditorExecutable(), { "--version" });
		REQUIRE(result.Started);
		CHECK(result.ExitCode == 0);
		CHECK(result.Output == "Strata " STRATA_VERSION "\n");
	}

	SECTION("with the exit code of command lines that it cannot use")
	{
		const ProcessResult result = RunProcess(GetEditorExecutable(), { "--headless", "--speed", "2" });
		REQUIRE(result.Started);
		CHECK(result.ExitCode == 2);
		CHECK_THAT(result.Output, ContainsSubstring("'--speed' is not an option of the editor"));
	}
}

TEST_CASE("The editor runs headless with the project that its command line names", "[editor][app]")
{
	const Ref<Project> project = CreateTestProject("Editor-App-Headless", "Grüße ✓ Game");
	Scene scene;
	scene.CreateEntity("Ship");
	const std::filesystem::path sceneFile = project->GetAssetDirectory() / "Scenes" / "Level.stscene";
	REQUIRE(SceneSerializer::Save(scene, sceneFile));
	project->GetSpecification().StartScene = "Scenes/Level.stscene";
	REQUIRE(project->Save());
	const std::optional<std::string> sceneText = FileSystem::ReadFileText(sceneFile);
	REQUIRE(sceneText);

	const std::filesystem::path log = project->GetProjectDirectory() / "Logs" / FileSystem::ToPath("Editor ✓.log");
	const ProcessResult result = RunProcess(GetEditorExecutable(), {
		"--headless", "--frames", "10", "--project", FileSystem::ToString(project->GetProjectFile()), "--log", FileSystem::ToString(log) });
	REQUIRE(result.Started);
	INFO("The editor wrote:\n" << result.Output);
	CHECK(result.ExitCode == 0);

	const std::optional<std::string> text = FileSystem::ReadFileText(log);
	REQUIRE(text);
	CHECK_THAT(*text, ContainsSubstring("Opened the project 'Grüße ✓ Game'"));
	CHECK_THAT(*text, ContainsSubstring("Opened the scene 'Scenes/Level.stscene'"));
	CHECK_THAT(*text, ContainsSubstring("Closed the project 'Grüße ✓ Game'"));
	CHECK_THAT(*text, !ContainsSubstring("] [error] "));

	// The editor changes nothing that it is not asked to.
	CHECK(FileSystem::ReadFileText(sceneFile) == sceneText);
}

TEST_CASE("The editor starts without a project that it cannot open", "[editor][app]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Editor-App-Missing");
	const std::filesystem::path log = directory / "Editor.log";
	const ProcessResult result = RunProcess(GetEditorExecutable(), {
		"--headless", "--frames=3", "--project", FileSystem::ToString(directory / "Missing.stproj"), "--log", FileSystem::ToString(log) });
	REQUIRE(result.Started);
	INFO("The editor wrote:\n" << result.Output);
	CHECK(result.ExitCode == 0);

	// The log says why.
	const std::optional<std::string> text = FileSystem::ReadFileText(log);
	REQUIRE(text);
	CHECK_THAT(*text, ContainsSubstring("] [error] "));
	CHECK_THAT(*text, ContainsSubstring("Missing.stproj"));
	CHECK_THAT(*text, !ContainsSubstring("Opened the project"));
}

TEST_CASE("The editor serves AI agents through its standard input and output", "[editor][app]")
{
	const Ref<Project> project = CreateTestProject("Editor-App-Mcp", "Space Game");
	const std::filesystem::path log = project->GetProjectDirectory() / "Editor.log";
	const std::vector<Json> responses = ServeAgent(*project, log, {
		R"json({ "jsonrpc": "2.0", "id": 1, "method": "initialize", "params": { "protocolVersion": "2025-11-25", "capabilities": {}, "clientInfo": { "name": "Test", "version": "1" } } })json",
		R"json({ "jsonrpc": "2.0", "method": "notifications/initialized" })json",
		R"json({ "jsonrpc": "2.0", "id": 2, "method": "tools/list" })json",
		R"json({ "jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": { "name": "write_file", "arguments": { "path": "Scripts/Player.py", "text": "class Player: pass\n" } } })json",
		"no JSON",
		R"json({ "jsonrpc": "2.0", "id": 4, "method": "ping" })json",
	});

	REQUIRE(responses.size() == 5);
	CHECK(responses[0].at("id") == 1);
	CHECK(responses[0].at("result").at("protocolVersion") == "2025-11-25");
	CHECK(responses[0].at("result").at("serverInfo").at("name") == "Strata Editor");
	CHECK(responses[1].at("id") == 2);
	std::vector<std::string> names;
	for (const Json& tool : responses[1].at("result").at("tools"))
		names.push_back(tool.at("name").get<std::string>());
	CHECK(names == GetToolNames());
	CHECK(responses[2].at("id") == 3);
	CHECK(responses[2].at("result").at("isError") == false);
	CHECK(ParseJson(responses[2].at("result").at("content")[0].at("text").get<std::string>()).at("path") == "Scripts/Player.py");
	CHECK(responses[3].at("id").is_null());
	CHECK(responses[3].at("error").at("code") == -32700);
	CHECK(responses[4].at("id") == 4);
	CHECK(responses[4].at("result") == Json::object());

	CHECK(FileSystem::ReadFileText(project->GetAssetDirectory() / "Scripts" / "Player.py") == "class Player: pass\n");
	const std::optional<std::string> text = FileSystem::ReadFileText(log);
	REQUIRE(text);
	CHECK_THAT(*text, ContainsSubstring("Wrote 'Scripts/Player.py'"));
	CHECK_THAT(*text, !ContainsSubstring("] [error] "));
}

TEST_CASE("A headless editor shows agents the game in the first frames that it runs", "[editor][app]")
{
	// No frame has run when the game starts, and so every window of the editor appears in one
	// frame with that of the game, which is in front all the same.
	const Ref<Project> project = CreateTestProject("Editor-App-Mcp-Game", "Space Game");
	const std::filesystem::path log = project->GetProjectDirectory() / "Editor.log";
	const std::vector<Json> responses = ServeAgent(*project, log, {
		R"json({ "jsonrpc": "2.0", "id": 1, "method": "initialize", "params": { "protocolVersion": "2025-11-25", "capabilities": {}, "clientInfo": { "name": "Test", "version": "1" } } })json",
		R"json({ "jsonrpc": "2.0", "method": "notifications/initialized" })json",
		R"json({ "jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": { "name": "play_game" } })json",
		R"json({ "jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": { "name": "run_frames", "arguments": { "frames": 3 } } })json",
		R"json({ "jsonrpc": "2.0", "id": 4, "method": "tools/call", "params": { "name": "capture_game" } })json",
	});

	REQUIRE(responses.size() == 4);
	CHECK(responses[1].at("result").at("isError") == false);
	CHECK(responses[2].at("result").at("isError") == false);
	const Json& content = responses[3].at("result").at("content");
	const std::string text = content.at(0).at("text").get<std::string>();
	if (text == "The editor has no graphics device to draw with, and so makes no pictures.")
		EndWithoutGraphicsDevice();

	INFO("capture_game gave back: " << text);
	REQUIRE(responses[3].at("result").at("isError") == false);
	CHECK(ParseJson(text).at("game").at("picture").is_array());
	size_t pictures = 0;
	for (const Json& item : content)
		pictures += item.at("type") == "image" && item.at("mimeType") == "image/png" ? 1 : 0;
	CHECK(pictures == 1);
}

TEST_CASE("The editor serves agents of the revision of 2026-07-28, and ends with their messages", "[editor][app]")
{
	const Ref<Project> project = CreateTestProject("Editor-App-Mcp-Modern", "Space Game");
	const std::filesystem::path log = project->GetProjectDirectory() / "Editor.log";

	// No messages: the editor closes at once.
	CHECK(ServeAgent(*project, log, {}).empty());

	const std::vector<Json> responses = ServeAgent(*project, log, {
		R"json({ "jsonrpc": "2.0", "id": "a", "method": "server/discover", "params": { "_meta": { "io.modelcontextprotocol/protocolVersion": "2026-07-28", "io.modelcontextprotocol/clientCapabilities": {} } } })json",
		R"json({ "jsonrpc": "2.0", "id": "b", "method": "tools/call", "params": { "name": "get_editor_state", "_meta": { "io.modelcontextprotocol/protocolVersion": "2026-07-28", "io.modelcontextprotocol/clientCapabilities": {} } } })json",
	});
	REQUIRE(responses.size() == 2);
	CHECK(responses[0].at("result").at("supportedVersions") == Json::array({ "2026-07-28" }));
	CHECK(responses[1].at("id") == "b");
	const Json state = ParseJson(responses[1].at("result").at("content")[0].at("text").get<std::string>());
	CHECK(state.at("project").at("name") == "Space Game");
}

TEST_CASE("The notices of the editor name every component of the editor and of games", "[editor][app]")
{
	const std::optional<std::string> notices = FileSystem::ReadFileText(GetEditorExecutable().parent_path() / "THIRD_PARTY_NOTICES.txt");
	REQUIRE(notices);
	CheckNotices(*notices, { "Components that become part of games", "Components of the editor" });
}
