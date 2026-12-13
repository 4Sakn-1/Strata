#include "Editor/Terminal/TerminalScenarios.h"

#include <Strata/Core/FileSystem.h>
#include <Strata/Core/PlatformDetection.h>

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>
#include <system_error>

#ifdef ST_PLATFORM_WINDOWS
	#include <Windows.h>
	#include <io.h>
#else
	#include <csignal>
	#include <cstdlib>
	#include <sys/ioctl.h>
	#include <termios.h>
	#include <unistd.h>
#endif

namespace Strata::Tests {

	namespace {

		void PrintLine(const std::string& text)
		{
			const std::string line = text + "\n";
			std::fwrite(line.data(), 1, line.size(), stdout);
			std::fflush(stdout);
		}

		bool IsTerminal(FILE* stream)
		{
#ifdef ST_PLATFORM_WINDOWS
			return _isatty(_fileno(stream)) != 0;
#else
			return isatty(fileno(stream)) != 0;
#endif
		}

		std::string ReadVariable(const char* name)
		{
#ifdef ST_PLATFORM_WINDOWS
			const std::wstring wideName = FileSystem::ToPath(name).wstring();
			const wchar_t* value = _wgetenv(wideName.c_str());
			return value ? FileSystem::ToString(std::filesystem::path(value)) : std::string();
#else
			const char* value = std::getenv(name);
			return value ? value : "";
#endif
		}

		std::string GetSize()
		{
#ifdef ST_PLATFORM_WINDOWS
			CONSOLE_SCREEN_BUFFER_INFO info = {};
			if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info))
				return "unknown";
			return std::to_string(info.srWindow.Right - info.srWindow.Left + 1) + "x" + std::to_string(info.srWindow.Bottom - info.srWindow.Top + 1);
#else
			winsize size = {};
			if (ioctl(STDIN_FILENO, TIOCGWINSZ, &size) != 0)
				return "unknown";
			return std::to_string(size.ws_col) + "x" + std::to_string(size.ws_row);
#endif
		}

		void IgnoreHangup()
		{
#ifndef ST_PLATFORM_WINDOWS
			std::signal(SIGHUP, SIG_IGN);
#endif
		}

		[[noreturn]] void WaitForever()
		{
			for (;;)
			{
#ifdef ST_PLATFORM_WINDOWS
				Sleep(INFINITE);
#else
				pause();
#endif
			}
		}

		int Lines()
		{
			std::string line;
			while (std::getline(std::cin, line))
			{
				if (!line.empty() && line.back() == '\r')
					line.pop_back();
				if (line == "size")
					PrintLine("reported " + GetSize());
				else if (line.starts_with("exit "))
					return std::stoi(line.substr(5));
			}
			return 0;
		}

		// Reads the terminal byte by byte as it comes, without its echo and without the
		// signals of Ctrl+C, and reports what it read.
		int Bytes(const std::string& request)
		{
#ifdef ST_PLATFORM_WINDOWS
			const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
			if (!SetConsoleMode(input, ENABLE_VIRTUAL_TERMINAL_INPUT))
				return 1;
#else
			termios attributes = {};
			if (tcgetattr(STDIN_FILENO, &attributes) != 0)
				return 1;
			cfmakeraw(&attributes);
			// The output goes on making new lines of "\n".
			attributes.c_oflag |= OPOST | ONLCR;
			if (tcsetattr(STDIN_FILENO, TCSANOW, &attributes) != 0)
				return 1;
#endif
			std::fwrite(request.data(), 1, request.size(), stdout);
			PrintLine("bytes ready");

			constexpr char c_Digits[] = "0123456789abcdef";
			for (;;)
			{
				char buffer[256];
#ifdef ST_PLATFORM_WINDOWS
				DWORD count = 0;
				if (!ReadFile(input, buffer, sizeof(buffer), &count, nullptr) || count == 0)
					return 0;
#else
				const ssize_t count = read(STDIN_FILENO, buffer, sizeof(buffer));
				if (count <= 0)
					return 0;
#endif
				std::string line = "bytes ";
				for (size_t i = 0; i < (size_t)count; i++)
				{
					line += c_Digits[(uint8_t)buffer[i] >> 4];
					line += c_Digits[(uint8_t)buffer[i] & 15];
				}
				PrintLine(line);
			}
		}

		int Flood()
		{
			const std::string line(1023, 'x');
			for (int i = 0; i < 8 * 1024; i++)
				PrintLine(line);
			PrintLine("flood-end");
			return 0;
		}

		int Family()
		{
			IgnoreHangup();
			const std::filesystem::path executable = FileSystem::GetExecutablePath();
#ifdef ST_PLATFORM_WINDOWS
			std::wstring command = L"\"" + executable.wstring() + L"\" --terminal sleep";
			STARTUPINFOW startup = {};
			startup.cb = sizeof(startup);
			PROCESS_INFORMATION process = {};
			if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process))
				return 1;
			CloseHandle(process.hThread);
			CloseHandle(process.hProcess);
			PrintLine("family " + std::to_string(GetCurrentProcessId()) + " " + std::to_string(process.dwProcessId));
#else
			const std::string path = FileSystem::ToString(executable);
			const pid_t child = fork();
			if (child == 0)
			{
				execl(path.c_str(), path.c_str(), "--terminal", "sleep", (char*)nullptr);
				_exit(127);
			}
			if (child < 0)
				return 1;
			PrintLine("family " + std::to_string(getpid()) + " " + std::to_string(child));
#endif
			WaitForever();
		}

	}

	int RunTerminalScenario(std::string_view scenario)
	{
#ifdef ST_PLATFORM_WINDOWS
		// Consoles take the code page of the system unless they are told otherwise.
		SetConsoleOutputCP(CP_UTF8);
		SetConsoleCP(CP_UTF8);
#endif

		if (scenario == "hello")
		{
			PrintLine(std::string("hello in:") + (IsTerminal(stdin) ? "1" : "0") + " out:" + (IsTerminal(stdout) ? "1" : "0"));
			return 0;
		}
		if (scenario == "lines")
			return Lines();
		if (scenario == "environment")
		{
			std::error_code error;
			PrintLine("variable:" + ReadVariable("STRATA_TERMINAL_TEST"));
			PrintLine("term:" + ReadVariable("TERM"));
			PrintLine("directory:" + FileSystem::ToString(std::filesystem::current_path(error)));
			return 0;
		}
		if (scenario == "flood")
			return Flood();
		if (scenario == "bytes")
			return Bytes("");
		if (scenario == "mouse")
			return Bytes("\x1b[?1002h\x1b[?1006h");
		if (scenario == "focus")
			return Bytes("\x1b[?1004h");
		if (scenario == "fullscreen")
			return Bytes("\x1b[?1049h\x1b[?1002h\x1b[?1h\x1b[?25l");
		if (scenario == "count")
		{
			for (int i = 1; i <= 300; i++)
				PrintLine("line " + std::to_string(i));
			return Lines();
		}
		if (scenario == "family")
			return Family();
		if (scenario == "sleep")
		{
			IgnoreHangup();
			WaitForever();
		}
		return 2;
	}

}
