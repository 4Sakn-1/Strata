#include "Editor/Automation/McpServer.h"

#include "Editor/Automation/JsonSchema.h"

#include <Strata/Core/Assert.h>

#include <algorithm>
#include <cstdint>
#include <utility>

namespace Strata {

	namespace {

		// The members of "_meta" through which requests of 2026-07-28 name their revision and
		// what the client can do, and through which the server says what it is.
		constexpr const char* c_VersionKey = "io.modelcontextprotocol/protocolVersion";
		constexpr const char* c_CapabilitiesKey = "io.modelcontextprotocol/clientCapabilities";
		constexpr const char* c_ServerInfoKey = "io.modelcontextprotocol/serverInfo";

		// How long clients may keep what the server says about itself and its tools, which do
		// not change while it runs.
		constexpr uint64_t c_CacheMilliseconds = 60 * 60 * 1000;

		std::string_view GetModernVersion()
		{
			return McpServer::ProtocolVersions.back();
		}

		// The newest revision that begins with "initialize".
		std::string_view GetNewestLegacyVersion()
		{
			return McpServer::ProtocolVersions[McpServer::ProtocolVersions.size() - 2];
		}

		bool IsLegacyVersion(std::string_view version)
		{
			return version != GetModernVersion() && std::find(McpServer::ProtocolVersions.begin(), McpServer::ProtocolVersions.end(), version) != McpServer::ProtocolVersions.end();
		}

		bool IsValidToolName(std::string_view name)
		{
			if (name.empty() || name.size() > 64)
				return false;

			return std::all_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
		}

		std::string Dump(const Json& value)
		{
			// Text that is no UTF-8, such as the name of a file from an old system, cannot go
			// into JSON as it is: it gets replacement characters.
			return value.dump(-1, ' ', false, Json::error_handler_t::replace);
		}

		Json MakeResponse(const Json& id, Json result)
		{
			Json response;
			response["jsonrpc"] = "2.0";
			response["id"] = id;
			response["result"] = std::move(result);
			return response;
		}

		Json MakeError(const Json& id, int code, std::string message, Json data = nullptr)
		{
			Json error;
			error["code"] = code;
			error["message"] = std::move(message);
			if (!data.is_null())
				error["data"] = std::move(data);

			Json response;
			response["jsonrpc"] = "2.0";
			response["id"] = id;
			response["error"] = std::move(error);
			return response;
		}

		Json ToJson(const McpContent& content)
		{
			Json json;
			if (content.ContentType == McpContent::Type::Image)
			{
				json["type"] = "image";
				json["data"] = content.Data;
				json["mimeType"] = content.MimeType;
			}
			else
			{
				json["type"] = "text";
				json["text"] = content.Data;
			}
			return json;
		}

		const Json& GetNoMembers()
		{
			static const Json s_NoMembers = Json::object();
			return s_NoMembers;
		}

	}

	McpToolResult McpToolResult::Text(std::string text)
	{
		McpToolResult result;
		result.Content.push_back({ McpContent::Type::Text, std::move(text), {} });
		return result;
	}

	McpToolResult McpToolResult::Error(std::string message)
	{
		McpToolResult result = Text(std::move(message));
		result.IsError = true;
		return result;
	}

	McpServer::McpServer(McpServerSpecification specification)
		: m_Specification(std::move(specification))
	{
	}

	void McpServer::AddTool(McpTool tool)
	{
		ST_VERIFY(IsValidToolName(tool.Name), "'{0}' cannot be the name of a tool", tool.Name);
		ST_VERIFY(tool.Call, "The tool '{0}' has no function", tool.Name);
		ST_VERIFY(std::none_of(m_Tools.begin(), m_Tools.end(), [&](const McpTool& other) { return other.Name == tool.Name; }), "Two tools are named '{0}'", tool.Name);

		const std::optional<std::string> problem = JsonSchema::FindProblem(tool.InputSchema);
		ST_VERIFY(!problem, "The schema of the tool '{0}' cannot be used: {1}", tool.Name, problem.value_or(std::string()));
		ST_VERIFY(tool.InputSchema.value("type", Json()) == "object", "The schema of the tool '{0}' does not describe an object", tool.Name);

		m_Tools.push_back(std::move(tool));
	}

