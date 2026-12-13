#include "TestUtils.h"

#include <Strata/Scene/SceneCamera.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <limits>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Approx;

namespace {

	// Where a point in front of the camera ends up: -1 to 1 across the view, 0 to 1 from
	// the near clip distance to the far one.
	glm::vec3 Project(const SceneCamera& camera, const glm::vec3& point)
	{
		const glm::vec4 projected = camera.GetProjection() * glm::vec4(point, 1.0f);
		return glm::vec3(projected) / projected.w;
	}

}

TEST_CASE("A scene camera shows ten units in height until it is told otherwise", "[scene][camera]")
{
	const SceneCamera camera;

	CHECK(camera.GetOrthographicSize() == 10.0f);
	CHECK(camera.GetNearClip() == -1000.0f);
	CHECK(camera.GetFarClip() == 1000.0f);
	CHECK(camera.GetAspectRatio() == Approx(16.0f / 9.0f));

	// The top right corner of the view.
	const glm::vec3 corner = Project(camera, { 5.0f * 16.0f / 9.0f, 5.0f, 0.0f });
	CHECK(corner.x == Approx(1.0f));
	CHECK(corner.y == Approx(1.0f));

	const glm::vec3 center = Project(camera, { 0.0f, 0.0f, 0.0f });
	CHECK(center.x == Approx(0.0f).margin(1e-6));
	CHECK(center.y == Approx(0.0f).margin(1e-6));
	CHECK(center.z == Approx(0.5f));
}

TEST_CASE("A scene camera is as wide as the shape of its viewport makes it", "[scene][camera]")
{
	SceneCamera camera;
	camera.SetOrthographicSize(4.0f);

	camera.SetViewportSize(300, 100);
	CHECK(camera.GetAspectRatio() == Approx(3.0f));
	CHECK(Project(camera, { 6.0f, 2.0f, 0.0f }).x == Approx(1.0f));
	CHECK(Project(camera, { 6.0f, 2.0f, 0.0f }).y == Approx(1.0f));

	camera.SetViewportSize(100, 400);
	CHECK(camera.GetAspectRatio() == Approx(0.25f));
	CHECK(Project(camera, { 0.5f, 2.0f, 0.0f }).x == Approx(1.0f));
	CHECK(Project(camera, { 0.5f, 2.0f, 0.0f }).y == Approx(1.0f));

	SECTION("a viewport without area changes nothing")
	{
		const glm::mat4 projection = camera.GetProjection();

		camera.SetViewportSize(0, 100);
		camera.SetViewportSize(100, 0);
		camera.SetViewportSize(0, 0);

		CHECK(camera.GetAspectRatio() == Approx(0.25f));
		CHECK(camera.GetProjection() == projection);
	}
}

TEST_CASE("A scene camera shows what lies between its clip distances", "[scene][camera]")
{
	SceneCamera camera;
	camera.SetClip(2.0f, 6.0f);

	CHECK(camera.GetNearClip() == 2.0f);
	CHECK(camera.GetFarClip() == 6.0f);

	// The camera looks down the Z axis: what is two units in front of it has a Z of -2.
	CHECK(Project(camera, { 0.0f, 0.0f, -2.0f }).z == Approx(0.0f).margin(1e-6));
	CHECK(Project(camera, { 0.0f, 0.0f, -4.0f }).z == Approx(0.5f));
	CHECK(Project(camera, { 0.0f, 0.0f, -6.0f }).z == Approx(1.0f));

	// Outside of 0 to 1 is outside of the view.
	CHECK(Project(camera, { 0.0f, 0.0f, -1.0f }).z < 0.0f);
	CHECK(Project(camera, { 0.0f, 0.0f, -7.0f }).z > 1.0f);
	CHECK(Project(camera, { 0.0f, 0.0f, 3.0f }).z < 0.0f);
}

TEST_CASE("A scene camera takes its size and clip distances in one go", "[scene][camera]")
{
	SceneCamera camera;
	camera.SetViewportSize(100, 100);
	camera.SetOrthographic(64.0f, -1.0f, 1.0f);

	CHECK(camera.GetOrthographicSize() == 64.0f);
	CHECK(camera.GetNearClip() == -1.0f);
	CHECK(camera.GetFarClip() == 1.0f);

	CHECK(Project(camera, { 32.0f, -32.0f, 0.0f }).x == Approx(1.0f));
	CHECK(Project(camera, { 32.0f, -32.0f, 0.0f }).y == Approx(-1.0f));
}

TEST_CASE("A scene camera refuses a view that shows nothing", "[scene][camera]")
{
	const float notANumber = std::numeric_limits<float>::quiet_NaN();
	const float infinity = std::numeric_limits<float>::infinity();

	SceneCamera camera;
	camera.SetOrthographic(8.0f, -5.0f, 5.0f);
	const glm::mat4 projection = camera.GetProjection();

	CHECK_THROWS_AS(camera.SetOrthographicSize(0.0f), AssertionException);
	CHECK_THROWS_AS(camera.SetOrthographicSize(-3.0f), AssertionException);
	CHECK_THROWS_AS(camera.SetOrthographicSize(notANumber), AssertionException);
	CHECK_THROWS_AS(camera.SetOrthographicSize(infinity), AssertionException);

	CHECK_THROWS_AS(camera.SetClip(1.0f, 1.0f), AssertionException);
	CHECK_THROWS_AS(camera.SetClip(2.0f, 1.0f), AssertionException);
	CHECK_THROWS_AS(camera.SetClip(notANumber, 1.0f), AssertionException);
	CHECK_THROWS_AS(camera.SetClip(0.0f, infinity), AssertionException);
	CHECK_THROWS_AS(camera.SetClip(-infinity, 0.0f), AssertionException);

	CHECK_THROWS_AS(camera.SetOrthographic(0.0f, -1.0f, 1.0f), AssertionException);
	CHECK_THROWS_AS(camera.SetOrthographic(1.0f, 1.0f, -1.0f), AssertionException);

	// Not even the part of a refused call that could be used has been.
	CHECK(camera.GetOrthographicSize() == 8.0f);
	CHECK(camera.GetNearClip() == -5.0f);
	CHECK(camera.GetFarClip() == 5.0f);
	CHECK(camera.GetProjection() == projection);
}

TEST_CASE("Scene cameras are equal when their settings are", "[scene][camera]")
{
	SceneCamera camera;
	SceneCamera other;
	CHECK(camera == other);

	// The shape of the target they were fitted to is not a setting.
	other.SetViewportSize(100, 400);
	CHECK(camera == other);

	other.SetOrthographicSize(4.0f);
	CHECK_FALSE(camera == other);
	camera.SetOrthographicSize(4.0f);
	CHECK(camera == other);

	other.SetClip(-5.0f, 5.0f);
	CHECK_FALSE(camera == other);
	camera.SetClip(-5.0f, 5.0f);
	CHECK(camera == other);

	camera.SetClip(-5.0f, 6.0f);
	CHECK_FALSE(camera == other);
}
