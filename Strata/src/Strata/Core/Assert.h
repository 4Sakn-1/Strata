#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Core/Log.h"

#include <functional>
#include <string>

namespace Strata {

	/// Describes a failed ST_ASSERT / ST_VERIFY check.
	struct AssertionFailure
	{
		const char* Expression = "";  ///< Text of the condition that evaluated to false.
		const char* File = "";        ///< Source file containing the check.
		int Line = 0;                 ///< Line of the check.
		std::string Message;          ///< Optional formatted message supplied by the caller.
		bool Core = false;            ///< True when raised by engine code, false for client code.
	};

	/// Central handling of failed assertions.
	///
	/// By default a failure is logged and the process stops: it breaks into an attached
	/// debugger, otherwise it aborts. Tests install their own handler to turn failures into
	/// exceptions so that misuse of an API can be verified without crashing the test runner.
	class Assert
	{
	public:
		using FailureHandler = std::function<void(const AssertionFailure&)>;

		/// Replaces the failure handler. Passing an empty handler restores the default.
		static void SetFailureHandler(FailureHandler handler);

		/// Reports a failed check to the active handler. Called by the assertion macros.
		static void ReportFailure(bool core, const char* expression, const char* file, int line, std::string message = {});

		/// Number of failures reported since the process started.
		static uint64_t GetFailureCount();
	};

}

#define ST_INTERNAL_ASSERT_IMPL(core, check, ...) \
	do \
	{ \
		if (!(check)) \
			::Strata::Assert::ReportFailure(core, ST_STRINGIFY_MACRO(check), __FILE__, __LINE__ __VA_OPT__(, ::fmt::format(__VA_ARGS__))); \
	} while (false)

// Verifies are always evaluated and reported, in every configuration.
#define ST_VERIFY(check, ...) ST_INTERNAL_ASSERT_IMPL(false, check __VA_OPT__(,) __VA_ARGS__)
#define ST_CORE_VERIFY(check, ...) ST_INTERNAL_ASSERT_IMPL(true, check __VA_OPT__(,) __VA_ARGS__)

#ifdef ST_ENABLE_ASSERTS
	// Asserts take the condition and an optional fmt-style message with arguments.
	#define ST_ASSERT(check, ...) ST_INTERNAL_ASSERT_IMPL(false, check __VA_OPT__(,) __VA_ARGS__)
	#define ST_CORE_ASSERT(check, ...) ST_INTERNAL_ASSERT_IMPL(true, check __VA_OPT__(,) __VA_ARGS__)
#else
	#define ST_ASSERT(...)
	#define ST_CORE_ASSERT(...)
#endif
