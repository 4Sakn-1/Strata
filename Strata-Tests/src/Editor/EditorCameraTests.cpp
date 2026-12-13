#include "GraphicsTestUtils.h"
#include "MathTestUtils.h"
#include "TestUtils.h"

#include <Editor/EditorCamera.h>

#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneRenderer.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <limits>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Approx;

namespace {

	// A camera over an 80 by 40 viewport that shows 4 units of height around (1, 2): 10
	// pixels to the unit.
	EditorCamera MakeCamera()
	{
		EditorCamera camera;
		camera.SetViewportSize(80, 40);
		camera.SetPosition({ 1.0f, 2.0f });
		camera.SetSize(4.0f);
		return camera;
	}

	void CheckNear(const glm::vec2& actual, const glm::vec2& expected)
	{
		CHECK(actual.x == Approx(expected.x).margin(1e-4));
		CHECK(actual.y == Approx(expected.y).margin(1e-4));
	}

}

TEST_CASE("The editor camera maps the viewport to the world and back", "[editor][camera]")
{
	const EditorCamera camera = MakeCamera();
	CHECK(camera.GetUnitsPerPixel() == Approx(0.1f));

	// The middle of the viewport is the position; Y goes down in the viewport, up in the world.
	CheckNear(camera.ViewportToWorld({ 40.0f, 20.0f }), { 1.0f, 2.0f });
	CheckNear(camera.ViewportToWorld({ 0.0f, 0.0f }), { -3.0f, 4.0f });
	CheckNear(camera.ViewportToWorld({ 80.0f, 40.0f }), { 5.0f, 0.0f });
	CheckNear(camera.WorldToViewport({ -3.0f, 4.0f }), { 0.0f, 0.0f });
	CheckNear(camera.WorldToViewport({ 2.5f, 1.5f }), { 55.0f, 25.0f });

	// The matrix agrees: the corners of the viewport are those of clip space, the top one up.
	const glm::vec4 topLeft = camera.GetViewProjection() * glm::vec4(-3.0f, 4.0f, 0.0f, 1.0f);
	CHECK(topLeft.x == Approx(-1.0f));
	CHECK(topLeft.y == Approx(1.0f));
	const glm::vec4 bottomRight = camera.GetViewProjection() * glm::vec4(5.0f, 0.0f, 0.0f, 1.0f);
	CHECK(bottomRight.x == Approx(1.0f));
	CHECK(bottomRight.y == Approx(-1.0f));
}

TEST_CASE("The editor camera pans with the mouse and zooms where the mouse is", "[editor][camera]")
{
	EditorCamera camera = MakeCamera();

	// Dragging the world right and down by 10 pixels brings what was left of and above the
	// middle into the middle.
	camera.Pan({ 10.0f, 10.0f });
	CheckNear(camera.GetPosition(), { 0.0f, 3.0f });

	// The point under the mouse stays under it, whichever way the zoom goes.
	const glm::vec2 mouse = { 60.0f, 10.0f };
	const glm::vec2 before = camera.ViewportToWorld(mouse);
	camera.Zoom(1.0f, mouse);
	CHECK(camera.GetSize() == Approx(4.0f / EditorCamera::ZoomFactor));
	CheckNear(camera.ViewportToWorld(mouse), before);
	camera.Zoom(-3.0f, mouse);
	CHECK(camera.GetSize() == Approx(4.0f * EditorCamera::ZoomFactor * EditorCamera::ZoomFactor));
	CheckNear(camera.ViewportToWorld(mouse), before);

	// Zooming stops at the limits.
	camera.Zoom(1000.0f, mouse);
	CHECK(camera.GetSize() == EditorCamera::MinSize);
	camera.Zoom(-1000.0f, mouse);
	CHECK(camera.GetSize() == EditorCamera::MaxSize);
}

TEST_CASE("The editor camera frames rectangles of the world", "[editor][camera]")
{
	EditorCamera camera = MakeCamera();

	// Wider than the viewport: the width decides.
	camera.Frame({ 10.0f, 0.0f }, { -6.0f, 2.0f });
	CheckNear(camera.GetPosition(), { 2.0f, 1.0f });
	CHECK(camera.GetSize() == Approx(16.0f / 2.0f * 1.25f));

	// Higher: the height decides.
	camera.Frame({ 0.0f, 0.0f }, { 2.0f, 6.0f });
	CheckNear(camera.GetPosition(), { 1.0f, 3.0f });
	CHECK(camera.GetSize() == Approx(6.0f * 1.25f));

	// A point keeps the size.
	camera.Frame({ 5.0f, 5.0f }, { 5.0f, 5.0f });
	CheckNear(camera.GetPosition(), { 5.0f, 5.0f });
	CHECK(camera.GetSize() == Approx(6.0f * 1.25f));
}

TEST_CASE("The editor camera ignores values it cannot use", "[editor][camera]")
{
	EditorCamera camera = MakeCamera();
	constexpr float c_NaN = std::numeric_limits<float>::quiet_NaN();
	constexpr float c_Infinity = std::numeric_limits<float>::infinity();

	camera.SetViewportSize(0, 100);
	camera.SetViewportSize(100, 0);
	CHECK(camera.GetViewportSize() == glm::uvec2(80, 40));

	camera.SetPosition({ c_NaN, 0.0f });
	camera.SetPosition({ 0.0f, c_Infinity });
	CHECK(camera.GetPosition() == glm::vec2(1.0f, 2.0f));

	camera.SetSize(c_NaN);
	camera.Zoom(c_NaN, { 0.0f, 0.0f });
	CHECK(camera.GetSize() == 4.0f);
	camera.SetSize(-1.0f);
	CHECK(camera.GetSize() == EditorCamera::MinSize);
	camera.SetSize(c_Infinity);
	CHECK(camera.GetSize() == EditorCamera::MinSize);
}

TEST_CASE("Scenes drawn through the editor camera appear where the camera says", "[editor][camera][renderer]")
{
	GraphicsFixture fixture;

	FramebufferSpecification specification;
	specification.Width = 80;
	specification.Height = 40;
	const Ref<Framebuffer> target = Framebuffer::Create(specification);
	REQUIRE(target);

	Scene scene;
	const Entity sprite = scene.CreateEntity("Sprite");
	sprite.GetComponent<TransformComponent>().Translation = { 2.5f, 1.5f, 0.0f };
	sprite.AddComponent<SpriteRendererComponent>().Color = { 1.0f, 0.0f, 0.0f, 1.0f };

	const EditorCamera camera = MakeCamera();
	target->Clear({ 0.0f, 0.0f, 0.0f, 1.0f });
	REQUIRE(SceneRenderer::Render(scene, target, camera.GetViewProjection()));
	const Image image = target->ReadPixels();
	CHECK(image.SavePNG(GetOutputDirectory() / "images" / "EditorCamera-Sprite.png"));

	// The sprite is a unit square around (2.5, 1.5): 10 pixels around (55, 25).
	const glm::vec2 center = camera.WorldToViewport({ 2.5f, 1.5f });
	CHECK(ColorsMatch(image.GetPixel((uint32_t)center.x, (uint32_t)center.y), { 255, 0, 0, 255 }));
	CHECK(ColorsMatch(image.GetPixel(51, 21), { 255, 0, 0, 255 }));
	CHECK(ColorsMatch(image.GetPixel(58, 28), { 255, 0, 0, 255 }));
	CHECK(ColorsMatch(image.GetPixel(48, 25), { 0, 0, 0, 255 }));
	CHECK(ColorsMatch(image.GetPixel(55, 31), { 0, 0, 0, 255 }));
}
