#include "TestUtils.h"
#include "Debug/CrashScenarios.h"

#include <Strata/Core/FileSystem.h>
#include <Strata/Debug/CrashHandler.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <thread>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;

namespace {

	// Runs this executable as a child process that ends the way the scenario names.
	ProcessResult RunScenario(const std::string& scenario)
	{
		return RunProcess(FileSystem::GetExecutablePath(), { "--crash", scenario });
	}

	size_t CountOccurrences(const std::string& text, const std::string& pattern)
	{
		size_t count = 0;
		for (size_t position = text.find(pattern); position != std::string::npos; position = text.find(pattern, position + pattern.size()))
			count++;
		return count;
	}

	// What every crash report has in common.
	void CheckCrashReport(const ProcessResult& result, const std::string& reason)
	{
		CAPTURE(result.Output);
		REQUIRE(result.Started);
		CHECK(result.ExitCode != 0);
		CHECK_THAT(result.Output, ContainsSubstring("Fatal error: " + reason));
		CHECK_THAT(result.Output, ContainsSubstring("Stack trace:\n    "));

		// Written once to stderr and once to the log, however many handlers the crash passes.
		CHECK(CountOccurrences(result.Output, "Fatal error: ") == 2);
	}

}

// Hidden: only run by the "test-case" crash scenario.
TEST_CASE(c_CrashingTestName, "[.][crash-scenario]")
{
	TriggerAccessViolation();
}

// Hidden: only run by the "test-case-thread" crash scenario. The test goes on making
// assertions while the other thread crashes, as tests do whose engine runs threads.
TEST_CASE(c_CrashingThreadTestName, "[.][crash-scenario]")
{
	std::thread crashing(TriggerAccessViolation);
	for (int assertion = 0; assertion < 10000000; assertion++)
		CHECK(assertion >= 0);
	crashing.join();
}

TEST_CASE("CrashHandler captures the calling thread's stack", "[debug][crash]")
{
	[[maybe_unused]] const int captureLine = __LINE__ + 1;
	const std::vector<std::string> frames = CrashHandler::CaptureStackTrace();

	// At the very least: this test, the test framework and main.
	REQUIRE(frames.size() >= 3);
	CHECK(frames.size() <= 64);
	for (const std::string& frame : frames)
		CHECK_FALSE(frame.empty());

#if defined(ST_PLATFORM_WINDOWS) && defined(ST_DEBUG)
	// Debug builds have symbols: the innermost frame is this test, at the line of the call.
	CHECK_THAT(frames[0], ContainsSubstring("StrataTests.exe!"));
	CHECK_THAT(frames[0], ContainsSubstring("(CrashHandlerTests.cpp:" + std::to_string(captureLine) + ")"));
#endif

	SECTION("innermost frames can be skipped")
	{
		const std::vector<std::string> all = CrashHandler::CaptureStackTrace();
		const std::vector<std::string> skipped = CrashHandler::CaptureStackTrace(1);
		REQUIRE(skipped.size() == all.size() - 1);
		CHECK(skipped[0] == all[1]);

		CHECK(CrashHandler::CaptureStackTrace(100000).empty());
	}

	SECTION("the number of frames can be limited")
	{
		CHECK(CrashHandler::CaptureStackTrace(0, 2).size() == 2);
		CHECK(CrashHandler::CaptureStackTrace(0, 0).empty());
		CHECK(CrashHandler::CaptureStackTrace(0, 100000).size() == frames.size());
	}
}

