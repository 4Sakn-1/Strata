#pragma once

#include <glm/glm.hpp>

#include <cmath>
#include <sstream>
#include <string>

namespace Strata::Tests {

	/// True when every element of @p actual is within @p tolerance of @p expected.
	inline bool MatricesMatch(const glm::mat4& actual, const glm::mat4& expected, float tolerance = 1e-4f)
	{
		for (int column = 0; column < 4; column++)
		{
			for (int row = 0; row < 4; row++)
			{
				if (!(std::abs(actual[column][row] - expected[column][row]) <= tolerance))
					return false;
			}
		}

		return true;
	}

	/// Formats a matrix for test failure messages, one row to a line.
	inline std::string ToString(const glm::mat4& matrix)
	{
		std::ostringstream stream;
		for (int row = 0; row < 4; row++)
		{
			stream << "\n  ";
			for (int column = 0; column < 4; column++)
				stream << matrix[column][row] << (column < 3 ? ", " : "");
		}

		return stream.str();
	}

}

/// Checks that two matrices are the same within rounding.
#define CHECK_MATRIX(actual, expected) \
	do \
	{ \
		const glm::mat4 actualMatrix = (actual); \
		const glm::mat4 expectedMatrix = (expected); \
		INFO("Matrix is " << ::Strata::Tests::ToString(actualMatrix) << "\nexpected " << ::Strata::Tests::ToString(expectedMatrix)); \
		CHECK(::Strata::Tests::MatricesMatch(actualMatrix, expectedMatrix)); \
	} while (false)
