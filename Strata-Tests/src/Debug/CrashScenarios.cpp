#include "Debug/CrashScenarios.h"

#include "TestUtils.h"

#include <Strata/Core/Assert.h>
#include <Strata/Core/Log.h>
#include <Strata/Debug/CrashHandler.h>

#include <catch2/catch_session.hpp>

#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <thread>

namespace Strata::Tests {

	namespace {

		int OverflowStack(int depth);
		int CountDown(int depth);

		// Calling through volatile pointers keeps the compiler from turning the recursion into
		// a loop, and from rejecting the one that never ends.
		int (*volatile s_OverflowStack)(int) = OverflowStack;
		int (*volatile s_CountDown)(int) = CountDown;

		int OverflowStack(int depth)
		{
			volatile char frame[512];
			frame[0] = (char)depth;
			return s_OverflowStack(depth + 1) + frame[0];
		}

		// Calls itself @p depth times and keeps next to nothing on the stack while it does.
		int CountDown(int depth)
		{
			return depth > 0 ? s_CountDown(depth - 1) + 1 : 0;
		}

	}

	void TriggerAccessViolation()
	{
		volatile int* target = nullptr;
		*target = 42;
	}

	int RunCrashScenario(const std::string& scenario)
	{
		// The parent process owns the test log file. Everything this process has to say goes to
		// the console, where the parent reads it.
		LogSpecification logSpecification;
		logSpecification.FilePath.clear();
		Log::Init(logSpecification);

		CrashHandler::SetActivity("running crash scenario '" + scenario + "'");

		if (scenario == "access-violation")
			TriggerAccessViolation();
		else if (scenario == "stack-overflow")
			s_OverflowStack(0);
		else if (scenario == "thread-stack-overflow")
		{
			// A thread that the engine could have started, which overflows its stack.
			std::thread overflowing([]()
			{
				CrashHandler::PrepareThread();
				s_OverflowStack(0);
			});
			overflowing.join();
		}
		else if (scenario == "small-stack")
			RunWithSmallStack([]() { s_CountDown((int)SmallStackDepth); });
		else if (scenario == "abort")
			std::abort();
		else if (scenario == "exception")
			throw std::runtime_error("deliberate test exception");
		else if (scenario == "verify")
			ST_CORE_VERIFY(scenario.empty(), "deliberate test failure");
		else if (scenario == "long-activity")
		{
			// 300 bytes of two-byte characters: more than a report keeps.
			std::string activity;
			for (int i = 0; i < 150; i++)
				activity += "\xC3\xA9";

			CrashHandler::SetActivity(activity);
			std::abort();
		}
		else if (scenario == "test-case")
		{
			const char* arguments[] = { "StrataTests", c_CrashingTestName };
			return Catch::Session().run(2, arguments);
		}
		else if (scenario == "test-case-thread")
		{
			const char* arguments[] = { "StrataTests", c_CrashingThreadTestName };
			return Catch::Session().run(2, arguments);
		}

		std::fprintf(stderr, "Crash scenario '%s' is unknown or did not end the process\n", scenario.c_str());
		return 2;
	}

}
