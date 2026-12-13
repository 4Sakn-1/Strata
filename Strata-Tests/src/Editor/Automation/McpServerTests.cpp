#include "Editor/Automation/AutomationTestUtils.h"
#include "TestUtils.h"

#include <Editor/Automation/McpServer.h>

#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	constexpr std::string_view c_Modern = "2026-07-28";

	// A server with a tool "echo", which gives back its text and counts its calls, and a tool
	// "picture", which gives back an image and says that it failed.
	class EchoServer
	{
	public:
		EchoServer()
			: m_Server({ "Echo Server", "1.2.3", "Echoes what it is given." })
		{
			m_Server.AddTool({
				.Name = "echo",
				.Title = "Echo",
				.Description = "Gives back its text.",
				.InputSchema = ParseJson(R"json({
					"type": "object",
					"properties": { "text": { "type": "string" } },
					"required": [ "text" ],
					"additionalProperties": false
				})json"),
				.ReadOnly = true,
				.Call = [this](const Json& arguments)
				{
					m_Calls++;
					return McpToolResult::Text(arguments.at("text").get<std::string>());
				}
			});

			m_Server.AddTool({
				.Name = "picture",
				.Title = "Picture",
				.Description = "Gives back a picture, and fails.",
				.InputSchema = ParseJson(R"json({ "type": "object" })json"),
				.Destructive = true,
				.Call = [](const Json&)
				{
					McpToolResult result = McpToolResult::Error("The picture is not \xFF finished.");
					result.Content.push_back({ McpContent::Type::Image, "iVBORw0KGgo=", "image/png" });
					return result;
				}
			});
		}

		McpServer& Get() { return m_Server; }
		int GetCalls() const { return m_Calls; }

		// The response to @p message, parsed, or null when there is none.
		Json Send(std::string_view message)
		{
			const std::optional<std::string> response = m_Server.HandleMessage(message);
			if (!response)
				return nullptr;

			// Responses take one line each.
			CHECK(response->find('\n') == std::string::npos);
			return ParseJson(*response);
		}

		Json SendValue(const Json& message)
		{
			return Send(message.dump());
		}

		// The response to the request @p method with @p params and the identifier @p id.
		Json Request(const std::string& method, const Json& params = nullptr, const Json& id = 1)
		{
			Json request;
			request["jsonrpc"] = "2.0";
			request["id"] = id;
			request["method"] = method;
			if (!params.is_null())
				request["params"] = params;
			return SendValue(request);
		}

		// The response to the request @p method of 2026-07-28 with @p params.
		Json ModernRequest(const std::string& method, Json params = Json::object())
		{
			params["_meta"]["io.modelcontextprotocol/protocolVersion"] = c_Modern;
			params["_meta"]["io.modelcontextprotocol/clientCapabilities"] = Json::object();
			return Request(method, params);
		}

		Json Initialize(const std::string& version = "2025-11-25")
		{
			Json params;
			params["protocolVersion"] = version;
			params["capabilities"] = Json::object();
			params["clientInfo"]["name"] = "Test Client";
			params["clientInfo"]["version"] = "1.0";
			return Request("initialize", params);
		}
	private:
		McpServer m_Server;
		int m_Calls = 0;
	};

	// The code of the error that @p response holds, or 0 when it holds none.
	int GetErrorCode(const Json& response)
	{
		if (!response.contains("error"))
			return 0;
		return response["error"].at("code").get<int>();
	}

	std::string GetErrorMessage(const Json& response)
	{
		REQUIRE(response.contains("error"));
		return response["error"].at("message").get<std::string>();
	}

	Json CallParams(const std::string& name, const Json& arguments)
	{
		Json params;
		params["name"] = name;
		if (!arguments.is_null())
			params["arguments"] = arguments;
		return params;
	}

}

