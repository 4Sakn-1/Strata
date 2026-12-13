#pragma once

#include <string>

namespace Strata::Tests {

	/// Name of the hidden test case that crashes on purpose (see CrashHandlerTests.cpp).
	inline constexpr const char* c_CrashingTestName = "A crash inside a test case is reported";
	/// Name of the hidden test case whose second thread crashes on purpose while the test
	/// makes assertions.
	inline constexpr const char* c_CrashingThreadTestName = "A crash of another thread of a test case is reported";

	/// Ends the process the way @p scenario names: "access-violation", "stack-overflow",
	/// "small-stack", "abort", "exception", "verify", "long-activity", "test-case" or
	/// "test-case-thread".
	///
	/// Tests run this executable as a child process ("StrataTests --crash <scenario>") and
	/// inspect what it reports before it dies. Returns only when the scenario is unknown
	/// or failed to end the process.
	int RunCrashScenario(const std::string& scenario);

	/// Writes through a null pointer.
	void TriggerAccessViolation();

}
