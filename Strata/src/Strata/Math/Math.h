#pragma once

#include <glm/glm.hpp>

namespace Strata::Math {

	/// Takes a 2D transform apart into the translation, rotation (radians, counter-clockwise)
	/// and scale it is made of; see TransformComponent.
	///
	/// A mirrored transform comes out with a negative Y scale. A transform that shears, as
	/// the product of a rotation and an uneven scale can, has no exact answer: the result
	/// keeps the direction of its X axis and the length of both axes.
	void DecomposeTransform(const glm::mat4& transform, glm::vec3& translation, float& rotation, glm::vec2& scale);

	/// Finds the 2D transform that undoes another one. Z, which a 2D transform only ever
	/// moves, is moved back exactly.
	///
	/// Returns false and leaves @p inverse alone when there is no such transform: a scale of
	/// zero flattens everything onto a line or a point, and nothing can tell afterwards
	/// where it came from.
	bool InverseTransform(const glm::mat4& transform, glm::mat4& inverse);

}
