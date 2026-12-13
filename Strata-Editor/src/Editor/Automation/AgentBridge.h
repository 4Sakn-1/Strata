#pragma once

#include <chrono>
#include <cstdint>
#include <string_view>

namespace Strata {

	/// Connects an agent that speaks through its standard input and output, as Claude Code
	/// starts the servers of its configuration, to the editor that the user works with
	/// (see AgentEndpoint): StrataEditor --connect.
	class AgentBridge
	{
	public:
		/// How long the bridge waits for the editor between the messages of the agent.
		static constexpr std::chrono::milliseconds PollTime{ 10 };

		/// Connects to the editor that listens on @p port of the loopback interface with
		/// @p token, and passes the lines of the standard input to it and its lines to the
		/// standard output until the input ends and the editor has answered, which it says by
		/// closing the connection. Returns 0 then, and 1 after an error that says why when the
		/// editor cannot be reached, turns the bridge away, or closes the connection first.
		/// Runs once in a process, as it reads the standard input (see StdioChannel).
		static int Run(uint16_t port, std::string_view token);
	};

}
