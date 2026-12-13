#include "Editor/Automation/AutomationTestUtils.h"
#include "Editor/EditorTestUtils.h"
#include "TestUtils.h"

#include <Editor/Automation/AgentEndpoint.h>
#include <Editor/Automation/FileTools.h>
#include <Editor/Automation/LocalChannel.h>
#include <Editor/EditorLayer.h>

#include <Strata/Core/FileSystem.h>
#include <Strata/Game/Game.h>
#include <Strata/Project/Project.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <optional>
#include <string>
#include <thread>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;

namespace {

	constexpr std::chrono::seconds c_Patience{ 30 };

	// Serves the agents of the editor until @p channel has a line, and gives it back, or no
	// value when the channel closes or nothing comes in time.
	std::optional<std::string> ServeUntilLine(EditorFixture& fixture, LocalChannel& channel)
	{
		const auto deadline = std::chrono::steady_clock::now() + c_Patience;
		while (std::chrono::steady_clock::now() < deadline)
		{
			fixture.GetEditor().ServeAgents();
			if (std::optional<std::string> line = channel.Receive(std::chrono::milliseconds(5)))
				return line;
			if (channel.IsClosed())
				return std::nullopt;
		}
		return std::nullopt;
	}

	// Connects to the endpoint of the editor of @p fixture with @p token, and gives back the
	// connection and the answer, or no answer when the endpoint closed the connection.
	std::pair<Scope<LocalChannel>, std::optional<std::string>> ConnectWith(EditorFixture& fixture, const std::string& token)
	{
		Scope<LocalChannel> channel = LocalChannel::Connect(fixture.GetEditor().GetAgentEndpoint().GetPort());
		REQUIRE(channel);
		REQUIRE(channel->Send(token));
		std::optional<std::string> answer = ServeUntilLine(fixture, *channel);
		return { std::move(channel), std::move(answer) };
	}

	// The side of an agent that reached the endpoint of an editor: requests go over the
	// connection, and the editor serves them between the frames of the test.
	class RemoteAgent
	{
	public:
		RemoteAgent(EditorFixture& fixture, Scope<LocalChannel> channel)
			: m_Fixture(fixture), m_Channel(std::move(channel))
		{
		}

		Json Request(std::string_view method, const Json& params = Json::object())
		{
			Json request;
			request["jsonrpc"] = "2.0";
			request["id"] = m_NextID++;
			request["method"] = std::string(method);
			request["params"] = params;
			REQUIRE(m_Channel->Send(request.dump()));
			const std::optional<std::string> response = ServeUntilLine(m_Fixture, *m_Channel);
			REQUIRE(response);
			const Json json = ParseJson(*response);
			REQUIRE(json.value("id", Json()) == request["id"]);
			return json;
		}

		Json Initialize()
		{
			Json params;
			params["protocolVersion"] = "2025-11-25";
			params["capabilities"] = Json::object();
			params["clientInfo"]["name"] = "Strata Tests";
			params["clientInfo"]["version"] = STRATA_VERSION;
			const Json response = Request("initialize", params);
			REQUIRE(response.contains("result"));
			return response["result"];
		}

		// Calls the tool @p name, and gives back the first text of its result and whether
		// the call failed.
		std::pair<std::string, bool> Call(std::string_view name, const Json& arguments = Json::object())
		{
			Json params;
			params["name"] = std::string(name);
			params["arguments"] = arguments;
			const Json response = Request("tools/call", params);
			REQUIRE(response.contains("result"));
			const Json& result = response["result"];
			return { result["content"][0].value("text", std::string()), result.value("isError", false) };
		}

		LocalChannel& GetChannel() { return *m_Channel; }
	private:
		EditorFixture& m_Fixture;
		Scope<LocalChannel> m_Channel;
		int64_t m_NextID = 1;
	};

	RemoteAgent ConnectAgent(EditorFixture& fixture)
	{
		auto [channel, answer] = ConnectWith(fixture, fixture.GetEditor().GetAgentEndpoint().GetToken());
		REQUIRE(answer == AgentEndpoint::Accepted);
		return RemoteAgent(fixture, std::move(channel));
	}

}