	std::optional<std::string> McpServer::HandleMessage(std::string_view message)
	{
		Json value;
		std::string error;
		if (!JsonUtils::Parse(message, value, error))
			return Dump(MakeError(nullptr, ParseError, "The message is no JSON: " + error));

		if (!value.is_array())
		{
			const std::optional<Json> response = HandleValue(value);
			return response ? std::optional<std::string>(Dump(*response)) : std::nullopt;
		}

		if (value.empty())
			return Dump(MakeError(nullptr, InvalidRequest, "A batch has to hold at least one message"));

		Json responses = Json::array();
		for (const Json& element : value)
		{
			if (std::optional<Json> response = HandleValue(element))
				responses.push_back(std::move(*response));
		}

		if (responses.empty())
			return std::nullopt;
		return Dump(responses);
	}

	std::optional<Json> McpServer::HandleValue(const Json& message)
	{
		if (!message.is_object())
			return MakeError(nullptr, InvalidRequest, "A message has to be an object");

		const auto method = message.find("method");
		const auto id = message.find("id");
		const bool hasUsableID = id != message.end() && (id->is_string() || id->is_number_integer());
		const Json errorID = hasUsableID ? *id : Json(nullptr);
		if (method == message.end())
		{
			// Responses of the client answer requests of the server, which sends none.
			if (message.contains("result") || message.contains("error"))
				return std::nullopt;
			return MakeError(errorID, InvalidRequest, "A request needs a 'method'");
		}

		// What is no request of JSON-RPC 2.0 is no notification either.
		const auto version = message.find("jsonrpc");
		if (version == message.end() || *version != "2.0")
			return MakeError(errorID, InvalidRequest, "A message has to have the 'jsonrpc' \"2.0\"");
		if (!method->is_string())
			return MakeError(errorID, InvalidRequest, "The 'method' of a message has to be a string");

		// Notifications get no response, not even when they cannot be used, and the server
		// needs none of them: "notifications/initialized" ends a handshake that is over for
		// the server, and a cancellation comes when its request is over.
		if (id == message.end())
			return std::nullopt;

		if (!hasUsableID)
			return MakeError(nullptr, InvalidRequest, "The 'id' of a request has to be a string or a whole number");

		const auto params = message.find("params");
		if (params != message.end() && !params->is_null() && !params->is_object())
			return MakeError(*id, InvalidParams, "The 'params' of a request have to be an object");

		const bool hasParams = params != message.end() && params->is_object();
		return HandleRequest(*id, method->get<std::string>(), hasParams ? *params : GetNoMembers());
	}

	Json McpServer::HandleRequest(const Json& id, const std::string& method, const Json& params)
	{
		if (method == "initialize")
			return Initialize(id, params);

		const Json* version = nullptr;
		const Json* capabilities = nullptr;
		if (const auto meta = params.find("_meta"); meta != params.end())
		{
			if (!meta->is_object())
				return MakeError(id, InvalidParams, "The '_meta' of a request has to be an object");

			if (const auto member = meta->find(c_VersionKey); member != meta->end())
				version = &*member;
			if (const auto member = meta->find(c_CapabilitiesKey); member != meta->end())
				capabilities = &*member;
		}

		if (version)
		{
			if (!version->is_string())
				return MakeError(id, InvalidParams, std::string("The '") + c_VersionKey + "' of a request has to be a string");

			if (version->get_ref<const std::string&>() != GetModernVersion())
			{
				Json data;
				data["supported"] = Json::array({ std::string(GetModernVersion()) });
				data["requested"] = *version;
				return MakeError(id, UnsupportedProtocolVersion, "Unsupported protocol version", std::move(data));
			}

			if (!capabilities || !capabilities->is_object())
				return MakeError(id, InvalidParams, std::string("The '_meta' of a request has to say what the client can do in '") + c_CapabilitiesKey + "'");

			return Dispatch(id, method, params, true);
		}

		// Clients may make sure that the server is there before the handshake.
		if (!m_SessionVersion.empty() || method == "ping")
			return Dispatch(id, method, params, false);

		return MakeError(id, InvalidParams, std::string("The request names no revision of the protocol: begin with 'initialize', or name the revision in the '") + c_VersionKey + "' of the '_meta' of every request");
	}

