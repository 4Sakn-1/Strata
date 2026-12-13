#include "stpch.h"
#include "Strata/Core/StdioChannel.h"

#include "Strata/Core/Assert.h"
#include "Strata/Core/Log.h"
#include "Strata/Core/PlatformDetection.h"
#include "Strata/Debug/CrashHandler.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <system_error>
#include <thread>
#include <vector>

#ifdef ST_PLATFORM_WINDOWS
	#include <Windows.h>
#else
	#include <cerrno>
	#include <csignal>
	#include <unistd.h>
#endif

namespace Strata {

	struct StdioChannel::State
	{
		std::mutex Mutex;
		std::condition_variable LineRead;
		std::deque<std::string> Lines;
		bool Ended = false;
		// Sends come from one thread at a time, each whole.
		std::mutex SendMutex;
	};

	namespace {

		std::atomic<bool> s_ChannelMade = false;

		// Reads what the standard input has, up to @p size bytes. Returns how many bytes were
		// read, 0 once the input has ended, or no value after an error when it cannot be read.
		std::optional<size_t> ReadSome(char* buffer, size_t size)
		{
#ifdef ST_PLATFORM_WINDOWS
			const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
			if (input == nullptr || input == INVALID_HANDLE_VALUE)
			{
				ST_CORE_ERROR("The standard input cannot be read: the process has none");
				return std::nullopt;
			}

			DWORD read = 0;
			if (ReadFile(input, buffer, (DWORD)size, &read, nullptr))
				return (size_t)read;

			// A pipe whose writer has gone fails with ERROR_BROKEN_PIPE: the input has ended.
			const DWORD error = GetLastError();
			if (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF)
				return 0;
			ST_CORE_ERROR("The standard input cannot be read: {0}", std::error_code((int)error, std::system_category()).message());
			return std::nullopt;
#else
			while (true)
			{
				const ssize_t read = ::read(STDIN_FILENO, buffer, size);
				if (read >= 0)
					return (size_t)read;
				const int error = errno;
				if (error != EINTR)
				{
					ST_CORE_ERROR("The standard input cannot be read: {0}", std::error_code(error, std::system_category()).message());
					return std::nullopt;
				}
			}
#endif
		}

		bool WriteAll(const char* data, size_t size)
		{
#ifdef ST_PLATFORM_WINDOWS
			const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
			if (output == nullptr || output == INVALID_HANDLE_VALUE)
				return false;

			while (size > 0)
			{
				DWORD written = 0;
				const DWORD chunk = (DWORD)std::min<size_t>(size, 1u << 30);
				if (!WriteFile(output, data, chunk, &written, nullptr) || written == 0)
					return false;
				data += written;
				size -= written;
			}
			return true;
#else
			while (size > 0)
			{
				const ssize_t written = ::write(STDOUT_FILENO, data, size);
				if (written < 0)
				{
					if (errno == EINTR)
						continue;
					return false;
				}
				data += written;
				size -= (size_t)written;
			}
			return true;
#endif
		}

	}

	StdioChannel::StdioChannel(size_t maxLineLength)
		: m_State(CreateRef<State>())
	{
		// A channel that is refused leaves the way free for one that can be made.
		ST_CORE_VERIFY(maxLineLength > 0, "A StdioChannel has to take lines of at least one byte");
		ST_CORE_VERIFY(!s_ChannelMade.exchange(true), "Only one StdioChannel can be made in a process: the thread of the first reads the standard input until it ends");

#ifndef ST_PLATFORM_WINDOWS
		std::signal(SIGPIPE, SIG_IGN);
#endif

		// The thread holds the state as long as it reads, which may be after the channel is
		// gone: a wait for input cannot be broken off on every platform.
		std::thread([state = m_State, maxLineLength]
		{
			CrashHandler::PrepareThread();
			ReadInput(state, maxLineLength);
		}).detach();
	}

	StdioChannel::~StdioChannel() = default;

	void StdioChannel::ReadInput(const Ref<State>& state, size_t maxLineLength)
	{
		// Hands on the line that @p line holds, without the "\r" of a "\r\n". Returns false
		// when it is too long.
		const auto handOn = [&state, maxLineLength](std::string& line)
		{
			if (!line.empty() && line.back() == '\r')
				line.pop_back();
			if (line.size() > maxLineLength)
				return false;

			if (!line.empty())
			{
				{
					std::scoped_lock<std::mutex> lock(state->Mutex);
					state->Lines.push_back(std::move(line));
				}
				state->LineRead.notify_all();
			}
			line.clear();
			return true;
		};

		std::string line;
		std::vector<char> buffer(64 * 1024);
		bool tooLong = false;
		bool ended = false;
		while (!tooLong)
		{
			const std::optional<size_t> read = ReadSome(buffer.data(), buffer.size());
			if (!read || *read == 0)
			{
				ended = read.has_value();
				break;
			}

			const char* next = buffer.data();
			const char* const end = buffer.data() + *read;
			while (!tooLong && next < end)
			{
				const char* lineEnd = (const char*)std::memchr(next, '\n', (size_t)(end - next));
				const char* partEnd = lineEnd ? lineEnd : end;

				// The line has to fit, with the "\r" that may end it beyond the limit.
				const size_t length = line.size() + (size_t)(partEnd - next);
				if (length > maxLineLength && length - maxLineLength > 1)
				{
					tooLong = true;
					break;
				}

				line.append(next, partEnd);
				if (!lineEnd)
					break;

				tooLong = !handOn(line);
				next = lineEnd + 1;
			}
		}

		// The input may end without a line break after its last line. A line that a failed read
		// cut short is left out.
		if (ended)
			tooLong = !handOn(line);
		if (tooLong)
			ST_CORE_ERROR("A line of the standard input is longer than {0} bytes: the input is read no further", maxLineLength);

		{
			std::scoped_lock<std::mutex> lock(state->Mutex);
			state->Ended = true;
		}
		state->LineRead.notify_all();
	}

	std::optional<std::string> StdioChannel::Receive()
	{
		std::unique_lock<std::mutex> lock(m_State->Mutex);
		m_State->LineRead.wait(lock, [this]() { return !m_State->Lines.empty() || m_State->Ended; });
		if (m_State->Lines.empty())
			return std::nullopt;

		std::string line = std::move(m_State->Lines.front());
		m_State->Lines.pop_front();
		return line;
	}

	std::optional<std::string> StdioChannel::TryReceive()
	{
		std::scoped_lock<std::mutex> lock(m_State->Mutex);
		if (m_State->Lines.empty())
			return std::nullopt;

		std::string line = std::move(m_State->Lines.front());
		m_State->Lines.pop_front();
		return line;
	}

	bool StdioChannel::IsClosed() const
	{
		std::scoped_lock<std::mutex> lock(m_State->Mutex);
		return m_State->Ended && m_State->Lines.empty();
	}

	bool StdioChannel::Send(std::string_view message)
	{
		std::string line;
		line.reserve(message.size() + 1);
		line.append(message);
		line.push_back('\n');

		std::scoped_lock<std::mutex> lock(m_State->SendMutex);
		return WriteAll(line.data(), line.size());
	}

}
