#pragma once

#include <Strata/Utils/Json.h>

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	/// A part of what a tool gives back: a text or an image.
	struct McpContent
	{
		/// Whether the part is a text or an image.
		enum class Type
		{
			Text = 0,
			Image
		};

		Type ContentType = Type::Text;
		/// The text, or the bytes of the image in Base64.
		std::string Data = {};
		/// The media type of an image, such as "image/png". Empty for a text.
		std::string MimeType = {};
	};

	/// What a call of a tool gives back. A call that fails says why in its content, for the
	/// agent that made it to read and to try again otherwise: failures of tools are results,
	/// not errors of the protocol.
	struct McpToolResult
	{
		std::vector<McpContent> Content = {};
		bool IsError = false;

		/// A result that is the text @p text.
		static McpToolResult Text(std::string text);
		/// A failed call that says why in @p message.
		static McpToolResult Error(std::string message);
	};

	/// A tool that an McpServer offers.
	struct McpTool
	{
		/// What calls name it: lower-case letters, digits and underscores ("open_project").
		std::string Name = {};
		/// A short title for people.
		std::string Title = {};
		/// What it does and what it gives back, for the agent that decides whether to call it.
		std::string Description = {};
		/// A JSON Schema of the object of its arguments, which JsonSchema knows all of. Calls
		/// whose arguments do not fit it fail before the tool is called, so that the tool has
		/// only arguments of the types and within the limits that it describes.
		Json InputSchema = {};
		/// Hints for clients, which ask the user before calls that change or destroy what
		/// they want to keep: whether the tool only reads, and whether it may destroy what
		/// cannot be had back, rather than only add.
		bool ReadOnly = false;
		bool Destructive = false;
		/// Does the work, with arguments that fit the schema.
		std::function<McpToolResult(const Json& arguments)> Call = {};
	};

	/// Configures an McpServer.
	struct McpServerSpecification
	{
		/// The name and the version of the program, as clients show them.
		std::string Name = {};
		std::string Version = {};
		/// How to use the tools, for the agents that connect: what they are for and how they
		/// go together.
		std::string Instructions = {};
	};

	/// The server side of the Model Context Protocol (modelcontextprotocol.io), through which
	/// AI agents use the tools of a program. It takes the messages of a client, the text of
	/// JSON-RPC 2.0 requests, notifications and batches of them, one at a time, and gives
	/// back the text of the responses. How the messages travel is up to its user (see
	/// StdioChannel).
	///
	/// It speaks the revisions of ProtocolVersions. Clients of the revisions up to 2025-11-25
	/// begin with "initialize", which chooses one of them for the rest of the connection; the
	/// requests of 2026-07-28 name their revision themselves, in "_meta", and
	/// "server/discover" tells them what the server has. It offers tools ("tools/list",
	/// "tools/call") and nothing else. Requests are handled when they come, each before the
	/// next: a cancellation comes when its request is over, and is ignored.
	class McpServer
	{
	public:
		/// The revisions of the protocol that the server speaks, oldest first. All but the last
		/// begin with "initialize".
		static constexpr std::array<std::string_view, 5> ProtocolVersions = { "2024-11-05", "2025-03-26", "2025-06-18", "2025-11-25", "2026-07-28" };

		/// The codes of the errors of the protocol (see JSON-RPC 2.0).
		static constexpr int ParseError = -32700;
		static constexpr int InvalidRequest = -32600;
		static constexpr int MethodNotFound = -32601;
		static constexpr int InvalidParams = -32602;
		static constexpr int UnsupportedProtocolVersion = -32022;

		/// A server that introduces itself to clients with @p specification. It offers no tools
		/// until AddTool adds them.
		explicit McpServer(McpServerSpecification specification);

		/// Offers @p tool. A tool without a function, with a name that is no valid one or that
		/// of another tool, or with a schema that JsonSchema does not know all of, is a
		/// mistake of the caller.
		void AddTool(McpTool tool);
		/// The tools that the server offers, in the order they were added.
		const std::vector<McpTool>& GetTools() const { return m_Tools; }

		/// Handles a message of the client. Returns the text of the response, on one line, or
		/// no value when the message takes none: a notification (a request of JSON-RPC 2.0
		/// without an id), a response of the client, or a batch of them.
		std::optional<std::string> HandleMessage(std::string_view message);

		/// The revision that "initialize" chose. Empty before then.
		const std::string& GetSessionVersion() const { return m_SessionVersion; }
	private:
		std::optional<Json> HandleValue(const Json& message);
		Json HandleRequest(const Json& id, const std::string& method, const Json& params);
		Json Initialize(const Json& id, const Json& params);
		// Requests other than "initialize", once their revision is known: @p modern for that of
		// 2026-07-28.
		Json Dispatch(const Json& id, const std::string& method, const Json& params, bool modern);
		Json ListTools(const Json& id, const Json& params, bool modern);
		Json CallTool(const Json& id, const Json& params, bool modern);
		Json Discover(const Json& id);
	private:
		McpServerSpecification m_Specification;
		std::vector<McpTool> m_Tools;
		std::string m_SessionVersion;
	};

}