TEST_CASE("MCP servers begin sessions of the revisions before 2026 with initialize", "[editor][automation][mcp]")
{
	EchoServer server;

	// Before the session begins, only "ping" is answered.
	CHECK(server.Request("ping").at("result") == Json::object());
	const Json early = server.Request("tools/list");
	CHECK(GetErrorCode(early) == McpServer::InvalidParams);
	CHECK(GetErrorMessage(early).starts_with("The request names no revision of the protocol"));
	CHECK(server.Get().GetSessionVersion().empty());

	const Json response = server.Initialize("2025-06-18");
	CHECK(response.at("jsonrpc") == "2.0");
	CHECK(response.at("id") == 1);
	const Json& result = response.at("result");
	CHECK(result.at("protocolVersion") == "2025-06-18");
	CHECK(result.at("capabilities") == ParseJson(R"json({ "tools": { "listChanged": false } })json"));
	CHECK(result.at("serverInfo") == ParseJson(R"json({ "name": "Echo Server", "version": "1.2.3" })json"));
	CHECK(result.at("instructions") == "Echoes what it is given.");
	CHECK(server.Get().GetSessionVersion() == "2025-06-18");

	// The notification that ends the handshake takes no response.
	CHECK(server.Send(R"json({ "jsonrpc": "2.0", "method": "notifications/initialized" })json").is_null());

	const Json tools = server.Request("tools/list", nullptr, "list");
	CHECK(tools.at("id") == "list");
	CHECK(tools.at("result").at("tools").size() == 2);
	CHECK_FALSE(tools.at("result").contains("resultType"));
	CHECK(server.Request("ping", Json::object()).at("result") == Json::object());

	// Methods of other revisions are not there.
	CHECK(GetErrorCode(server.Request("server/discover")) == McpServer::MethodNotFound);
	CHECK(GetErrorMessage(server.Request("resources/list")) == "The server has no method 'resources/list'");
}

TEST_CASE("MCP servers answer initialize with a revision that they speak", "[editor][automation][mcp]")
{
	for (const std::string version : { "2024-11-05", "2025-03-26", "2025-06-18", "2025-11-25" })
	{
		EchoServer server;
		CHECK(server.Initialize(version).at("result").at("protocolVersion") == version);
	}

	// The newest revision that begins with initialize, for the client to decide whether it
	// speaks it too.
	for (const std::string version : { "2099-01-01", "2026-07-28", "" })
	{
		EchoServer server;
		CHECK(server.Initialize(version).at("result").at("protocolVersion") == "2025-11-25");
	}

	EchoServer server;
	CHECK(GetErrorCode(server.Request("initialize", Json::object())) == McpServer::InvalidParams);
	CHECK(GetErrorCode(server.Request("initialize", ParseJson(R"json({ "protocolVersion": 20250618 })json"))) == McpServer::InvalidParams);
	CHECK(server.Get().GetSessionVersion().empty());
}

TEST_CASE("MCP servers answer requests that name the revision of 2026-07-28", "[editor][automation][mcp]")
{
	EchoServer server;

	const Json discovered = server.ModernRequest("server/discover");
	const Json& result = discovered.at("result");
	CHECK(result.at("resultType") == "complete");
	CHECK(result.at("supportedVersions") == Json::array({ std::string(c_Modern) }));
	CHECK(result.at("capabilities") == ParseJson(R"json({ "tools": { "listChanged": false } })json"));
	CHECK(result.at("instructions") == "Echoes what it is given.");
	CHECK(result.at("ttlMs") == 3600000);
	CHECK(result.at("cacheScope") == "public");
	CHECK(result.at("_meta").at("io.modelcontextprotocol/serverInfo") == ParseJson(R"json({ "name": "Echo Server", "version": "1.2.3" })json"));

	const Json tools = server.ModernRequest("tools/list").at("result");
	CHECK(tools.at("resultType") == "complete");
	CHECK(tools.at("tools").size() == 2);
	CHECK(tools.at("ttlMs") == 3600000);
	CHECK(tools.at("cacheScope") == "public");

	const Json called = server.ModernRequest("tools/call", CallParams("echo", ParseJson(R"json({ "text": "hello" })json"))).at("result");
	CHECK(called.at("resultType") == "complete");
	CHECK(called.at("content") == ParseJson(R"json([ { "type": "text", "text": "hello" } ])json"));
	CHECK(called.at("isError") == false);

	// "ping" belongs to the revisions before it, and no handshake took place.
	CHECK(GetErrorCode(server.ModernRequest("ping")) == McpServer::MethodNotFound);
	CHECK(server.Get().GetSessionVersion().empty());
}

