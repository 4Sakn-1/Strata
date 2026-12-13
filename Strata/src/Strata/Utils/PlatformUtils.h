#pragma once

#include <cstdint>
#include <string>

namespace Strata {

	/// Monotonic clock used for frame timing.
	class Time
	{
	public:
		/// Seconds elapsed since the clock was first queried. Never goes backwards.
		static double GetTime();
	};

	/// Operating system services that have no better home.
	///
	/// Function names deliberately avoid the Win32 API names (GetEnvironmentVariable, ...):
	/// Windows.h turns those into macros, which would silently rename our members.
	class PlatformUtils
	{
	public:
		/// Stops the operating system and C runtime from showing modal crash or assertion
		/// dialogs, and ShowErrorMessage from showing its own. Unattended runs (tests, exports,
		/// AI-driven sessions) must terminate with an exit code instead of waiting for someone
		/// to click a button.
		static void DisableErrorDialogs();
		/// Shows @p message, UTF-8 like @p title, in a dialog of the system that says something
		/// went wrong, and waits until the user closes it. Linux has no dialogs of its own:
		/// there the dialog is that of zenity, or else of kdialog. Returns false, without a
		/// word, when it cannot show one: after DisableErrorDialogs, where neither program is
		/// installed, and without a display.
		static bool ShowErrorMessage(const std::string& title, const std::string& message);

		/// Value of an environment variable, or an empty string when it is not set.
		static std::string GetEnvironment(const std::string& name);
		/// Sets an environment variable for this process. An empty value removes it.
		static void SetEnvironment(const std::string& name, const std::string& value);

		/// The identifier of this process, as the system gives it.
		static uint32_t GetProcessID();
		/// Whether a process with the identifier @p id runs, also one of another user. The
		/// system gives the identifiers of processes that ended to new ones in time, which
		/// this cannot tell apart. 0 names no process.
		static bool IsProcessRunning(uint32_t id);
	};

}
