#pragma once

#include <string_view>

namespace Strata::Tests {

	/// What "StrataTests --terminal <scenario>" does, for the tests of PseudoTerminal, which
	/// run it on a terminal:
	/// - "hello" prints "hello in:<i> out:<o>", where <i> and <o> are 1 when the standard
	///   input and output are terminals, and exits with 0;
	/// - "lines" answers the lines that it reads: "size" with "reported <columns>x<rows>",
	///   the size of its terminal, and "exit <code>" by exiting with that code;
	/// - "environment" prints "variable:<value>" for STRATA_TERMINAL_TEST, "term:<value>" for
	///   TERM and "directory:<path>" for the directory it runs in, each on a line of its own,
	///   and exits with 0;
	/// - "flood" prints 8 MiB of lines, then "flood-end", and exits with 0;
	/// - "family" starts a child that runs "sleep", prints "family <own id> <id of the
	///   child>" and waits, ignoring the hangup of its terminal, until it is killed;
	/// - "sleep" waits likewise;
	/// - "bytes" reads its terminal raw, as full-screen programs do, and prints
	///   "bytes <hex>" for every read, the bytes in two lowercase hexadecimal digits each,
	///   until it is killed;
	/// - "mouse" does the same after asking its terminal for the mouse, buttons and drags,
	///   reported as SGR sequences, and "focus" after asking to hear when the terminal gets
	///   and loses the focus;
	/// - "fullscreen" does the same after changing its terminal as full-screen programs do:
	///   it goes to the screen of its own, asks for the mouse and the keys of applications
	///   and hides the cursor;
	/// - "count" prints "line 1" to "line 300" and then answers as "lines" does.
	/// Text is UTF-8. Returns the exit code of the process, 2 when the scenario is unknown.
	int RunTerminalScenario(std::string_view scenario);

}