TEST_CASE("Agents reach the editor through its endpoint with its token", "[editor][automation][endpoint]")
{
	EditorFixture fixture;
	AgentEndpoint& endpoint = fixture.GetEditor().GetAgentEndpoint();
	CHECK_FALSE(endpoint.IsOpen());
	CHECK(endpoint.GetPort() == 0);
	CHECK(endpoint.GetToken().empty());
	// Serving does nothing while the endpoint does not listen.
	fixture.GetEditor().ServeAgents();

	REQUIRE(endpoint.Open());
	CHECK(endpoint.IsOpen());
	CHECK(endpoint.GetPort() > 0);
	const std::string token = endpoint.GetToken();
	CHECK(token.size() == 64);
	CHECK(token.find_first_not_of("0123456789abcdef") == std::string::npos);
	// It goes on listening with its token.
	REQUIRE(endpoint.Open());
	CHECK(endpoint.GetToken() == token);

	{
		RemoteAgent agent = ConnectAgent(fixture);
		CHECK(endpoint.IsConnected());
		const Json result = agent.Initialize();
		CHECK(result["serverInfo"]["name"] == "Strata Editor");
		// The agent learns that the user works with the editor too.
		CHECK_THAT(result.value("instructions", std::string()), ContainsSubstring("the user works with and sees"));

		const Json tools = agent.Request("tools/list");
		CHECK(tools["result"]["tools"].size() == GetToolNames().size());
		const auto [state, failed] = agent.Call("get_editor_state");
		CHECK_FALSE(failed);
		CHECK(ParseJson(state)["project"].is_null());
	}

	// The agent goes, and makes room for the next.
	const auto deadline = std::chrono::steady_clock::now() + c_Patience;
	while (endpoint.IsConnected() && std::chrono::steady_clock::now() < deadline)
		fixture.GetEditor().ServeAgents();
	CHECK_FALSE(endpoint.IsConnected());
	RemoteAgent next = ConnectAgent(fixture);
	next.Initialize();
	CHECK(endpoint.IsConnected());
}

TEST_CASE("The endpoint of the editor turns away programs that do not know its token", "[editor][automation][endpoint]")
{
	EditorFixture fixture;
	AgentEndpoint& endpoint = fixture.GetEditor().GetAgentEndpoint();
	REQUIRE(endpoint.Open());

	for (const std::string& wrong : { std::string("0123"), endpoint.GetToken().substr(1), endpoint.GetToken() + "0", std::string(64, '0') })
	{
		INFO("The token sent is '" << wrong << "'");
		const ScopedWarningCounter warnings;
		auto [channel, answer] = ConnectWith(fixture, wrong);
		CHECK_FALSE(answer);
		CHECK(channel->IsClosed());
		CHECK(warnings.GetWarningCount() == 1);
	}
	CHECK_FALSE(endpoint.IsConnected());

	// One that knows it gets in afterwards.
	RemoteAgent agent = ConnectAgent(fixture);
	agent.Initialize();
}

TEST_CASE("The endpoint of the editor serves one agent at a time", "[editor][automation][endpoint]")
{
	EditorFixture fixture;
	AgentEndpoint& endpoint = fixture.GetEditor().GetAgentEndpoint();
	REQUIRE(endpoint.Open());
	RemoteAgent first = ConnectAgent(fixture);
	first.Initialize();

	auto [second, answer] = ConnectWith(fixture, endpoint.GetToken());
	CHECK(answer == AgentEndpoint::Busy);
	CHECK_FALSE(ServeUntilLine(fixture, *second));
	CHECK(second->IsClosed());

	// The first one goes on as if nothing happened.
	const auto [state, failed] = first.Call("get_editor_state");
	CHECK_FALSE(failed);
}

TEST_CASE("The endpoint of the editor closes connections that send no token in time", "[editor][automation][endpoint]")
{
	EditorFixture fixture;
	AgentEndpoint& endpoint = fixture.GetEditor().GetAgentEndpoint();
	REQUIRE(endpoint.Open());
	const Scope<LocalChannel> silent = LocalChannel::Connect(endpoint.GetPort());
	REQUIRE(silent);

	// Meanwhile others get in.
	{
		RemoteAgent agent = ConnectAgent(fixture);
		agent.Initialize();
	}

	const auto start = std::chrono::steady_clock::now();
	CHECK_FALSE(ServeUntilLine(fixture, *silent));
	CHECK(silent->IsClosed());
	CHECK(std::chrono::steady_clock::now() - start < AgentEndpoint::HandshakeTime + std::chrono::seconds(5));
}

TEST_CASE("The endpoint of the editor takes no more than a token from programs it has not let in", "[editor][automation][endpoint]")
{
	EditorFixture fixture;
	REQUIRE(fixture.GetEditor().GetAgentEndpoint().Open());

	// A line longer than any token is not read to its end: the connection is closed at once.
	fixture.ExpectErrors(1);
	auto [channel, answer] = ConnectWith(fixture, std::string(AgentEndpoint::MaxTokenLineLength + 1, 'a'));
	CHECK_FALSE(answer);
	CHECK(channel->IsClosed());

	// Agents come in as ever.
	RemoteAgent agent = ConnectAgent(fixture);
	agent.Initialize();
	CHECK_FALSE(agent.Call("get_editor_state").second);
}

