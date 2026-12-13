#pragma once

#include <Strata/Core/Base.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	class EditorAutomation;
	class EditorLayer;
	class LocalChannel;
	class LocalListener;

	/// Where the agent of a program of the computer, such as Claude Code in the terminal of
	/// the editor, reaches the editor that the user works with: a port of the loopback
	/// interface (see LocalListener), through which it drives the editor with the tools of an
	/// EditorAutomation that it shares with the user (EditorAutomation::Sharing::WithUser).
	///
	/// A program proves that the user let it in with the token of the endpoint, which it sends
	/// as its first line, of at most MaxTokenLineLength bytes; the endpoint answers Accepted,
	/// or Busy while another agent is connected, and closes connections that send another
	/// token, or none within HandshakeTime. After Accepted, the lines are the messages of the
	/// Model Context Protocol, as StrataEditor --mcp takes and gives them, until either side
	/// closes the connection. One agent is connected at a time. AgentBridge connects for agents
	/// that speak through their standard input and output.
	///
	/// The editor never waits for the agent: a message is handled once the answers before it
	/// are sent, and an agent that takes nothing of what waits for it for StallTime is let go.
	/// A game that waited for the tools of an agent that has gone plays on by itself (see
	/// EditorLayer::SetGameWaitsForTools).
	class AgentEndpoint
	{
	public:
		/// How long a connection has to send the token.
		static constexpr std::chrono::seconds HandshakeTime{ 5 };
		/// How many connections can wait to send the token at a time; more are closed.
		static constexpr size_t MaxWaitingConnections = 8;
		/// The longest first line that a connection can send, which holds the token.
		static constexpr size_t MaxTokenLineLength = 128;
		/// How long an agent can take nothing of the answers that wait for it before it is let
		/// go, as one that is gone or stuck.
		static constexpr std::chrono::seconds StallTime{ 60 };
		/// How long Serve goes on handling messages that came, after the first one, before it
		/// leaves the rest to the next call, so that the editor goes on drawing.
		static constexpr std::chrono::milliseconds ServeTime{ 50 };
		/// The answer to the token of the endpoint while no other agent is connected.
		static constexpr std::string_view Accepted = "OK";
		/// The answer to the token of the endpoint while another agent is connected.
		static constexpr std::string_view Busy = "BUSY";
		/// The variable of the environment of AgentBridge that holds the token: those of a
		/// process are not seen by programs of other users, unlike its command line.
		static constexpr const char* TokenVariable = "STRATA_EDITOR_TOKEN";

		/// An endpoint of @p editor, which has to outlive it. It does not listen until Open.
		explicit AgentEndpoint(EditorLayer& editor);
		~AgentEndpoint();

		AgentEndpoint(const AgentEndpoint&) = delete;
		AgentEndpoint& operator=(const AgentEndpoint&) = delete;

		/// Listens for agents, unless it does already, with a new token. Returns false and logs
		/// an error when it cannot.
		bool Open();
		/// Whether the endpoint listens.
		bool IsOpen() const;
		/// The port that agents connect to, or 0 while the endpoint is not open.
		uint16_t GetPort() const;
		/// The token that agents send, 64 hexadecimal digits from the random numbers of the
		/// system, or empty while the endpoint is not open.
		const std::string& GetToken() const { return m_Token; }
		/// Whether an agent is connected.
		bool IsConnected() const { return m_Agent != nullptr; }

		/// Takes the connections that came and handles the messages of the agent, running the
		/// tools that it calls. Called between the frames of the application, never during one,
		/// as tools run frames themselves.
		void Serve();
	private:
		// A connection that has not sent the token yet.
		struct WaitingConnection
		{
			Scope<LocalChannel> Channel;
			std::chrono::steady_clock::time_point Deadline;
		};

		void AcceptConnections();
		void Disconnect();
	private:
		EditorLayer& m_Editor;
		Scope<LocalListener> m_Listener;
		std::string m_Token;
		std::vector<WaitingConnection> m_Waiting;
		Scope<LocalChannel> m_Agent;
		Scope<EditorAutomation> m_Automation;
	};

}
