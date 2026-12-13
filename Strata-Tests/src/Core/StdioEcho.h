#pragma once

#include <string_view>

namespace Strata::Tests {

	/// What "StrataTests --stdio <mode>" does, for the tests of StdioChannel. With a number
	/// for @p mode, it answers every line of its standard input, received through a
	/// StdioChannel that takes lines of up to that many bytes, with the line in angle
	/// brackets, and the end of the input with "lines: " and the number of lines. The other
	/// modes make channels that the tests cannot make in their own process:
	/// - "twice" makes a second channel, which fails;
	/// - "zero" has a channel for lines of 0 bytes refused, and answers its input through
	///   one of the default length after that;
	/// - "no-input" answers its input without a standard input, and "write-only-input" with
	///   one that is open for writing only;
	/// - "unread-output" sends a line to a standard output that nothing reads.
	/// Returns the exit code of the process: 0 when it answered everything, and in
	/// "unread-output" when the line could not be sent; 2 when the mode cannot be used.
	int RunStdioEcho(std::string_view mode);

}
