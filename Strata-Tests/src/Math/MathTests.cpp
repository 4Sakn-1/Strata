#include "MathTestUtils.h"
#include "TestUtils.h"

#include <Strata/Math/Math.h>
#include <Strata/Scene/Components.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <glm/gtc/constants.hpp>

#include <limits>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Approx;

namespace {

	glm::mat4 MakeMatrix(const glm::vec3& translation, float rotation, const glm::vec2& scale)
	{
		TransformComponent transform;
		transform.Translation = translation;
		transform.Rotation = rotation;
		transform.Scale = scale;
		return transform.GetTransform();
	}

	// Takes a matrix apart and puts it together again.
	glm::mat4 Recompose(const glm::mat4& matrix)
	{
		glm::vec3 translation = { 0.0f, 0.0f, 0.0f };
		float rotation = 0.0f;
		glm::vec2 scale = { 0.0f, 0.0f };
		Math::DecomposeTransform(matrix, translation, rotation, scale);
		return MakeMatrix(translation, rotation, scale);
	}

}

TEST_CASE("Transforms are taken apart into translation, rotation and scale", "[math]")
{
	const float rotations[] = { 0.0f, 0.3f, 1.5f, glm::half_pi<float>(), 3.0f, -0.3f, -2.5f, -glm::half_pi<float>() };
	const glm::vec2 scales[] = { { 1.0f, 1.0f }, { 2.0f, 0.5f }, { 0.001f, 1000.0f }, { 7.0f, 7.0f } };

	for (const float expectedRotation : rotations)
	{
		for (const glm::vec2& expectedScale : scales)
		{
			const glm::vec3 expectedTranslation = { 12.5f, -340.0f, 3.25f };

			glm::vec3 translation = { 0.0f, 0.0f, 0.0f };
			float rotation = 0.0f;
			glm::vec2 scale = { 0.0f, 0.0f };
			Math::DecomposeTransform(MakeMatrix(expectedTranslation, expectedRotation, expectedScale), translation, rotation, scale);

			INFO("Rotation " << expectedRotation << ", scale " << expectedScale.x << " x " << expectedScale.y);
			CHECK(translation == expectedTranslation);
			CHECK(rotation == Approx(expectedRotation).margin(1e-5));
			CHECK(scale.x == Approx(expectedScale.x).epsilon(1e-5));
			CHECK(scale.y == Approx(expectedScale.y).epsilon(1e-5));
		}
	}
}

TEST_CASE("A transform that mirrors is taken apart into parts that mirror", "[math]")
{
	// Whichever axis the scale flips, the parts found build the same matrix: a flipped X
	// axis is a flipped Y axis turned half way around.
	const glm::vec2 scales[] = { { -2.0f, 3.0f }, { 2.0f, -3.0f }, { -2.0f, -3.0f }, { -1.0f, 1.0f } };

	for (const glm::vec2& scale : scales)
	{
		for (const float rotation : { 0.0f, 0.5f, 2.8f, -1.2f })
		{
			const glm::mat4 matrix = MakeMatrix({ 1.0f, 2.0f, 3.0f }, rotation, scale);

			INFO("Rotation " << rotation << ", scale " << scale.x << " x " << scale.y);
			CHECK_MATRIX(Recompose(matrix), matrix);
		}
	}

	glm::vec3 translation = { 0.0f, 0.0f, 0.0f };
	float rotation = 0.0f;
	glm::vec2 scale = { 0.0f, 0.0f };
	Math::DecomposeTransform(MakeMatrix({ 0.0f, 0.0f, 0.0f }, 0.0f, { 2.0f, -3.0f }), translation, rotation, scale);

	// The mirroring is always found in the Y scale.
	CHECK(scale.x == Approx(2.0f));
	CHECK(scale.y == Approx(-3.0f));
	CHECK(rotation == Approx(0.0f).margin(1e-6));
}

TEST_CASE("Transforms without size are taken apart without making numbers up", "[math]")
{
	glm::vec3 translation = { 0.0f, 0.0f, 0.0f };
	float rotation = 99.0f;
	glm::vec2 scale = { 99.0f, 99.0f };

	SECTION("no width")
	{
		// The Y axis still says how the transform is turned.
		const glm::mat4 matrix = MakeMatrix({ 4.0f, 5.0f, 6.0f }, 0.75f, { 0.0f, 2.0f });
		Math::DecomposeTransform(matrix, translation, rotation, scale);

		CHECK(translation == glm::vec3(4.0f, 5.0f, 6.0f));
		CHECK(rotation == Approx(0.75f).margin(1e-5));
		CHECK(scale.x == 0.0f);
		CHECK(scale.y == Approx(2.0f));
		CHECK_MATRIX(Recompose(matrix), matrix);
	}

	SECTION("no height")
	{
		const glm::mat4 matrix = MakeMatrix({ 4.0f, 5.0f, 6.0f }, 0.75f, { 2.0f, 0.0f });
		Math::DecomposeTransform(matrix, translation, rotation, scale);

		CHECK(rotation == Approx(0.75f).margin(1e-5));
		CHECK(scale.x == Approx(2.0f));
		CHECK(scale.y == 0.0f);
		CHECK_MATRIX(Recompose(matrix), matrix);
	}

	SECTION("no size at all")
	{
		Math::DecomposeTransform(MakeMatrix({ 4.0f, 5.0f, 6.0f }, 0.75f, { 0.0f, 0.0f }), translation, rotation, scale);

		CHECK(translation == glm::vec3(4.0f, 5.0f, 6.0f));
		CHECK(rotation == 0.0f);
		CHECK(scale == glm::vec2(0.0f, 0.0f));
	}
}

