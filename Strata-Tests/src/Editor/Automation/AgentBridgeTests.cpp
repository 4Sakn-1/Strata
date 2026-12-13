#include "Editor/Automation/AutomationTestUtils.h"
#include "Editor/EditorTestUtils.h"
#include "TestUtils.h"

#include <Editor/Automation/AgentEndpoint.h>
#include <Editor/Automation/LocalChannel.h>
#include <Editor/Automation/LocalListener.h>
#include <Editor/EditorLayer.h>

#include <Strata/Core/FileSystem.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;

namespace {

	constexpr std::chrono::seconds c_Patience{ 60 };

	// Writes @p messages, one a line, into a file of @p directory for the standard input of
	// the bridge.
	std::filesystem::path WriteMessages(const std::filesystem::path& directory, const std::vector<std::string>& messages)
	{
		std::string input;
		for (const std::string& message : messages)
			input += message + "\n";
		const std::filesystem::path file = directory / "Messages.jsonl";
		REQUIRE(FileSystem::WriteFileText(file, input));
		return file;
	}

	// Runs "StrataEditor --connect <port>" with @p token and @p input while the editor of
	// @p fixture serves its agents, and gives back what the bridge wrote and its exit code.
	// What it logs goes to the output only when @p captureErrors.
	ProcessResult RunBridge(EditorFixture& fixture, uint16_t port, const std::string& token, const std::filesystem::path& input, bool captureErrors)
	{
		const ScopedEnvironmentValue variable(AgentEndpoint::TokenVariable, token);
		std::atomic<bool> done = false;
		ProcessResult result;
		std::thread bridge([&]
		{
			result = RunProcess(GetEditorExecutable(), { "--connect", std::to_string(port) }, ProcessOptions{ .Input = input, .CaptureErrors = captureErrors });
			done = true;
		});

		// A bridge that does not end in time ends with the editor that closes its connection.
		const auto deadline = std::chrono::steady_clock::now() + c_Patience;
		while (!done && std::chrono::steady_clock::now() < deadline)
		{
			fixture.GetEditor().ServeAgents();
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		const bool inTime = done;
		bridge.join();
		CHECK(inTime);
		REQUIRE(result.Started);
		return result;
	}

	Json MakeRequest(int64_t id, std::string_view method, const Json& params = Json::object())
	{
		Json request;
		request["jsonrpc"] = "2.0";
		request["id"] = id;
		request["method"] = std::string(method);
		request["params"] = params;
		return request;
	}

}

TEST_CASE("Agents that speak through their standard input reach the editor through the bridge", "[editor][automation][bridge]")
{
	EditorFixture fixture;
	AgentEndpoint& endpoint = fixture.GetEditor().GetAgentEndpoint();
	REQUIRE(endpoint.Open());

	Json initialize;
	initialize["protocolVersion"] = "2025-11-25";
	initialize["capabilities"] = Json::object();
	initialize["clientInfo"]["name"] = "Strata Tests";
	initialize["clientInfo"]["version"] = STRATA_VERSION;
	Json initialized;
	initialized["jsonrpc"] = "2.0";
	initialized["method"] = "notifications/initialized";
	Json call;
	call["name"] = "get_editor_state";
	call["arguments"] = Json::object();

	const std::filesystem::path directory = CreateCleanDirectory("Agent-Bridge-Messages");
	const std::filesystem::path input = WriteMessages(directory, {
		MakeRequest(1, "initialize", initialize).dump(), initialized.dump(), MakeRequest(2, "tools/list").dump(), MakeRequest(3, "tools/call", call).dump() });

	// The standard output is the agent's: it holds the responses, one a line, and nothing else.
	const ProcessResult result = RunBridge(fixture, endpoint.GetPort(), endpoint.GetToken(), input, false);
	INFO("The bridge wrote:\n" << result.Output);
	CHECK(result.ExitCode == 0);
	const std::vector<Json> responses = ParseMessages(result.Output);
	REQUIRE(responses.size() == 3);
	CHECK(responses[0]["id"] == 1);
	CHECK(responses[0]["result"]["serverInfo"]["name"] == "Strata Editor");
	CHECK(responses[1]["id"] == 2);
	CHECK(responses[1]["result"]["tools"].size() == GetToolNames().size());
	CHECK(responses[2]["id"] == 3);
	CHECK_FALSE(responses[2]["result"].value("isError", false));

	// The editor let the agent go once it had answered.
	CHECK_FALSE(endpoint.IsConnected());
}

TEST_CASE("The bridge says why it cannot connect an agent to the editor", "[editor][automation][bridge]")
{
	EditorFixture fixture;
	AgentEndpoint& endpoint = fixture.GetEditor().GetAgentEndpoint();
	REQUIRE(endpoint.Open());
	const std::filesystem::path directory = CreateCleanDirectory("Agent-Bridge-Failures");
	const std::filesystem::path input = WriteMessages(directory, { MakeRequest(1, "tools/list").dump() });

	SECTION("without the token")
	{
		const ProcessResult result = RunBridge(fixture, endpoint.GetPort(), "", input, true);
		CHECK(result.ExitCode == 2);
		CHECK_THAT(result.Output, ContainsSubstring(AgentEndpoint::TokenVariable));
	}

	SECTION("with another token")
	{
		const ScopedWarningCounter warnings;
		const ProcessResult result = RunBridge(fixture, endpoint.GetPort(), std::string(64, 'f'), input, true);
		CHECK(result.ExitCode == 1);
		CHECK_THAT(result.Output, ContainsSubstring("did not let the agent in"));
		CHECK(warnings.GetWarningCount() == 1);
	}

	SECTION("while another agent is connected")
	{
		const Scope<LocalChannel> other = LocalChannel::Connect(endpoint.GetPort());
		REQUIRE(other);
		REQUIRE(other->Send(endpoint.GetToken()));
		const auto deadline = std::chrono::steady_clock::now() + c_Patience;
		while (!endpoint.IsConnected() && std::chrono::steady_clock::now() < deadline)
			fixture.GetEditor().ServeAgents();
		REQUIRE(endpoint.IsConnected());

		const ProcessResult result = RunBridge(fixture, endpoint.GetPort(), endpoint.GetToken(), input, true);
		CHECK(result.ExitCode == 1);
		CHECK_THAT(result.Output, ContainsSubstring("Another agent is connected"));
	}

	SECTION("where no editor listens")
	{
		uint16_t port = 0;
		{
			const Scope<LocalListener> listener = LocalListener::Listen();
			REQUIRE(listener);
			port = listener->GetPort();
		}
		const ProcessResult result = RunBridge(fixture, port, endpoint.GetToken(), input, true);
		CHECK(result.ExitCode == 1);
		CHECK_THAT(result.Output, ContainsSubstring("No editor listens on port " + std::to_string(port)));
	}
}

TEST_CASE("The bridge ends when the editor closes the connection first", "[editor][automation][bridge]")
{
	// An endpoint that lets the bridge in and closes the connection, as an editor that closes:
	// a listener of the test itself, which answers as the endpoint does.
	const Scope<LocalListener> listener = LocalListener::Listen();
	REQUIRE(listener);
	const std::string token(64, 'a');
	const ScopedEnvironmentValue variable(AgentEndpoint::TokenVariable, token);

	// The input of the bridge does not end before the editor goes: it is the input of a
	// program that waits.
	const std::filesystem::path directory = CreateCleanDirectory("Agent-Bridge-Closed");
	const std::filesystem::path script = directory / "Agent.py";
	REQUIRE(FileSystem::WriteFileText(script,
		"import subprocess, sys, time\n"
		"bridge = subprocess.Popen([sys.argv[1], '--connect', sys.argv[2]], stdin=subprocess.PIPE)\n"
		"sys.exit(bridge.wait(timeout=60))\n"));

	std::optional<ProcessResult> result;
	std::thread agent([&]
	{
		result = RunProcess(GetPythonExecutable(), { "-I", FileSystem::ToString(script), FileSystem::ToString(GetEditorExecutable()), std::to_string(listener->GetPort()) });
	});

	Scope<LocalChannel> bridge;
	const auto deadline = std::chrono::steady_clock::now() + c_Patience;
	while (!bridge && std::chrono::steady_clock::now() < deadline)
	{
		bridge = listener->TryAccept();
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	std::optional<std::string> sent;
	if (bridge)
	{
		sent = bridge->Receive(c_Patience);
		bridge->Send(AgentEndpoint::Accepted);
		bridge.reset();
	}
	agent.join();

	REQUIRE(sent);
	CHECK(*sent == token);
	REQUIRE(result);
	INFO("The bridge wrote:\n" << result->Output);
	CHECK(result->ExitCode == 1);
	CHECK_THAT(result->Output, ContainsSubstring("The editor closed the connection"));
}
