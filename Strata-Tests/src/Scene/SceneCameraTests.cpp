#include "TestUtils.h"

#include <Strata/Scene/SceneCamera.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <glm/gtc/matrix_transform.hpp>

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
	CHECK(camera.GetViewportSize() == glm::uvec2(1280, 720));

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
	CHECK(camera.GetViewportSize() == glm::uvec2(300, 100));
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

		CHECK(camera.GetViewportSize() == glm::uvec2(100, 400));
		CHECK(camera.GetAspectRatio() == Approx(0.25f));
		CHECK(camera.GetProjection() == projection);
	}
}

TEST_CASE("A scene camera finds the points of the world that it shows in its viewport", "[scene][camera]")
{
	// Ten units high in 100 pixels: a tenth of a unit to a pixel, and 20 units across 200.
	SceneCamera camera;
	camera.SetViewportSize(200, 100);

	// At (3, -2), turned a quarter to the left, so that the right of the view is up in the
	// world and its top is to the left. Its scale and its Z make no difference.
	const glm::mat4 transform = glm::translate(glm::mat4(1.0f), { 3.0f, -2.0f, 5.0f })
		* glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), { 0.0f, 0.0f, 1.0f })
		* glm::scale(glm::mat4(1.0f), { 4.0f, 0.5f, 1.0f });

	struct Pair
	{
		glm::vec2 Pixel;
		glm::vec2 World;
	};
	const Pair pairs[] = {
		{ { 100.0f, 50.0f }, { 3.0f, -2.0f } },     // the middle of the view is where the camera is
		{ { 150.0f, 50.0f }, { 3.0f, 3.0f } },      // 50 pixels to the right are five units up
		{ { 100.0f, 0.0f }, { -2.0f, -2.0f } },     // the top of the view, five units to the left
		{ { 0.0f, 0.0f }, { -2.0f, -12.0f } },      // its top-left corner
		{ { 200.0f, 100.0f }, { 8.0f, 8.0f } },     // its bottom-right corner
		{ { 100.0f, 150.0f }, { 13.0f, -2.0f } },   // below the view, as far outside of it
		{ { 112.5f, 47.5f }, { 2.75f, -0.75f } },   // between pixels
	};

	for (const Pair& pair : pairs)
	{
		INFO("Pixel (" << pair.Pixel.x << ", " << pair.Pixel.y << "), world (" << pair.World.x << ", " << pair.World.y << ")");

		const glm::vec2 world = camera.ViewportToWorld(transform, pair.Pixel);
		CHECK(world.x == Approx(pair.World.x).margin(1e-4));
		CHECK(world.y == Approx(pair.World.y).margin(1e-4));

		const glm::vec2 pixel = camera.WorldToViewport(transform, pair.World);
		CHECK(pixel.x == Approx(pair.Pixel.x).margin(1e-3));
		CHECK(pixel.y == Approx(pair.Pixel.y).margin(1e-3));
	}

	SECTION("through what it was last fitted to and the height it shows")
	{
		// Twice the pixels for the same view: a pixel is half as large.
		camera.SetViewportSize(400, 200);
		const glm::vec2 right = camera.ViewportToWorld(transform, { 300.0f, 100.0f });
		CHECK(right.x == Approx(3.0f).margin(1e-4));
		CHECK(right.y == Approx(3.0f).margin(1e-4));

		// Twice the height in the same pixels: a pixel is twice as large.
		camera.SetViewportSize(200, 100);
		camera.SetOrthographicSize(20.0f);
		const glm::vec2 higher = camera.ViewportToWorld(transform, { 150.0f, 50.0f });
		CHECK(higher.x == Approx(3.0f).margin(1e-4));
		CHECK(higher.y == Approx(8.0f).margin(1e-4));
		const glm::vec2 pixel = camera.WorldToViewport(transform, { 3.0f, 8.0f });
		CHECK(pixel.x == Approx(150.0f).margin(1e-3));
		CHECK(pixel.y == Approx(50.0f).margin(1e-3));
	}

	SECTION("far from the origin of the world")
	{
		// 100000 units out, where floats are a 128th of a unit apart, a point is found to
		// within one of those steps, and the pixel of a point as exactly as near the origin.
		const glm::mat4 distant = glm::translate(glm::mat4(1.0f), { 100000.0f, -50000.0f, 0.0f })
			* glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), { 0.0f, 0.0f, 1.0f });
		const glm::vec2 world = camera.ViewportToWorld(distant, { 150.0f, 25.0f });
		CHECK(world.x == Approx(99997.5f).margin(1.0f / 128.0f));
		CHECK(world.y == Approx(-49995.0f).margin(1.0f / 128.0f));
		const glm::vec2 pixel = camera.WorldToViewport(distant, { 99997.5f, -49995.0f });
		CHECK(pixel.x == Approx(150.0f).margin(1e-3));
		CHECK(pixel.y == Approx(25.0f).margin(1e-3));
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
