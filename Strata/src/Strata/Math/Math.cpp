#include "stpch.h"
#include "Strata/Math/Math.h"

namespace Strata::Math {

	void DecomposeTransform(const glm::mat4& transform, glm::vec3& translation, float& rotation, glm::vec2& scale)
	{
		const glm::vec2 xAxis(transform[0]);
		const glm::vec2 yAxis(transform[1]);

		translation = glm::vec3(transform[3]);
		scale = { glm::length(xAxis), glm::length(yAxis) };

		// The axes run opposite ways around when the transform mirrors.
		if (xAxis.x * yAxis.y - xAxis.y * yAxis.x < 0.0f)
			scale.y = -scale.y;

		// An axis without length points nowhere: the other one has to say how the transform
		// is turned.
		if (scale.x > 0.0f)
			rotation = std::atan2(xAxis.y, xAxis.x);
		else if (scale.y != 0.0f)
			rotation = std::atan2(-yAxis.x, yAxis.y);
		else
			rotation = 0.0f;
	}

	bool InverseTransform(const glm::mat4& transform, glm::mat4& inverse)
	{
		const glm::vec2 xAxis(transform[0]);
		const glm::vec2 yAxis(transform[1]);
		const glm::vec3 translation(transform[3]);

		const float determinant = xAxis.x * yAxis.y - xAxis.y * yAxis.x;
		if (determinant == 0.0f)
			return false;

		const glm::vec2 inverseXAxis = { yAxis.y / determinant, -xAxis.y / determinant };
		const glm::vec2 inverseYAxis = { -yAxis.x / determinant, xAxis.x / determinant };
		const glm::vec2 inverseTranslation = -(inverseXAxis * translation.x + inverseYAxis * translation.y);

		// A transform that all but flattens space has an inverse too large for a float.
		for (const glm::vec2& column : { inverseXAxis, inverseYAxis, inverseTranslation })
		{
			if (!std::isfinite(column.x) || !std::isfinite(column.y))
				return false;
		}

		inverse = glm::mat4(1.0f);
		inverse[0] = { inverseXAxis, 0.0f, 0.0f };
		inverse[1] = { inverseYAxis, 0.0f, 0.0f };
		inverse[3] = { inverseTranslation, -translation.z, 1.0f };
		return true;
	}

}