TEST_CASE("A crashing process reports why and where it died", "[debug][crash]")
{
	SECTION("invalid memory access")
	{
		const ProcessResult result = RunScenario("access-violation");
#ifdef ST_PLATFORM_WINDOWS
		CheckCrashReport(result, "Access violation writing address 0x0000000000000000");
#else
		CheckCrashReport(result, "Segmentation fault");
#endif
		CHECK_THAT(result.Output, ContainsSubstring("While: running crash scenario 'access-violation'"));

#if defined(ST_PLATFORM_WINDOWS) && defined(ST_DEBUG)
		// The trace starts at the faulting function, not somewhere inside the handler.
		CHECK_THAT(result.Output, ContainsSubstring("Stack trace:\n    StrataTests.exe!Strata::Tests::TriggerAccessViolation (CrashScenarios.cpp:"));
		CHECK_THAT(result.Output, ContainsSubstring("StrataTests.exe!Strata::Tests::RunCrashScenario (CrashScenarios.cpp:"));
		CHECK_THAT(result.Output, ContainsSubstring("StrataTests.exe!main (TestMain.cpp:"));
#endif
	}

	SECTION("stack overflow")
	{
		const ProcessResult result = RunScenario("stack-overflow");
#ifdef ST_PLATFORM_WINDOWS
		CheckCrashReport(result, "Stack overflow");
#else
		CheckCrashReport(result, "");
#endif

#if defined(ST_PLATFORM_WINDOWS) && defined(ST_DEBUG)
		// The recursion is folded into one line, which leaves room for what started it.
		CHECK_THAT(result.Output, ContainsSubstring("OverflowStack (CrashScenarios.cpp:"));
		CHECK_THAT(result.Output, ContainsSubstring("), repeated "));
		CHECK_THAT(result.Output, ContainsSubstring("StrataTests.exe!Strata::Tests::RunCrashScenario (CrashScenarios.cpp:"));
		CHECK_THAT(result.Output, ContainsSubstring("StrataTests.exe!main (TestMain.cpp:"));
#endif
	}

	SECTION("stack overflow of another thread that the crash handler prepared")
	{
		const ProcessResult result = RunScenario("thread-stack-overflow");
#ifdef ST_PLATFORM_WINDOWS
		CheckCrashReport(result, "Stack overflow");
#else
		CheckCrashReport(result, "");
#endif
	}

	SECTION("abort")
	{
		const ProcessResult result = RunScenario("abort");
		CheckCrashReport(result, "abort() was called");
		CHECK_THAT(result.Output, ContainsSubstring("While: running crash scenario 'abort'"));
	}

	SECTION("unhandled C++ exception")
	{
		const ProcessResult result = RunScenario("exception");
		CheckCrashReport(result, "Unhandled C++ exception: deliberate test exception");
	}

	SECTION("failed verify")
	{
		const ProcessResult result = RunScenario("verify");
		CheckCrashReport(result, "abort() was called");
		CHECK_THAT(result.Output, ContainsSubstring("Assertion 'scenario.empty()' failed at CrashScenarios.cpp:"));
		CHECK_THAT(result.Output, ContainsSubstring("deliberate test failure"));
	}

	SECTION("crash inside a test case")
	{
		const ProcessResult result = RunScenario("test-case");
		CheckCrashReport(result, "");
		CHECK_THAT(result.Output, ContainsSubstring(std::string("While: test case '") + c_CrashingTestName + "'"));

#if defined(ST_PLATFORM_WINDOWS) && defined(ST_DEBUG)
		CHECK_THAT(result.Output, ContainsSubstring("StrataTests.exe!Strata::Tests::TriggerAccessViolation (CrashScenarios.cpp:"));
#endif
	}

	SECTION("crash of another thread inside a test case")
	{
		const ProcessResult result = RunScenario("test-case-thread");
#ifdef ST_PLATFORM_WINDOWS
		CheckCrashReport(result, "Access violation writing address 0x0000000000000000");
#else
		CheckCrashReport(result, "Segmentation fault");
#endif
		CHECK_THAT(result.Output, ContainsSubstring(std::string("While: test case '") + c_CrashingThreadTestName + "'"));

#if defined(ST_PLATFORM_WINDOWS) && defined(ST_DEBUG)
		CHECK_THAT(result.Output, ContainsSubstring("StrataTests.exe!Strata::Tests::TriggerAccessViolation (CrashScenarios.cpp:"));
#endif
	}
}

TEST_CASE("A crash report shortens a long activity without breaking its text", "[debug][crash]")
{
	const ProcessResult result = RunScenario("long-activity");
	CheckCrashReport(result, "abort() was called");

	// 255 bytes fit, which is 127 whole two-byte characters: the 128th is dropped, not cut in half.
	std::string expected;
	for (int i = 0; i < 127; i++)
		expected += "\xC3\xA9";
	CHECK_THAT(result.Output, ContainsSubstring("While: " + expected + "\n"));
}

TEST_CASE("An unknown crash scenario ends the child process normally", "[debug][crash]")
{
	const ProcessResult result = RunScenario("does-not-exist");
	CAPTURE(result.Output);
	REQUIRE(result.Started);
	CHECK(result.ExitCode == 2);
	CHECK_THAT(result.Output, ContainsSubstring("Crash scenario 'does-not-exist' is unknown"));
	CHECK_THAT(result.Output, !ContainsSubstring("Fatal error"));
}
