#include "Core/StdioEcho.h"
#include "TestUtils.h"

#include <Strata/Core/CommandLine.h>
#include <Strata/Core/StdioChannel.h>

#include <cstdint>
#include <optional>
#include <string>

#ifdef ST_PLATFORM_WINDOWS
	#include <Windows.h>
#else
	#include <fcntl.h>
	#include <unistd.h>
#endif

namespace Strata::Tests {

	namespace {

		// Answers the lines of the standard input through @p channel, as RunStdioEcho says.
		int Echo(StdioChannel& channel)
		{
			uint64_t count = 0;
			while (const std::optional<std::string> line = channel.Receive())
			{
				count++;
				if (!channel.Send("<" + *line + ">"))
					return 1;
			}

			if (!channel.IsClosed() || channel.TryReceive())
				return 1;
			return channel.Send("lines: " + std::to_string(count)) ? 0 : 1;
		}

		// Takes the standard input away, as programs that are started without one have none.
		bool RemoveInput()
		{
#ifdef ST_PLATFORM_WINDOWS
			return SetStdHandle(STD_INPUT_HANDLE, nullptr) != 0;
#else
			return close(STDIN_FILENO) == 0;
#endif
		}

		// Makes the standard input one that is open for writing only.
		bool MakeInputWriteOnly()
		{
#ifdef ST_PLATFORM_WINDOWS
			// The end of a pipe that is written into. The other end stays open: the input is
			// there, and only this end cannot read it.
			HANDLE reader = nullptr;
			HANDLE writer = nullptr;
			if (!CreatePipe(&reader, &writer, nullptr, 0))
				return false;
			return SetStdHandle(STD_INPUT_HANDLE, writer) != 0;
#else
			const int output = open("/dev/null", O_WRONLY);
			if (output < 0)
				return false;
			const bool replaced = dup2(output, STDIN_FILENO) == STDIN_FILENO;
			close(output);
			return replaced;
#endif
		}

		// Makes the standard output a pipe whose other end is closed, which nothing reads.
		bool LeaveOutputUnread()
		{
#ifdef ST_PLATFORM_WINDOWS
			HANDLE reader = nullptr;
			HANDLE writer = nullptr;
			if (!CreatePipe(&reader, &writer, nullptr, 0))
				return false;
			CloseHandle(reader);
			return SetStdHandle(STD_OUTPUT_HANDLE, writer) != 0;
#else
			int ends[2] = {};
			if (pipe(ends) != 0)
				return false;
			close(ends[0]);
			const bool replaced = dup2(ends[1], STDOUT_FILENO) == STDOUT_FILENO;
			close(ends[1]);
			return replaced;
#endif
		}

	}

	int RunStdioEcho(std::string_view mode)
	{
		if (mode == "twice")
		{
			const StdioChannel first;
			const StdioChannel second;
			return 0;
		}

		if (mode == "zero")
		{
			InstallAssertionHandler();
			bool refused = false;
			try
			{
				const StdioChannel channel(0);
			}
			catch (const AssertionException&)
			{
				refused = true;
			}
			if (!refused)
				return 1;

			StdioChannel channel;
			return Echo(channel);
		}

		if (mode == "no-input" || mode == "write-only-input")
		{
			if (!(mode == "no-input" ? RemoveInput() : MakeInputWriteOnly()))
				return 2;

			StdioChannel channel;
			return Echo(channel);
		}

		if (mode == "unread-output")
		{
			if (!LeaveOutputUnread())
				return 2;

			// A line that cannot be sent fails, rather than ending the process.
			StdioChannel channel;
			return channel.Send("lost") ? 1 : 0;
		}

		const std::optional<uint64_t> length = CommandLine::ParseCount(mode);
		if (!length)
			return 2;

		StdioChannel channel((size_t)*length);
		return Echo(channel);
	}

}