TEST_CASE("The editor goes on while its agent takes nothing of what it answers, and lets the agent go in the end", "[editor][automation][endpoint]")
{
	const Ref<Project> project = CreateTestProject("Agent-Endpoint-Stall");
	EditorSpecification specification;
	specification.ProjectFile = project->GetProjectFile();
	EditorFixture fixture(specification);
	AgentEndpoint& endpoint = fixture.GetEditor().GetAgentEndpoint();
	REQUIRE(endpoint.Open());
	RemoteAgent agent = ConnectAgent(fixture);
	agent.Initialize();
	const std::string text(FileTools::MaxTextSize, 'x');
	REQUIRE_FALSE(agent.Call("write_file", { { "path", "Large.txt" }, { "text", text } }).second);

	// Far more is asked for than the connection holds, and none of it is read.
	for (int i = 0; i < 64; i++)
	{
		Json request;
		request["jsonrpc"] = "2.0";
		request["id"] = 1000 + i;
		request["method"] = "tools/call";
		request["params"]["name"] = "read_file";
		request["params"]["arguments"]["path"] = "Large.txt";
		REQUIRE(agent.GetChannel().Send(request.dump()));
	}

	// The editor handles what fits and goes on drawing; no call takes long.
	const ScopedWarningCounter warnings;
	const auto start = std::chrono::steady_clock::now();
	std::chrono::steady_clock::duration longest{};
	while (endpoint.IsConnected() && std::chrono::steady_clock::now() - start < AgentEndpoint::StallTime + c_Patience)
	{
		const auto before = std::chrono::steady_clock::now();
		fixture.GetEditor().ServeAgents();
		longest = std::max(longest, std::chrono::steady_clock::now() - before);
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	CHECK_FALSE(endpoint.IsConnected());
	CHECK(std::chrono::steady_clock::now() - start >= AgentEndpoint::StallTime);
	CHECK(longest < std::chrono::seconds(2));
	CHECK(warnings.GetWarningCount() == 1);

	// The agent reads what came before the editor let it go, and then nothing more.
	int answers = 0;
	while (agent.GetChannel().Receive(c_Patience))
		answers++;
	CHECK(answers > 0);
	CHECK(answers < 64);
	CHECK(agent.GetChannel().IsClosed());
}

TEST_CASE("A game that waits for the tools of an agent plays on by itself once the agent has gone", "[editor][automation][endpoint]")
{
	const Ref<Project> project = CreateTestProject("Agent-Endpoint-Waiting-Game");
	EditorSpecification specification;
	specification.ProjectFile = project->GetProjectFile();
	EditorFixture fixture(specification);
	EditorLayer& editor = fixture.GetEditor();
	AgentEndpoint& endpoint = editor.GetAgentEndpoint();
	REQUIRE(endpoint.Open());
	{
		RemoteAgent agent = ConnectAgent(fixture);
		agent.Initialize();
		REQUIRE_FALSE(agent.Call("play_game", { { "wait_for_tools", true } }).second);
		REQUIRE(editor.DoesGameWaitForTools());
	}

	// The connection closes with the agent.
	const auto deadline = std::chrono::steady_clock::now() + c_Patience;
	while (endpoint.IsConnected() && std::chrono::steady_clock::now() < deadline)
	{
		editor.ServeAgents();
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	REQUIRE_FALSE(endpoint.IsConnected());
	CHECK(editor.GetGame() != nullptr);
	CHECK_FALSE(editor.DoesGameWaitForTools());
	CHECK_FALSE(editor.GetGame()->IsHeld());
}

TEST_CASE("The endpoint of the editor answers what an agent sent before it finished, and closes then", "[editor][automation][endpoint]")
{
	EditorFixture fixture;
	REQUIRE(fixture.GetEditor().GetAgentEndpoint().Open());
	RemoteAgent agent = ConnectAgent(fixture);
	agent.Initialize();

	Json request;
	request["jsonrpc"] = "2.0";
	request["id"] = 7;
	request["method"] = "tools/list";
	REQUIRE(agent.GetChannel().Send(request.dump()));
	agent.GetChannel().FinishSending();

	const std::optional<std::string> response = ServeUntilLine(fixture, agent.GetChannel());
	REQUIRE(response);
	CHECK(ParseJson(*response)["id"] == 7);
	CHECK_FALSE(ServeUntilLine(fixture, agent.GetChannel()));
	CHECK(agent.GetChannel().IsClosed());
	CHECK_FALSE(fixture.GetEditor().GetAgentEndpoint().IsConnected());
}

TEST_CASE("Agents that share the editor with the user leave it to the user whether to drop unsaved changes", "[editor][automation][endpoint]")
{
	const Ref<Project> project = CreateTestProject("Agent-Endpoint-Question");
	EditorSpecification specification;
	specification.ProjectFile = project->GetProjectFile();
	EditorFixture fixture(specification);
	REQUIRE(fixture.GetEditor().GetAgentEndpoint().Open());
	RemoteAgent agent = ConnectAgent(fixture);
	agent.Initialize();

	// The user asks for a new scene with unsaved changes, and the editor asks what of them.
	fixture.GetScene().CreateEntity("Work of the user");
	fixture.ClickItem("File");
	fixture.ClickItem("New Scene", "File");
	fixture.RunFrames(2);
	REQUIRE(fixture.GetEditor().IsAskingToDropChanges());

	// The answer is the user's.
	const Json click = { { "item", "Don't Save" } };
	const Json keys = { { "actions", Json::array({ { { "key_down", "ENTER" } }, { { "key_up", "ENTER" } } }) } };
	for (const auto& [name, arguments] : { std::pair{ "click_ui_item", click }, std::pair{ "send_ui_input", keys } })
	{
		INFO("The tool is " << name);
		const auto [text, failed] = agent.Call(name, arguments);
		CHECK(failed);
		CHECK_THAT(text, ContainsSubstring("for the user to answer"));
	}
	CHECK(fixture.GetEditor().IsAskingToDropChanges());
	fixture.FindEntity("Work of the user");

	// Once the user has answered, the agent uses the interface again.
	fixture.ClickItem("Cancel");
	fixture.RunFrames(2);
	CHECK_FALSE(fixture.GetEditor().IsAskingToDropChanges());
	CHECK_FALSE(agent.Call("click_ui_item", { { "item", "Hierarchy" } }).second);
	fixture.FindEntity("Work of the user");
}

TEST_CASE("Agents that share the editor with the user keep the unsaved changes of the scene", "[editor][automation][endpoint]")
{
	const Ref<Project> project = CreateTestProject("Agent-Endpoint-Unsaved");
	const std::string projectFile = FileSystem::ToString(project->GetProjectFile());
	EditorSpecification specification;
	specification.ProjectFile = project->GetProjectFile();
	EditorFixture fixture(specification);
	REQUIRE(fixture.GetEditor().GetAgentEndpoint().Open());
	RemoteAgent agent = ConnectAgent(fixture);
	agent.Initialize();

	// Without changes, a scene can be replaced. The project has no scene file yet.
	CHECK_FALSE(agent.Call("save_scene", { { "path", "Scenes/Main.stscene" } }).second);
	CHECK_FALSE(agent.Call("new_scene").second);
	CHECK_FALSE(agent.Call("open_scene", { { "path", "Scenes/Main.stscene" } }).second);

	// The user changes the scene.
	fixture.GetScene().CreateEntity("Work of the user");
	REQUIRE(fixture.GetEditor().HasUnsavedChanges());

	const std::string otherDirectory = FileSystem::ToString(CreateCleanDirectory("Agent-Endpoint-Unsaved-Other"));
	const std::vector<std::pair<std::string, Json>> calls = {
		{ "new_scene", Json::object() },
		{ "open_scene", { { "path", "Scenes/Main.stscene" } } },
		{ "write_file", { { "path", "Scenes/Main.stscene" }, { "text", "{}" } } },
		{ "close_project", Json::object() },
		{ "open_project", { { "project_file", projectFile } } },
		{ "new_project", { { "directory", otherDirectory }, { "name", "Other" } } },
	};
	for (const auto& [name, arguments] : calls)
	{
		INFO("The tool is " << name);
		const auto [text, failed] = agent.Call(name, arguments);
		CHECK(failed);
		CHECK_THAT(text, ContainsSubstring("has changes that are not saved") && ContainsSubstring("save_scene"));
		CHECK(fixture.GetEditor().HasUnsavedChanges());
		fixture.FindEntity("Work of the user");
	}

	// Files other than that of the scene are written as ever.
	CHECK_FALSE(agent.Call("write_file", { { "path", "Notes.txt" }, { "text", "kept" } }).second);

	// Once the changes are saved, the scene can be replaced.
	CHECK_FALSE(agent.Call("save_scene").second);

	// Steps that undo took back are the work of the user too.
	fixture.GetScene().CreateEntity("More work of the user");
	CHECK_FALSE(agent.Call("undo").second);
	REQUIRE_FALSE(fixture.GetEditor().HasUnsavedChanges());
	for (const char* name : { "new_scene", "close_project" })
	{
		INFO("The tool is " << name);
		const auto [text, failed] = agent.Call(name);
		CHECK(failed);
		CHECK_THAT(text, ContainsSubstring("undo took back") && ContainsSubstring("redo"));
	}
	CHECK_FALSE(agent.Call("redo").second);
	fixture.FindEntity("More work of the user");
	CHECK_FALSE(agent.Call("save_scene").second);

	CHECK_FALSE(agent.Call("new_scene").second);
	CHECK_FALSE(agent.Call("close_project").second);
	CHECK(fixture.GetEditor().GetProject() == nullptr);
}
