#pragma once

#include <Strata/Core/Base.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Strata {

	class LocalListener;

	/// Messages of one line each over a TCP connection on the loopback interface of the
	/// computer, which no other computer reaches: the editor serves the agent of a program that
	/// runs next to it through one (see AgentEndpoint), as StdioChannel serves the agent that
	/// started it.
	///
	/// Lines end in "\n" or "\r\n", and so may what the other side sends before it closes the
	/// connection; empty lines carry nothing and are left out. Nothing waits but what says it
	/// does: lines that are sent wait in the channel until the connection takes them, which
	/// every call but IsClosed lets it do, so that two sides that send to each other at once
	/// never wait for each other. The channel belongs to the thread that made it.
	class LocalChannel
	{
	public:
		/// The longest line that a channel takes by default: 64 MiB.
		static constexpr size_t DefaultMaxLineLength = 64 * 1024 * 1024;

		/// Connects to the program that listens on @p port of the loopback interface. Returns
		/// null and logs an error when none does or the connection cannot be made.
		static Scope<LocalChannel> Connect(uint16_t port, size_t maxLineLength = DefaultMaxLineLength);

		~LocalChannel();

		LocalChannel(const LocalChannel&) = delete;
		LocalChannel& operator=(const LocalChannel&) = delete;

		/// The next line when one has come, without its line break, without waiting for one.
		std::optional<std::string> TryReceive();
		/// The next line, without its line break. Waits up to @p time for one when none has
		/// come yet, sending what waits meanwhile, and returns no value when none came or the
		/// connection is closed.
		std::optional<std::string> Receive(std::chrono::milliseconds time);
		/// Whether nothing more comes over the connection and every line that came was
		/// received: the other side has finished sending (see FinishSending) or closed the
		/// connection, or it failed, or a line was longer than the channel takes, which logs an
		/// error and closes the connection. Lines can still be sent while the connection is not
		/// closed.
		bool IsClosed() const;
		/// Has the channel take lines up to @p maxLineLength bytes long from now on, as one
		/// that a program connected to takes few until the program has said who it is.
		void SetMaxLineLength(size_t maxLineLength);

		/// Sends @p message and a line break: the connection takes what it can at once, and the
		/// rest waits in the channel. Returns false when the connection is closed, or nothing more
		/// is sent after FinishSending.
		bool Send(std::string_view message);
		/// Waits up to @p time for the connection to take what waits. Returns whether nothing
		/// waits any more; false also when the connection is closed.
		bool Flush(std::chrono::milliseconds time);
		/// How many bytes wait to be sent.
		size_t GetPendingOutput() const { return m_Output.size() - m_OutputSent; }
		/// How long the connection has taken nothing of what waits, or 0 when nothing does.
		std::chrono::steady_clock::duration GetStallTime() const;
		/// Tells the other side, once what waits is sent, that nothing more comes, which it reads
		/// as the end of what comes (see IsClosed), while lines still come from it.
		void FinishSending();
	private:
		// A channel over the connection @p connection, a socket of the system that it owns.
		LocalChannel(intptr_t connection, size_t maxLineLength);

		// What the channel and the listener do with the sockets of the system. The value of no
		// socket is -1.
		// Prepares them for the process, once. Returns false and logs an error when they
		// cannot be used.
		static bool InitializeSockets();
		// A TCP socket for the loopback interface, which the programs that the process starts
		// do not inherit, or -1.
		static intptr_t OpenSocket();
		// Makes @p socket, a new one or one that a listener took, wait for nothing and keep
		// what it sends from waiting for more. Returns false when it cannot.
		static bool PrepareSocket(intptr_t socket);
		static void CloseSocket(intptr_t socket);
		// What the last call of the sockets said went wrong.
		static std::string DescribeLastError();

		// Reads what has come, waiting up to @p time for something to come and sending what
		// waits meanwhile. Returns whether a line is there.
		bool Read(std::chrono::milliseconds time);
		std::optional<std::string> TakeLine();
		// Sends what the connection takes of what waits, without waiting.
		void SendPending();
		void Close();
	private:
		intptr_t m_Socket;
		size_t m_MaxLineLength;
		std::string m_Input;
		// Where the search for the end of a line goes on in m_Input.
		size_t m_Searched = 0;
		// Whether nothing more comes over the connection.
		bool m_ReadEnded = false;
		// What waits to be sent: m_Output from m_OutputSent on.
		std::string m_Output;
		size_t m_OutputSent = 0;
		// When the connection last took some of what waits, or when it began to wait.
		std::chrono::steady_clock::time_point m_OutputMoved;
		bool m_FinishRequested = false;
		bool m_Finished = false;

		friend class LocalListener;
	};

}
