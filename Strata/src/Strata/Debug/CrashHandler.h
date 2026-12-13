#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace Strata {

	/// Makes crashes diagnosable.
	///
	/// Once installed, anything that ends the process abnormally (an invalid memory access, a
	/// stack overflow, a failed ST_VERIFY, an unhandled C++ exception, abort) first writes the
	/// reason and a stack trace to stderr and to the log. The process then terminates the way
	/// it would have without the handler, so exit codes and crash dumps are unaffected.
	///
	/// Writing the report is bounded in time: a crash never turns into a hang.
	class CrashHandler
	{
	public:
		/// Installs the process-wide handlers. Later calls do nothing.
		static void Install();

		/// Describes what the process is busy with, for example "loading scene 'Level1'".
		/// Crash reports include the text. An empty string clears it.
		static void SetActivity(const std::string& activity);

		/// Captures the call stack of the calling thread as readable lines, innermost first.
		/// Functions are named when debug symbols are available; optimized builds may merge
		/// inlined functions into their callers. A function that keeps calling itself takes
		/// up a single line.
		/// @param skipFrames Number of innermost frames to leave out; 0 starts at the caller.
		/// @param maxFrames Upper limit for the number of lines, at most 64.
		static std::vector<std::string> CaptureStackTrace(size_t skipFrames = 0, size_t maxFrames = 64);

		/// Writes a crash report with the calling thread's stack trace. The installed handlers
		/// report on their own; this is for hosts with their own fatal error handling, such as
		/// test frameworks. Only the first report of a process is written.
		static void Report(const char* reason);
	};

}