TEST_CASE("MCP servers refuse requests that name a revision they cannot use", "[editor][automation][mcp]")
{
	EchoServer server;
	const auto request = [&server](const std::string& meta)
	{
		return server.Request("tools/list", ParseJson(R"json({ "_meta": )json" + meta + " }"));
	};

	const Json unsupported = request(R"json({ "io.modelcontextprotocol/protocolVersion": "2025-11-25", "io.modelcontextprotocol/clientCapabilities": {} })json");
	CHECK(GetErrorCode(unsupported) == McpServer::UnsupportedProtocolVersion);
	CHECK(GetErrorMessage(unsupported) == "Unsupported protocol version");
	CHECK(unsupported.at("error").at("data") == ParseJson(R"json({ "supported": [ "2026-07-28" ], "requested": "2025-11-25" })json"));

	CHECK(GetErrorCode(request(R"json({ "io.modelcontextprotocol/protocolVersion": 2026, "io.modelcontextprotocol/clientCapabilities": {} })json")) == McpServer::InvalidParams);
	CHECK(GetErrorCode(request(R"json({ "io.modelcontextprotocol/protocolVersion": "2026-07-28" })json")) == McpServer::InvalidParams);
	CHECK(GetErrorCode(request(R"json({ "io.modelcontextprotocol/protocolVersion": "2026-07-28", "io.modelcontextprotocol/clientCapabilities": [] })json")) == McpServer::InvalidParams);
	CHECK(GetErrorCode(request("[]")) == McpServer::InvalidParams);

	// Without the revision, "_meta" is that of a request of a session: none has begun.
	CHECK(GetErrorCode(request(R"json({ "progressToken": 1 })json")) == McpServer::InvalidParams);
	server.Initialize();
	CHECK(request(R"json({ "progressToken": 1 })json").at("result").at("tools").size() == 2);
}

TEST_CASE("MCP servers refuse messages that are no requests they can answer", "[editor][automation][mcp]")
{
	EchoServer server;
	server.Initialize();

	const auto checkError = [&server](std::string_view message, int code, const Json& id)
	{
		INFO("The message is " << message);
		const Json response = server.Send(message);
		CHECK(GetErrorCode(response) == code);
		CHECK(response.value("id", Json("missing")) == id);
		CHECK(response.value("jsonrpc", "") == "2.0");
	};

	checkError("not JSON", McpServer::ParseError, nullptr);
	checkError(R"json({ "jsonrpc": "2.0", "id": 1, "method": "ping" )json", McpServer::ParseError, nullptr);
	checkError(std::string(JsonUtils::MaxDepth + 1, '[') + std::string(JsonUtils::MaxDepth + 1, ']'), McpServer::ParseError, nullptr);
	checkError("[]", McpServer::InvalidRequest, nullptr);
	checkError("5", McpServer::InvalidRequest, nullptr);
	checkError(R"json("ping")json", McpServer::InvalidRequest, nullptr);
	checkError(R"json({ "jsonrpc": "2.0", "id": 7 })json", McpServer::InvalidRequest, 7);
	checkError(R"json({ "jsonrpc": "2.0", "id": null, "method": "ping" })json", McpServer::InvalidRequest, nullptr);
	checkError(R"json({ "jsonrpc": "2.0", "id": 1.5, "method": "ping" })json", McpServer::InvalidRequest, nullptr);
	checkError(R"json({ "jsonrpc": "2.0", "id": [ 1 ], "method": "ping" })json", McpServer::InvalidRequest, nullptr);
	checkError(R"json({ "jsonrpc": "1.0", "id": 2, "method": "ping" })json", McpServer::InvalidRequest, 2);
	checkError(R"json({ "id": 3, "method": "ping" })json", McpServer::InvalidRequest, 3);
	checkError(R"json({ "jsonrpc": "2.0", "id": "a", "method": 5 })json", McpServer::InvalidRequest, "a");
	// What has no id and is no notification of JSON-RPC 2.0 either, as the example of its
	// specification, is answered as a request that cannot be told.
	checkError(R"json({ "jsonrpc": "2.0", "method": 1, "params": "bar" })json", McpServer::InvalidRequest, nullptr);
	checkError(R"json({ "method": "notifications/initialized" })json", McpServer::InvalidRequest, nullptr);
	checkError(R"json({ "jsonrpc": "1.0", "method": "notifications/initialized" })json", McpServer::InvalidRequest, nullptr);
	checkError(R"json({ "jsonrpc": "2.0", "id": 4, "method": "ping", "params": [ 1 ] })json", McpServer::InvalidParams, 4);
	checkError(R"json({ "jsonrpc": "2.0", "id": 5, "method": "tools/list", "params": "all" })json", McpServer::InvalidParams, 5);
	checkError(R"json({ "jsonrpc": "2.0", "id": 6, "method": "prompts/list" })json", McpServer::MethodNotFound, 6);

	// Parameters that are null are none.
	CHECK(server.Send(R"json({ "jsonrpc": "2.0", "id": 8, "method": "ping", "params": null })json").at("result") == Json::object());

	// Notifications and responses of the client take no response, whatever they hold.
	CHECK(server.Send(R"json({ "jsonrpc": "2.0", "method": "notifications/cancelled", "params": { "requestId": 1 } })json").is_null());
	CHECK(server.Send(R"json({ "jsonrpc": "2.0", "method": "tools/call" })json").is_null());
	CHECK(server.Send(R"json({ "jsonrpc": "2.0", "method": "tools/call", "params": [ 1 ] })json").is_null());
	CHECK(server.Send(R"json({ "jsonrpc": "2.0", "id": 9, "result": {} })json").is_null());
	CHECK(server.Send(R"json({ "jsonrpc": "2.0", "id": 9, "error": { "code": 1, "message": "no" } })json").is_null());
}

