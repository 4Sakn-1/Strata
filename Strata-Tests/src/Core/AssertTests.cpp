#include "TestUtils.h"

#include <Strata/Core/Assert.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace Strata;
using Catch::Matchers::ContainsSubstring;

TEST_CASE("Verify reports failures in every configuration", "[core][assert]")
{
	const uint64_t failures = Assert::GetFailureCount();

	CHECK_NOTHROW([] { ST_VERIFY(1 + 1 == 2); }());
	CHECK_NOTHROW([] { ST_CORE_VERIFY(true, "never shown {0}", 1); }());
	CHECK(Assert::GetFailureCount() == failures);

	CHECK_THROWS_AS([] { ST_VERIFY(1 + 1 == 3); }(), Tests::AssertionException);
	CHECK_THROWS_WITH([] { ST_CORE_VERIFY(false, "value was {0}", 42); }(), ContainsSubstring("value was 42"));
	CHECK(Assert::GetFailureCount() == failures + 2);
}

TEST_CASE("Verify evaluates its condition exactly once", "[core][assert]")
{
	int evaluations = 0;
	ST_VERIFY(++evaluations > 0);
	CHECK(evaluations == 1);
}

TEST_CASE("Assert is active only in debug builds", "[core][assert]")
{
	int evaluations = 0;
	auto check = [&] { ST_ASSERT(++evaluations < 0, "debug only"); };

#ifdef ST_DEBUG
	CHECK_THROWS_AS(check(), Tests::AssertionException);
	CHECK(evaluations == 1);
#else
	// Compiled out entirely: the condition is not even evaluated.
	CHECK_NOTHROW(check());
	CHECK(evaluations == 0);
#endif
}

TEST_CASE("Assertion failures describe themselves", "[core][assert]")
{
	AssertionFailure captured;
	Assert::SetFailureHandler([&](const AssertionFailure& failure) { captured = failure; });

	const int line = __LINE__ + 1;
	ST_CORE_VERIFY(2 < 1, "math is {0}", "broken");

	// Restore the handler used by the rest of the test suite before checking anything.
	Tests::InstallAssertionHandler();

	CHECK(std::string(captured.Expression) == "2 < 1");
	CHECK(captured.Message == "math is broken");
	CHECK(captured.Line == line);
	CHECK(captured.Core);
	CHECK_THAT(std::string(captured.File), ContainsSubstring("AssertTests.cpp"));

	Assert::SetFailureHandler([&](const AssertionFailure& failure) { captured = failure; });
	ST_VERIFY(false);
	Tests::InstallAssertionHandler();

	CHECK_FALSE(captured.Core);
	CHECK(captured.Message.empty());
}