	Json McpServer::Initialize(const Json& id, const Json& params)
	{
		const auto requested = params.find("protocolVersion");
		if (requested == params.end() || !requested->is_string())
			return MakeError(id, InvalidParams, "'initialize' needs the 'protocolVersion' that the client speaks");

		// The revision that the client asks for when the server speaks it, otherwise the newest
		// that begins with "initialize": the client decides whether it speaks that one too.
		const std::string& version = requested->get_ref<const std::string&>();
		m_SessionVersion = IsLegacyVersion(version) ? version : std::string(GetNewestLegacyVersion());

		Json result;
		result["protocolVersion"] = m_SessionVersion;
		result["capabilities"]["tools"]["listChanged"] = false;
		result["serverInfo"]["name"] = m_Specification.Name;
		result["serverInfo"]["version"] = m_Specification.Version;
		if (!m_Specification.Instructions.empty())
			result["instructions"] = m_Specification.Instructions;
		return MakeResponse(id, std::move(result));
	}

	Json McpServer::Dispatch(const Json& id, const std::string& method, const Json& params, bool modern)
	{
		if (method == "tools/list")
			return ListTools(id, params, modern);
		if (method == "tools/call")
			return CallTool(id, params, modern);
		if (modern && method == "server/discover")
			return Discover(id);
		if (!modern && method == "ping")
			return MakeResponse(id, Json::object());

		return MakeError(id, MethodNotFound, "The server has no method '" + method + "'");
	}

	Json McpServer::Discover(const Json& id)
	{
		Json result;
		result["resultType"] = "complete";
		result["supportedVersions"] = Json::array({ std::string(GetModernVersion()) });
		result["capabilities"]["tools"]["listChanged"] = false;
		if (!m_Specification.Instructions.empty())
			result["instructions"] = m_Specification.Instructions;
		result["ttlMs"] = c_CacheMilliseconds;
		result["cacheScope"] = "public";
		result["_meta"][c_ServerInfoKey]["name"] = m_Specification.Name;
		result["_meta"][c_ServerInfoKey]["version"] = m_Specification.Version;
		return MakeResponse(id, std::move(result));
	}

	Json McpServer::ListTools(const Json& id, const Json& params, bool modern)
	{
		// Every tool is in the first list: the server hands out no cursors to go on from.
		if (const auto cursor = params.find("cursor"); cursor != params.end() && !cursor->is_null())
			return MakeError(id, InvalidParams, "The server hands out no cursors: the first list holds every tool");

		Json tools = Json::array();
		for (const McpTool& tool : m_Tools)
		{
			Json entry;
			entry["name"] = tool.Name;
			entry["title"] = tool.Title;
			entry["description"] = tool.Description;
			entry["inputSchema"] = tool.InputSchema;
			entry["annotations"]["title"] = tool.Title;
			entry["annotations"]["readOnlyHint"] = tool.ReadOnly;
			entry["annotations"]["destructiveHint"] = tool.Destructive;
			entry["annotations"]["openWorldHint"] = false;
			tools.push_back(std::move(entry));
		}

		Json result;
		if (modern)
			result["resultType"] = "complete";
		result["tools"] = std::move(tools);
		if (modern)
		{
			result["ttlMs"] = c_CacheMilliseconds;
			result["cacheScope"] = "public";
		}
		return MakeResponse(id, std::move(result));
	}

	Json McpServer::CallTool(const Json& id, const Json& params, bool modern)
	{
		const auto name = params.find("name");
		if (name == params.end() || !name->is_string())
			return MakeError(id, InvalidParams, "'tools/call' needs the 'name' of a tool");

		const std::string& toolName = name->get_ref<const std::string&>();
		const auto tool = std::find_if(m_Tools.begin(), m_Tools.end(), [&](const McpTool& candidate) { return candidate.Name == toolName; });
		if (tool == m_Tools.end())
			return MakeError(id, InvalidParams, "Unknown tool: " + toolName);

		const auto argumentsMember = params.find("arguments");
		const bool hasArguments = argumentsMember != params.end() && !argumentsMember->is_null();
		const Json& arguments = hasArguments ? *argumentsMember : GetNoMembers();
		if (!arguments.is_object())
			return MakeError(id, InvalidParams, "The 'arguments' of a call have to be an object");

		McpToolResult result;
		if (const std::optional<std::string> problem = JsonSchema::Check(tool->InputSchema, arguments))
			result = McpToolResult::Error("The arguments do not fit the tool '" + tool->Name + "': " + *problem + ".");
		else
			result = tool->Call(arguments);

		Json content = Json::array();
		for (const McpContent& part : result.Content)
			content.push_back(ToJson(part));

		Json body;
		if (modern)
			body["resultType"] = "complete";
		body["content"] = std::move(content);
		body["isError"] = result.IsError;
		return MakeResponse(id, std::move(body));
	}

}