TEST_CASE("MCP servers answer batches of messages", "[editor][automation][mcp]")
{
	EchoServer server;
	server.Initialize();

	const Json responses = server.Send(R"json([
		{ "jsonrpc": "2.0", "id": 1, "method": "ping" },
		{ "jsonrpc": "2.0", "method": "notifications/initialized" },
		5,
		{ "method": "notifications/initialized" },
		{ "jsonrpc": "2.0", "id": "two", "method": "tools/call", "params": { "name": "echo", "arguments": { "text": "batch" } } }
	])json");
	REQUIRE(responses.is_array());
	REQUIRE(responses.size() == 4);
	CHECK(responses[0].at("id") == 1);
	CHECK(responses[0].at("result") == Json::object());
	CHECK(GetErrorCode(responses[1]) == McpServer::InvalidRequest);
	CHECK(GetErrorCode(responses[2]) == McpServer::InvalidRequest);
	CHECK(responses[2].at("id").is_null());
	CHECK(responses[3].at("id") == "two");
	CHECK(responses[3].at("result").at("content")[0].at("text") == "batch");

	// A batch of notifications takes no response.
	CHECK(server.Send(R"json([ { "jsonrpc": "2.0", "method": "notifications/initialized" } ])json").is_null());
}

TEST_CASE("MCP servers list their tools", "[editor][automation][mcp]")
{
	EchoServer server;
	server.Initialize();

	const Json tools = server.Request("tools/list", ParseJson(R"json({ "cursor": null })json")).at("result").at("tools");
	REQUIRE(tools.size() == 2);
	CHECK(tools[0].at("name") == "echo");
	CHECK(tools[0].at("title") == "Echo");
	CHECK(tools[0].at("description") == "Gives back its text.");
	CHECK(tools[0].at("inputSchema") == server.Get().GetTools()[0].InputSchema);
	CHECK(tools[0].at("annotations") == ParseJson(R"json({ "title": "Echo", "readOnlyHint": true, "destructiveHint": false, "openWorldHint": false })json"));
	CHECK(tools[1].at("name") == "picture");
	CHECK(tools[1].at("annotations") == ParseJson(R"json({ "title": "Picture", "readOnlyHint": false, "destructiveHint": true, "openWorldHint": false })json"));

	// Every tool is in the first list.
	const Json paged = server.Request("tools/list", ParseJson(R"json({ "cursor": "2" })json"));
	CHECK(GetErrorCode(paged) == McpServer::InvalidParams);
}

