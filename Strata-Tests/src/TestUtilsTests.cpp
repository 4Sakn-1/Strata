#include "TestUtils.h"

#include <Strata/Core/FileSystem.h>

#include <catch2/catch_test_case_info.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/interfaces/catch_interfaces_registry_hub.hpp>
#include <catch2/interfaces/catch_interfaces_testcase.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cctype>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;

TEST_CASE("Code that tests run on a small stack runs on a thread of its own", "[tests]")
{
	const std::thread::id caller = std::this_thread::get_id();

	std::thread::id runner;
	int calls = 0;
	RunWithSmallStack([&]()
	{
		runner = std::this_thread::get_id();
		calls++;
	});

	// Once, and over by the time the call returns.
	CHECK(calls == 1);
	CHECK(runner != caller);
	CHECK(runner != std::thread::id());

	SECTION("what it throws comes out where it was called from")
	{
		CHECK_THROWS_AS(RunWithSmallStack([]() { throw std::runtime_error("deliberate test exception"); }), std::runtime_error);
		CHECK_THROWS_AS(RunWithSmallStack([]() { ST_CORE_VERIFY(false, "deliberate test failure"); }), AssertionException);
	}

	SECTION("checks can be made there like anywhere else")
	{
		RunWithSmallStack([&]()
		{
			CHECK(std::this_thread::get_id() != caller);
			CHECK(calls == 1);
		});
	}
}

TEST_CASE("Recursion as deep as the data of the tests does not fit on a small stack", "[tests]")
{
	// The child process calls a function that calls itself SmallStackDepth times and keeps
	// next to nothing on the stack while it does. That this is the end of it is what makes
	// the tests on a small stack tests: whatever else recurses that deep needs more.
	const ProcessResult result = RunProcess(FileSystem::GetExecutablePath(), { "--crash", "small-stack" });
	CAPTURE(result.Output);
	REQUIRE(result.Started);

	CHECK(result.ExitCode != 0);
	CHECK_THAT(result.Output, !ContainsSubstring("did not end the process"));

	// The crash handler reports it, as RunWithSmallStack prepares its thread for that.
#ifdef ST_PLATFORM_WINDOWS
	CHECK_THAT(result.Output, ContainsSubstring("Fatal error: Stack overflow"));
#else
	CHECK_THAT(result.Output, ContainsSubstring("Fatal error: "));
#endif
}

TEST_CASE("Runs of one test alone log into files named after the test", "[tests]")
{
	CHECK(GetLogFileName("Framebuffers can be resized") == "Framebuffers can be resized.log");
	CHECK(GetLogFileName("Agents call tools: 'one', \"two\" & <three>/?*|") == "Agents call tools_ _one_, _two_ _ _three_____.log");
	CHECK(GetLogFileName("Names end in a dot. ") == "Names end in a dot.log");
	CHECK(GetLogFileName("Gr\xC3\xBC\xC3\x9F") == "Gr____.log");

	// Long names are cut short, and stay apart by what follows.
	const std::string beginning(200, 'a');
	const std::string first = GetLogFileName(beginning + "1");
	const std::string second = GetLogFileName(beginning + "2");
	CHECK(first.size() == LongestLogFileName);
	CHECK(second.size() == LongestLogFileName);
	CHECK(first.starts_with(std::string(80, 'a')));
	CHECK(first.ends_with(".log"));
	CHECK(first != second);
	CHECK(GetLogFileName(beginning + "1") == first);
}

TEST_CASE("Runs of the tests log into a file of the one test, of several tests, or into none", "[tests]")
{
	// The runs that the test starts write below a directory of its own.
	const std::filesystem::path directory = CreateCleanDirectory("Tests-Logs");
	const ScopedEnvironmentValue output("STRATA_TEST_OUTPUT_DIRECTORY", FileSystem::ToString(directory));
	const std::filesystem::path executable = FileSystem::GetExecutablePath();
	const std::string test = "Log records messages in the history";
	const auto read = [](const std::filesystem::path& file) { return FileSystem::ReadFileText(file).value_or("missing"); };

	const ProcessResult alone = RunProcess(executable, { test });
	CAPTURE(alone.Output);
	REQUIRE(alone.Started);
	CHECK(alone.ExitCode == 0);
	CHECK_THAT(read(directory / "Logs" / FileSystem::ToPath(GetLogFileName(test))), ContainsSubstring("core message 42"));
	CHECK_FALSE(FileSystem::Exists(directory / "StrataTests.log"));

	const ProcessResult several = RunProcess(executable, { test + ",Log discards messages below its level" });
	CAPTURE(several.Output);
	CHECK(several.ExitCode == 0);
	CHECK_THAT(read(directory / "StrataTests.log"), ContainsSubstring("core message 42"));

	// As CTest lists the tests before it runs them.
	REQUIRE(FileSystem::Remove(directory / "StrataTests.log"));
	REQUIRE(FileSystem::Remove(directory / "Logs"));
	const ProcessResult list = RunProcess(executable, { "--list-tests" });
	CHECK(list.ExitCode == 0);
	CHECK_THAT(list.Output, ContainsSubstring(test));
	CHECK(std::filesystem::is_empty(directory));

	// What Catch2 refuses, it refuses as it would without the logs.
	const ProcessResult shard = RunProcess(executable, { "--shard-count", "2", "--shard-index", "2" });
	CHECK(shard.ExitCode == 1);
	CHECK_THAT(shard.Output, ContainsSubstring("The shard count (2) must be greater than the shard index (2)"));
}

TEST_CASE("Every test has a log file of its own for runs of it alone", "[tests]")
{
	const std::vector<Catch::TestCaseHandle>& tests = Catch::getRegistryHub().getTestCaseRegistry().getAllTests();
	REQUIRE(tests.size() > 100);

	// Some file systems take names that differ in case alone for the same.
	std::set<std::string> names;
	for (const Catch::TestCaseHandle& test : tests)
	{
		INFO(test.getTestCaseInfo().name);
		std::string name = GetLogFileName(test.getTestCaseInfo().name);
		CHECK(name.size() <= LongestLogFileName);
		for (char& character : name)
			character = (char)std::tolower((unsigned char)character);
		CHECK(names.insert(name).second);
	}
}
