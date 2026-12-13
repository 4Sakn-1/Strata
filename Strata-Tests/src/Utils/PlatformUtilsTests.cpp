#include "TestUtils.h"

#include <Strata/Utils/PlatformUtils.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace Strata;
using namespace Strata::Tests;

TEST_CASE("Error messages are not shown once error dialogs are disabled", "[utils][platform]")
{
	// The tests disable error dialogs before they run: nobody is there to close one, and the
	// call returns at once instead of waiting for someone.
	PlatformUtils::DisableErrorDialogs();
	CHECK_FALSE(PlatformUtils::ShowErrorMessage("Strata", "Nobody sees this."));
}

TEST_CASE("Processes are known by their identifiers while they run", "[utils][platform]")
{
	const uint32_t self = PlatformUtils::GetProcessID();
	CHECK(self != 0);
	CHECK(PlatformUtils::IsProcessRunning(self));
	CHECK_FALSE(PlatformUtils::IsProcessRunning(0));

	// A process that has ended runs no more. Its identifier is given to a new process only in
	// time, not at once.
	const ProcessResult child = RunProcess(GetPythonExecutable(), { "-I", "-c", "import os; print(os.getpid())" });
	REQUIRE(child.Started);
	REQUIRE(child.ExitCode == 0);
	const uint32_t ended = (uint32_t)std::stoul(child.Output);
	CHECK(ended != self);
	CHECK_FALSE(PlatformUtils::IsProcessRunning(ended));
}