TEST_CASE("MCP servers call their tools with arguments that fit them", "[editor][automation][mcp]")
{
	EchoServer server;
	server.Initialize();

	const Json echoed = server.Request("tools/call", CallParams("echo", ParseJson(R"json({ "text": "Grüße ✓" })json"))).at("result");
	CHECK(echoed.at("content") == ParseJson(R"json([ { "type": "text", "text": "Grüße ✓" } ])json"));
	CHECK(echoed.at("isError") == false);
	CHECK(server.GetCalls() == 1);

	// Images, and texts that are no UTF-8, which get replacement characters.
	const Json picture = server.Request("tools/call", CallParams("picture", nullptr)).at("result");
	CHECK(picture.at("isError") == true);
	CHECK(picture.at("content") == ParseJson(R"json([
		{ "type": "text", "text": "The picture is not � finished." },
		{ "type": "image", "data": "iVBORw0KGgo=", "mimeType": "image/png" }
	])json"));

	// Arguments that do not fit fail the call, and the tool hears nothing of it.
	const auto checkRefused = [&server](const Json& arguments, const std::string& message)
	{
		INFO("The arguments are " << arguments.dump());
		const Json result = server.Request("tools/call", CallParams("echo", arguments)).at("result");
		CHECK(result.at("isError") == true);
		REQUIRE(result.at("content").size() == 1);
		CHECK(result.at("content")[0].at("type") == "text");
		CHECK(result.at("content")[0].at("text") == message);
	};
	checkRefused(nullptr, "The arguments do not fit the tool 'echo': 'text' is missing.");
	checkRefused(Json::object(), "The arguments do not fit the tool 'echo': 'text' is missing.");
	checkRefused(ParseJson(R"json({ "text": 1 })json"), "The arguments do not fit the tool 'echo': 'text' has to be a string, not a number.");
	checkRefused(ParseJson(R"json({ "text": "a", "loud": true })json"), "The arguments do not fit the tool 'echo': 'loud' is unknown: the value takes text.");
	CHECK(server.GetCalls() == 1);

	// Calls that name no tool are errors of the protocol.
	CHECK(GetErrorCode(server.Request("tools/call", ParseJson(R"json({ "arguments": {} })json"))) == McpServer::InvalidParams);
	CHECK(GetErrorCode(server.Request("tools/call", ParseJson(R"json({ "name": 5 })json"))) == McpServer::InvalidParams);
	CHECK(GetErrorMessage(server.Request("tools/call", CallParams("shout", nullptr))) == "Unknown tool: shout");
	CHECK(GetErrorMessage(server.Request("tools/call", CallParams("echo", Json::array()))) == "The 'arguments' of a call have to be an object");
	CHECK(server.GetCalls() == 1);
}

TEST_CASE("MCP servers offer only tools that they can call", "[editor][automation][mcp]")
{
	McpServer server({ "Server", "1", "" });
	const auto makeTool = [](const std::string& name)
	{
		return McpTool{
			.Name = name,
			.Title = "Tool",
			.Description = "Does nothing.",
			.InputSchema = ParseJson(R"json({ "type": "object" })json"),
			.Call = [](const Json&) { return McpToolResult::Text("Done."); }
		};
	};

	server.AddTool(makeTool("tool_1"));
	server.AddTool(makeTool(std::string(64, 'a')));
	CHECK(server.GetTools().size() == 2);

	const ScopedErrorCounter errors;
	CHECK_THROWS_AS(server.AddTool(makeTool("")), AssertionException);
	CHECK_THROWS_AS(server.AddTool(makeTool("Tool")), AssertionException);
	CHECK_THROWS_AS(server.AddTool(makeTool("tool-1")), AssertionException);
	CHECK_THROWS_AS(server.AddTool(makeTool(std::string(65, 'a'))), AssertionException);
	CHECK_THROWS_AS(server.AddTool(makeTool("tool_1")), AssertionException);

	McpTool withoutCall = makeTool("no_call");
	withoutCall.Call = nullptr;
	CHECK_THROWS_AS(server.AddTool(withoutCall), AssertionException);

	McpTool unchecked = makeTool("unchecked");
	unchecked.InputSchema = ParseJson(R"json({ "type": "object", "properties": { "a": { "type": "string", "pattern": "^a" } } })json");
	CHECK_THROWS_AS(server.AddTool(unchecked), AssertionException);

	McpTool noObject = makeTool("no_object");
	noObject.InputSchema = ParseJson(R"json({ "type": "array" })json");
	CHECK_THROWS_AS(server.AddTool(noObject), AssertionException);
	noObject.InputSchema = Json::object();
	CHECK_THROWS_AS(server.AddTool(noObject), AssertionException);

	CHECK(errors.GetErrorCount() == 9);
	CHECK(server.GetTools().size() == 2);

	// A server without instructions says none.
	const std::optional<std::string> response = server.HandleMessage(R"json({ "jsonrpc": "2.0", "id": 1, "method": "initialize", "params": { "protocolVersion": "2025-11-25" } })json");
	REQUIRE(response);
	CHECK_FALSE(ParseJson(*response).at("result").contains("instructions"));
}
