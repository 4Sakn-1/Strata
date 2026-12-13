#pragma once

#include "Strata/Core/Base.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace Strata {

	/// Messages of one line each through the standard input and output of the process, as
	/// programs that other programs drive through pipes take and give them: the editor does so
	/// for AI agents (see McpServer).
	///
	/// A thread of its own reads the standard input and keeps the lines until they are
	/// received. Lines end in "\n" or "\r\n", and so may the input without either; empty lines
	/// carry nothing and are left out. A wait for input cannot be broken off on every
	/// platform, so the thread goes on until the input or the process ends, after the channel
	/// is gone too: only one channel can be made in a process. On POSIX systems, writing to
	/// an output that nothing reads any more fails rather than ending the process (SIGPIPE is
	/// ignored from then on).
	class StdioChannel
	{
	public:
		/// The longest line that a channel takes by default: 64 MiB.
		static constexpr size_t DefaultMaxLineLength = 64 * 1024 * 1024;

		/// Starts reading the standard input. A line longer than @p maxLineLength bytes ends
		/// the input after an error, and so does an input that cannot be read, as when the
		/// process has none. A @p maxLineLength of 0, and a second channel in a process, are
		/// mistakes of the caller.
		explicit StdioChannel(size_t maxLineLength = DefaultMaxLineLength);
		~StdioChannel();

		StdioChannel(const StdioChannel&) = delete;
		StdioChannel& operator=(const StdioChannel&) = delete;

		/// The next line, without its line break. Waits for one when none has come yet.
		/// Returns no value once the input has ended and every line of it was received.
		std::optional<std::string> Receive();
		/// The next line when one has come, without waiting for one.
		std::optional<std::string> TryReceive();
		/// Whether the input has ended and every line of it was received.
		bool IsClosed() const;

		/// Writes @p message and a line break to the standard output at once. Returns false
		/// when it cannot be written, as when nothing reads the output any more.
		bool Send(std::string_view message);
	private:
		struct State;

		static void ReadInput(const Ref<State>& state, size_t maxLineLength);
	private:
		Ref<State> m_State;
	};

}