TEST_CASE("A sheared transform keeps the direction of its X axis and the length of both", "[math]")
{
	// An uneven scale applied after a rotation: no translation, rotation and scale make
	// this matrix.
	const glm::mat4 sheared = MakeMatrix({ 0.0f, 0.0f, 0.0f }, 0.0f, { 3.0f, 1.0f }) * MakeMatrix({ 0.0f, 0.0f, 0.0f }, glm::quarter_pi<float>(), { 1.0f, 1.0f });

	glm::vec3 translation = { 0.0f, 0.0f, 0.0f };
	float rotation = 0.0f;
	glm::vec2 scale = { 0.0f, 0.0f };
	Math::DecomposeTransform(sheared, translation, rotation, scale);

	const glm::vec2 xAxis(sheared[0]);
	const glm::vec2 yAxis(sheared[1]);
	CHECK(rotation == Approx(std::atan2(xAxis.y, xAxis.x)));
	CHECK(scale.x == Approx(glm::length(xAxis)));
	CHECK(scale.y == Approx(glm::length(yAxis)));
}

TEST_CASE("Transforms are undone by their inverse", "[math]")
{
	const glm::mat4 transforms[] = {
		MakeMatrix({ 0.0f, 0.0f, 0.0f }, 0.0f, { 1.0f, 1.0f }),
		MakeMatrix({ 10.0f, -20.0f, 5.0f }, 0.0f, { 1.0f, 1.0f }),
		MakeMatrix({ 10.0f, -20.0f, 5.0f }, 1.1f, { 2.0f, 0.25f }),
		MakeMatrix({ -3.0f, 7.0f, -1.5f }, -2.9f, { -4.0f, 3.0f }),
		MakeMatrix({ 1.0f, 1.0f, 0.0f }, 0.0f, { 3.0f, 1.0f }) * MakeMatrix({ 2.0f, 0.0f, 1.0f }, 0.6f, { 1.0f, 1.0f })
	};

	for (const glm::mat4& transform : transforms)
	{
		glm::mat4 inverse(0.0f);
		REQUIRE(Math::InverseTransform(transform, inverse));

		CHECK_MATRIX(inverse * transform, glm::mat4(1.0f));
		CHECK_MATRIX(transform * inverse, glm::mat4(1.0f));
	}
}

TEST_CASE("The inverse of a transform moves Z back exactly", "[math]")
{
	// Z decides what is drawn in front where everything else is equal. A depth that came
	// back from a detour through another space a hair off would change that order.
	const glm::mat4 transform = MakeMatrix({ 0.1f, 0.7f, 0.3f }, 0.9f, { 1.7f, 0.3f });

	glm::mat4 inverse(0.0f);
	REQUIRE(Math::InverseTransform(transform, inverse));

	CHECK(inverse[3].z == -0.3f);
	CHECK(inverse[0].z == 0.0f);
	CHECK(inverse[1].z == 0.0f);
	CHECK(inverse[2] == glm::vec4(0.0f, 0.0f, 1.0f, 0.0f));
	CHECK(inverse[3].w == 1.0f);

	const glm::mat4 elsewhere = MakeMatrix({ 5.0f, 6.0f, 0.3f }, 0.2f, { 1.0f, 1.0f });
	CHECK((inverse * elsewhere)[3].z == 0.0f);
}

TEST_CASE("Transforms that flatten space have no inverse", "[math]")
{
	const glm::mat4 untouched = glm::mat4(42.0f);
	glm::mat4 inverse = untouched;

	SECTION("a scale of zero")
	{
		CHECK_FALSE(Math::InverseTransform(MakeMatrix({ 1.0f, 2.0f, 3.0f }, 0.5f, { 0.0f, 2.0f }), inverse));
		CHECK_FALSE(Math::InverseTransform(MakeMatrix({ 1.0f, 2.0f, 3.0f }, 0.5f, { 2.0f, 0.0f }), inverse));
		CHECK_FALSE(Math::InverseTransform(MakeMatrix({ 1.0f, 2.0f, 3.0f }, 0.5f, { 0.0f, 0.0f }), inverse));
	}

	SECTION("a scale too small to be undone")
	{
		// The scale that would undo it is beyond what a float holds.
		CHECK_FALSE(Math::InverseTransform(MakeMatrix({ 0.0f, 0.0f, 0.0f }, 0.0f, { 1e-30f, 1e-30f }), inverse));
		CHECK_FALSE(Math::InverseTransform(MakeMatrix({ 1e30f, 0.0f, 0.0f }, 0.0f, { 1e-15f, 1e-15f }), inverse));
	}

	SECTION("numbers that are none")
	{
		const float notANumber = std::numeric_limits<float>::quiet_NaN();
		const float infinity = std::numeric_limits<float>::infinity();

		CHECK_FALSE(Math::InverseTransform(MakeMatrix({ 0.0f, 0.0f, 0.0f }, 0.0f, { notANumber, 1.0f }), inverse));
		CHECK_FALSE(Math::InverseTransform(MakeMatrix({ 0.0f, 0.0f, 0.0f }, 0.0f, { infinity, 1.0f }), inverse));
		CHECK_FALSE(Math::InverseTransform(MakeMatrix({ notANumber, 0.0f, 0.0f }, 0.0f, { 1.0f, 1.0f }), inverse));
	}

	CHECK(inverse == untouched);
}

TEST_CASE("Small scales are undone as long as a float can hold the result", "[math]")
{
	glm::mat4 inverse(0.0f);
	REQUIRE(Math::InverseTransform(MakeMatrix({ 0.0f, 0.0f, 0.0f }, 0.0f, { 1e-15f, 1e-15f }), inverse));

	CHECK(inverse[0].x == Approx(1e15f));
	CHECK(inverse[1].y == Approx(1e15f));
}
