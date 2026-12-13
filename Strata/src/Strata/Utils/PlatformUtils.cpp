#include "stpch.h"
#include "Strata/Utils/PlatformUtils.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <limits>

#if defined(ST_PLATFORM_WINDOWS)
	#include <Windows.h>
	#include <crtdbg.h>
#elif defined(ST_PLATFORM_MACOS)
	#include <CoreFoundation/CoreFoundation.h>
#else
	#include <cerrno>
	#include <spawn.h>
	#include <sys/wait.h>

	extern char** environ;
#endif

#ifndef ST_PLATFORM_WINDOWS
	#include <cerrno>
	#include <csignal>
	#include <unistd.h>
#endif

namespace Strata {

	namespace {

		std::atomic<bool> s_ErrorDialogsDisabled = false;

#if defined(ST_PLATFORM_WINDOWS)
		std::wstring Widen(const std::string& text)
		{
			if (text.empty())
				return {};

			const int length = ::MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
			std::wstring wide((size_t)length, L'\0');
			::MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), wide.data(), length);
			return wide;
		}
#elif defined(ST_PLATFORM_MACOS)
		CFStringRef CreateString(const std::string& text)
		{
			return CFStringCreateWithBytes(kCFAllocatorDefault, (const UInt8*)text.data(), (CFIndex)text.size(), kCFStringEncodingUTF8, false);
		}
#else
		// Runs @p arguments and waits for it. Whether it ran and ended as a dialog does that
		// the user closed: zenity and kdialog end with 0 for OK and 1 when the window is closed.
		bool RunDialog(std::vector<std::string> arguments)
		{
			std::vector<char*> pointers;
			for (std::string& argument : arguments)
				pointers.push_back(argument.data());
			pointers.push_back(nullptr);

			pid_t process = 0;
			if (posix_spawnp(&process, pointers[0], nullptr, nullptr, pointers.data(), environ) != 0)
				return false;

			int status = 0;
			while (waitpid(process, &status, 0) < 0)
			{
				if (errno != EINTR)
					return false;
			}
			return WIFEXITED(status) && (WEXITSTATUS(status) == 0 || WEXITSTATUS(status) == 1);
		}
#endif

	}

	double Time::GetTime()
	{
		static const std::chrono::steady_clock::time_point s_Start = std::chrono::steady_clock::now();
		return std::chrono::duration<double>(std::chrono::steady_clock::now() - s_Start).count();
	}

	void PlatformUtils::DisableErrorDialogs()
	{
		s_ErrorDialogsDisabled = true;

#ifdef ST_PLATFORM_WINDOWS
		::SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
		_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);

	#ifdef _DEBUG
		// The debug C runtime reports failed checks to stderr instead of opening its
		// "Abort, Retry, Ignore" dialog. (The release runtime has no such checks.)
		for (const int reportType : { _CRT_WARN, _CRT_ERROR, _CRT_ASSERT })
		{
			_CrtSetReportMode(reportType, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
			_CrtSetReportFile(reportType, _CRTDBG_FILE_STDERR);
		}
	#endif
#endif
	}

	bool PlatformUtils::ShowErrorMessage(const std::string& title, const std::string& message)
	{
		if (s_ErrorDialogsDisabled)
			return false;

#if defined(ST_PLATFORM_WINDOWS)
		return ::MessageBoxW(nullptr, Widen(message).c_str(), Widen(title).c_str(), MB_OK | MB_ICONERROR | MB_SETFOREGROUND) != 0;
#elif defined(ST_PLATFORM_MACOS)
		const CFStringRef header = CreateString(title);
		const CFStringRef text = CreateString(message);
		CFOptionFlags response = 0;
		const SInt32 result = CFUserNotificationDisplayAlert(0.0, kCFUserNotificationStopAlertLevel, nullptr, nullptr, nullptr, header, text, nullptr, nullptr, nullptr, &response);
		if (header)
			CFRelease(header);
		if (text)
			CFRelease(text);
		return result == 0;
#else
		// Without a display the dialogs end at once, with the code of a closed window.
		if (PlatformUtils::GetEnvironment("DISPLAY").empty() && PlatformUtils::GetEnvironment("WAYLAND_DISPLAY").empty())
			return false;

		// The text is plain: zenity would read it as markup.
		return RunDialog({ "zenity", "--error", "--no-markup", "--title", title, "--text", message })
			|| RunDialog({ "kdialog", "--title", title, "--error", message });
#endif
	}

	std::string PlatformUtils::GetEnvironment(const std::string& name)
	{
#ifdef ST_PLATFORM_WINDOWS
		const DWORD size = ::GetEnvironmentVariableA(name.c_str(), nullptr, 0);
		if (size == 0)
			return {};

		std::string value(size, '\0');
		const DWORD written = ::GetEnvironmentVariableA(name.c_str(), value.data(), size);
		value.resize(written);
		return value;
#else
		const char* value = std::getenv(name.c_str());
		return value ? std::string(value) : std::string();
#endif
	}

	void PlatformUtils::SetEnvironment(const std::string& name, const std::string& value)
	{
#ifdef ST_PLATFORM_WINDOWS
		::SetEnvironmentVariableA(name.c_str(), value.empty() ? nullptr : value.c_str());
		// The C runtime keeps its own copy of the environment (used by getenv and by
		// libraries such as the Vulkan loader); keep it in sync.
		_putenv_s(name.c_str(), value.c_str());
#else
		if (value.empty())
			unsetenv(name.c_str());
		else
			setenv(name.c_str(), value.c_str(), 1);
#endif
	}

	uint32_t PlatformUtils::GetProcessID()
	{
#ifdef ST_PLATFORM_WINDOWS
		return (uint32_t)::GetCurrentProcessId();
#else
		return (uint32_t)getpid();
#endif
	}

	bool PlatformUtils::IsProcessRunning(uint32_t id)
	{
		if (id == 0)
			return false;
#ifdef ST_PLATFORM_WINDOWS
		HANDLE process = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)id);
		// Processes of other users, and those of the system, refuse to be opened.
		if (!process)
			return ::GetLastError() == ERROR_ACCESS_DENIED;
		// A process that has ended stays there while others hold it open.
		DWORD exitCode = 0;
		const bool running = ::GetExitCodeProcess(process, &exitCode) && exitCode == STILL_ACTIVE;
		::CloseHandle(process);
		return running;
#else
		// Signal 0 only asks whether there is a process that could take a signal.
		if (id > (uint32_t)std::numeric_limits<pid_t>::max())
			return false;
		return kill((pid_t)id, 0) == 0 || errno == EPERM;
#endif
	}

}
