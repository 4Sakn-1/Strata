#include "TestUtils.h"

#include <Strata/Core/FileSystem.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cstdint>
#include <limits>
#include <span>
#include <string>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;

namespace {

	// Runs the tests in the mode that answers its standard input through a StdioChannel, in
	// the mode @p mode of RunStdioEcho, with @p input as that input.
	ProcessResult Echo(const std::string& directoryName, const std::string& input, const std::string& mode, bool captureErrors = false)
	{
		const std::filesystem::path directory = CreateCleanDirectory(directoryName);
		const std::filesystem::path inputFile = directory / "Input.txt";
		REQUIRE(FileSystem::WriteFileBinary(inputFile, std::span<const uint8_t>((const uint8_t*)input.data(), input.size())));

		ProcessOptions options;
		options.Input = inputFile;
		options.CaptureErrors = captureErrors;
		return RunProcess(FileSystem::GetExecutablePath(), { "--stdio", mode }, options);
	}

}

TEST_CASE("Stdio channels take lines from the standard input and send lines to the standard output", "[core][stdiochannel]")
{
	SECTION("lines end in a line feed, a carriage return and a line feed, or the input")
	{
		const ProcessResult result = Echo("Stdio-Channel-Lines", "first\r\nsecond\n\n\r\nthird \xC3\xBC\nlast", "64");
		REQUIRE(result.Started);
		CHECK(result.ExitCode == 0);
		CHECK(result.Output == "<first>\n<second>\n<third \xC3\xBC>\n<last>\nlines: 4\n");
	}

	SECTION("an empty input has no lines")
	{
		const ProcessResult result = Echo("Stdio-Channel-Empty", "", "64");
		REQUIRE(result.Started);
		CHECK(result.ExitCode == 0);
		CHECK(result.Output == "lines: 0\n");
	}

	SECTION("lines may be longer than what is read at a time")
	{
		std::string input;
		std::string expected;
		for (uint32_t i = 0; i < 4000; i++)
		{
			const std::string line = "line " + std::to_string(i) + " " + std::string(i % 700, (char)('a' + i % 26));
			input += line + (i % 3 == 0 ? "\r\n" : "\n");
			expected += "<" + line + ">\n";
		}
		input += std::string(200 * 1024, 'z');
		expected += "<" + std::string(200 * 1024, 'z') + ">\nlines: 4001\n";

		const ProcessResult result = Echo("Stdio-Channel-Long", input, "1048576");
		REQUIRE(result.Started);
		CHECK(result.ExitCode == 0);
		CHECK(result.Output == expected);
	}
}

TEST_CASE("Stdio channels end the input at a line that is too long", "[core][stdiochannel]")
{
	SECTION("lines up to the limit are taken, with the carriage return that ends them too")
	{
		const ProcessResult result = Echo("Stdio-Channel-Limit", "12345678\n12345678\r\n123456789\nnever\n", "8");
		REQUIRE(result.Started);
		CHECK(result.ExitCode == 0);
		CHECK(result.Output == "<12345678>\n<12345678>\nlines: 2\n");
	}

	SECTION("the last line counts as well")
	{
		const ProcessResult result = Echo("Stdio-Channel-Last", "abc\n123456789", "8");
		REQUIRE(result.Started);
		CHECK(result.ExitCode == 0);
		CHECK(result.Output == "<abc>\nlines: 1\n");
	}

	SECTION("the largest length there is takes every line")
	{
		const ProcessResult result = Echo("Stdio-Channel-Largest", "first\r\nsecond", std::to_string(std::numeric_limits<size_t>::max()));
		REQUIRE(result.Started);
		CHECK(result.ExitCode == 0);
		CHECK(result.Output == "<first>\n<second>\nlines: 2\n");
	}

	SECTION("the error says why")
	{
		const ProcessResult result = Echo("Stdio-Channel-Error", std::string(64 * 1024 + 10, 'x') + "\nnever\n", "1000", true);
		REQUIRE(result.Started);
		CHECK(result.ExitCode == 0);
		CHECK_THAT(result.Output, ContainsSubstring("lines: 0\n"));
		CHECK_THAT(result.Output, ContainsSubstring("A line of the standard input is longer than 1000 bytes"));
		CHECK_THAT(result.Output, !ContainsSubstring("never"));
	}
}

TEST_CASE("A process makes only one stdio channel", "[core][stdiochannel]")
{
	const ProcessResult result = Echo("Stdio-Channel-Twice", "", "twice", true);
	REQUIRE(result.Started);
	CHECK(result.ExitCode != 0);
	CHECK_THAT(result.Output, ContainsSubstring("Only one StdioChannel can be made in a process"));
}

TEST_CASE("Stdio channels take lines of at least one byte", "[core][stdiochannel]")
{
	// A channel that is refused leaves the way free for one that can be made.
	const ProcessResult result = Echo("Stdio-Channel-Zero", "line\n", "zero", true);
	REQUIRE(result.Started);
	CHECK(result.ExitCode == 0);
	CHECK_THAT(result.Output, ContainsSubstring("A StdioChannel has to take lines of at least one byte"));
	CHECK_THAT(result.Output, ContainsSubstring("<line>\nlines: 1\n"));
}

TEST_CASE("Stdio channels end an input that cannot be read, after an error", "[core][stdiochannel]")
{
	for (const std::string mode : { "no-input", "write-only-input" })
	{
		INFO("The mode is " << mode);
		const ProcessResult result = Echo("Stdio-Channel-" + mode, "never\n", mode, true);
		REQUIRE(result.Started);
		CHECK(result.ExitCode == 0);
		CHECK_THAT(result.Output, ContainsSubstring("The standard input cannot be read"));
		CHECK_THAT(result.Output, ContainsSubstring("lines: 0\n"));
		CHECK_THAT(result.Output, !ContainsSubstring("never"));
	}
}

TEST_CASE("Stdio channels fail to send what nothing reads, and the process goes on", "[core][stdiochannel]")
{
	// A process that a signal ended has no exit code of its own (see RunProcess).
	const ProcessResult result = Echo("Stdio-Channel-Unread", "", "unread-output", true);
	REQUIRE(result.Started);
	CHECK(result.ExitCode == 0);
	CHECK(result.Output.empty());
}
