#include "GraphicsTestUtils.h"

#include <Strata/Renderer/Renderer.h>
#include <Strata/Renderer/Renderer2D.h>

#include <catch2/catch_test_macros.hpp>

#include <glm/gtc/matrix_transform.hpp>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	const glm::vec4 c_Red = { 1.0f, 0.0f, 0.0f, 1.0f };
	const glm::vec4 c_Green = { 0.0f, 1.0f, 0.0f, 1.0f };
	const glm::vec4 c_Blue = { 0.0f, 0.0f, 1.0f, 1.0f };
	const glm::vec4 c_White = { 1.0f, 1.0f, 1.0f, 1.0f };

	// 2x2 texture: red and green on the top row, blue and white on the bottom row.
	Ref<Texture2D> CreateQuadrantTexture()
	{
		const uint8_t pixels[] = {
			255, 0, 0, 255,     0, 255, 0, 255,
			0, 0, 255, 255,     255, 255, 255, 255
		};

		TextureSpecification specification;
		specification.Width = 2;
		specification.Height = 2;
		specification.Filter = TextureFilter::Nearest;
		specification.DebugName = "Quadrants";
		return Texture2D::Create(specification, pixels);
	}

	Ref<Texture2D> CreateSolidTexture(const glm::u8vec4& color, const std::string& name)
	{
		TextureSpecification specification;
		specification.Filter = TextureFilter::Nearest;
		specification.DebugName = name;
		const uint8_t pixels[] = { color.r, color.g, color.b, color.a };
		return Texture2D::Create(specification, pixels);
	}

}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D draws quads in a Y-up world", "[renderer][renderer2d]")
{
	TestCanvas canvas;

	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawQuad(glm::vec2(16.0f, 16.0f), { 16.0f, 16.0f }, c_Red);    // upper right
	Renderer2D::DrawQuad(glm::vec2(-16.0f, -16.0f), { 16.0f, 16.0f }, c_Green); // lower left
	Renderer2D::DrawQuad(glm::vec3(-16.0f, 16.0f, 0.0f), { 8.0f, 24.0f }, c_Blue); // upper left, tall
	Renderer2D::EndScene();

	const Image image = canvas.Capture("Renderer2D-Quads");

	CHECK_PIXEL(image, 16.0f, 16.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, -16.0f, -16.0f, 0, 255, 0, 255);
	CHECK_PIXEL(image, -16.0f, 16.0f, 0, 0, 255, 255);
	CHECK_PIXEL(image, 16.0f, -16.0f, 0, 0, 0, 255);

	// Edges are exact: the red quad covers world [8, 24) on both axes.
	CHECK_PIXEL(image, 8.5f, 8.5f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 23.5f, 23.5f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 7.5f, 16.0f, 0, 0, 0, 255);
	CHECK_PIXEL(image, 24.5f, 16.0f, 0, 0, 0, 255);

	// The blue quad is 8 wide and 24 tall.
	CHECK_PIXEL(image, -16.0f, 27.5f, 0, 0, 255, 255);
	CHECK_PIXEL(image, -16.0f, 4.5f, 0, 0, 255, 255);
	CHECK_PIXEL(image, -20.5f, 16.0f, 0, 0, 0, 255);
	CHECK_PIXEL(image, -11.5f, 16.0f, 0, 0, 0, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D rotates quads counter-clockwise", "[renderer][renderer2d]")
{
	TestCanvas canvas;

	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	// A 40x8 bar rotated by 90 degrees becomes 8 wide and 40 tall.
	Renderer2D::DrawRotatedQuad({ 0.0f, 0.0f, 0.0f }, { 40.0f, 8.0f }, glm::radians(90.0f), c_Red);
	Renderer2D::EndScene();

	const Image image = canvas.Capture("Renderer2D-Rotation");
	CHECK_PIXEL(image, 0.0f, 18.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 0.0f, -18.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 18.0f, 0.0f, 0, 0, 0, 255);
	CHECK_PIXEL(image, -18.0f, 0.0f, 0, 0, 0, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D sorts by layer, order, depth and submission", "[renderer][renderer2d]")
{
	TestCanvas canvas;
	const glm::vec2 size = { 16.0f, 16.0f };

	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());

	// Submission order: the later quad wins when everything else is equal.
	Renderer2D::DrawQuad(glm::vec2(-20.0f, 20.0f), size, c_Red);
	Renderer2D::DrawQuad(glm::vec2(-20.0f, 20.0f), size, c_Green);

	// Depth: higher Z is closer to the camera, regardless of submission order.
	Renderer2D::DrawQuad(glm::vec3(20.0f, 20.0f, 0.5f), size, c_Red);
	Renderer2D::DrawQuad(glm::vec3(20.0f, 20.0f, -0.5f), size, c_Green);

	// Order within a layer beats depth.
	Renderer2D::SetSorting(0, 5);
	Renderer2D::DrawQuad(glm::vec3(-20.0f, -20.0f, -10.0f), size, c_Red);
	Renderer2D::SetSorting(0, 1);
	Renderer2D::DrawQuad(glm::vec3(-20.0f, -20.0f, 10.0f), size, c_Green);

	// The layer beats the order within a layer.
	Renderer2D::SetSorting(2, -100);
	Renderer2D::DrawQuad(glm::vec2(20.0f, -20.0f), size, c_Red);
	Renderer2D::SetSorting(1, 100);
	Renderer2D::DrawQuad(glm::vec2(20.0f, -20.0f), size, c_Green);

	// Negative layers are drawn below layer 0.
	Renderer2D::SetSorting(0, 0);
	Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), size, c_Blue);
	Renderer2D::SetSorting(-1, 0);
	Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), size, c_White);

	Renderer2D::EndScene();

	const Image image = canvas.Capture("Renderer2D-Sorting");
	CHECK_PIXEL(image, -20.0f, 20.0f, 0, 255, 0, 255);
	CHECK_PIXEL(image, 20.0f, 20.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, -20.0f, -20.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 20.0f, -20.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 0.0f, 0.0f, 0, 0, 255, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D resets sorting for every scene", "[renderer][renderer2d]")
{
	TestCanvas canvas;

	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::SetSorting(10, 10);
	Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), { 16.0f, 16.0f }, c_Red);
	Renderer2D::EndScene();

	// If the sorting state leaked, the first quad of this scene would end up on top.
	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), { 16.0f, 16.0f }, c_Green);
	Renderer2D::SetSorting(0, 1);
	Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), { 16.0f, 16.0f }, c_Blue);
	Renderer2D::EndScene();

	const Image image = canvas.Capture("Renderer2D-SortingReset");
	CHECK_PIXEL(image, 0.0f, 0.0f, 0, 0, 255, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D blends with straight-alpha colors", "[renderer][renderer2d]")
{
	TestCanvas canvas;

	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), { 32.0f, 32.0f }, c_Red);
	Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), { 16.0f, 16.0f }, { 1.0f, 1.0f, 1.0f, 0.5f });
	// Fully transparent quads leave no trace.
	Renderer2D::DrawQuad(glm::vec2(12.0f, 12.0f), { 4.0f, 4.0f }, { 0.0f, 1.0f, 0.0f, 0.0f });
	Renderer2D::EndScene();

	const Image image = canvas.Capture("Renderer2D-Blending");
	CHECK_PIXEL(image, 0.0f, 0.0f, 255, 128, 128, 255);
	CHECK_PIXEL(image, 12.0f, 12.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 0.0f, 28.0f, 0, 0, 0, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D accumulates coverage in the alpha channel", "[renderer][renderer2d]")
{
	TestCanvas canvas;
	canvas.Clear({ 0.0f, 0.0f, 0.0f, 0.0f });

	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawQuad(glm::vec2(-16.0f, 0.0f), { 16.0f, 16.0f }, c_Red);
	Renderer2D::DrawQuad(glm::vec2(16.0f, 0.0f), { 16.0f, 16.0f }, { 0.0f, 0.0f, 1.0f, 0.5f });
	Renderer2D::EndScene();

	const Image image = canvas.Capture("Renderer2D-Alpha");
	CHECK_PIXEL(image, -16.0f, 0.0f, 255, 0, 0, 255);
	// Premultiplied: half-transparent blue is stored as (0, 0, 0.5, 0.5).
	CHECK_PIXEL(image, 16.0f, 0.0f, 0, 0, 128, 128);
	CHECK_PIXEL(image, 0.0f, 0.0f, 0, 0, 0, 0);
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D draws sprites the right way up", "[renderer][renderer2d]")
{
	TestCanvas canvas;
	const Ref<Texture2D> texture = CreateQuadrantTexture();
	REQUIRE(texture);

	SpriteParams sprite;
	sprite.Texture = texture;

	SECTION("unmodified")
	{
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 32.0f, 32.0f }), sprite);
		Renderer2D::EndScene();

		const Image image = canvas.Capture("Renderer2D-Sprite");
		CHECK_PIXEL(image, -8.0f, 8.0f, 255, 0, 0, 255);      // top left
		CHECK_PIXEL(image, 8.0f, 8.0f, 0, 255, 0, 255);       // top right
		CHECK_PIXEL(image, -8.0f, -8.0f, 0, 0, 255, 255);     // bottom left
		CHECK_PIXEL(image, 8.0f, -8.0f, 255, 255, 255, 255);  // bottom right
		CHECK_PIXEL(image, 24.0f, 24.0f, 0, 0, 0, 255);
	}

	SECTION("flipped horizontally")
	{
		sprite.FlipX = true;

		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 32.0f, 32.0f }), sprite);
		Renderer2D::EndScene();

		const Image image = canvas.Capture("Renderer2D-SpriteFlipX");
		CHECK_PIXEL(image, -8.0f, 8.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, 8.0f, 8.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, -8.0f, -8.0f, 255, 255, 255, 255);
		CHECK_PIXEL(image, 8.0f, -8.0f, 0, 0, 255, 255);
	}

	SECTION("flipped vertically")
	{
		sprite.FlipY = true;

		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 32.0f, 32.0f }), sprite);
		Renderer2D::EndScene();

		const Image image = canvas.Capture("Renderer2D-SpriteFlipY");
		CHECK_PIXEL(image, -8.0f, 8.0f, 0, 0, 255, 255);
		CHECK_PIXEL(image, 8.0f, 8.0f, 255, 255, 255, 255);
		CHECK_PIXEL(image, -8.0f, -8.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 8.0f, -8.0f, 0, 255, 0, 255);
	}

	SECTION("rotated by 90 degrees")
	{
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 32.0f, 32.0f }, 90.0f), sprite);
		Renderer2D::EndScene();

		// Counter-clockwise: the top-left texel moves to the bottom left.
		const Image image = canvas.Capture("Renderer2D-SpriteRotated");
		CHECK_PIXEL(image, -8.0f, -8.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, -8.0f, 8.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, 8.0f, -8.0f, 0, 0, 255, 255);
		CHECK_PIXEL(image, 8.0f, 8.0f, 255, 255, 255, 255);
	}

	SECTION("sub-rectangle of the texture")
	{
		// Only the top-right texel (green).
		sprite.UVMin = { 0.5f, 0.0f };
		sprite.UVMax = { 1.0f, 0.5f };

		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 32.0f, 32.0f }), sprite);
		Renderer2D::EndScene();

		const Image image = canvas.Capture("Renderer2D-SpriteRegion");
		CHECK_PIXEL(image, -12.0f, 12.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, 12.0f, 12.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, -12.0f, -12.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, 12.0f, -12.0f, 0, 255, 0, 255);
	}

	SECTION("tinted")
	{
		sprite.Color = { 1.0f, 0.5f, 0.0f, 1.0f };

		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 32.0f, 32.0f }), sprite);
		Renderer2D::EndScene();

		const Image image = canvas.Capture("Renderer2D-SpriteTint");
		CHECK_PIXEL(image, -8.0f, 8.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 8.0f, -8.0f, 255, 128, 0, 255);
		CHECK_PIXEL(image, 8.0f, 8.0f, 0, 128, 0, 255);
	}

	SECTION("tiled")
	{
		texture->SetSampling(TextureFilter::Nearest, TextureWrap::Repeat);
		sprite.Tiling = { 2.0f, 2.0f };

		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 32.0f, 32.0f }), sprite);
		Renderer2D::EndScene();

		// The 2x2 pattern repeats twice in each direction: every 16x16 block is one copy.
		const Image image = canvas.Capture("Renderer2D-SpriteTiled");
		CHECK_PIXEL(image, -12.0f, 12.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, -4.0f, 12.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, 4.0f, 12.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 12.0f, 12.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, -12.0f, -12.0f, 0, 0, 255, 255);
		CHECK_PIXEL(image, 12.0f, -4.0f, 0, 255, 0, 255);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D premultiplies sprite textures", "[renderer][renderer2d]")
{
	TestCanvas canvas;
	canvas.Clear({ 0.0f, 0.0f, 1.0f, 1.0f });

	// A straight-alpha image as it would come out of a PNG: half-transparent red.
	Image source(1, 1);
	source.SetPixel(0, 0, { 255, 0, 0, 128 });

	TextureSpecification specification;
	specification.Filter = TextureFilter::Nearest;
	const Ref<Texture2D> texture = Texture2D::Create(source, specification);
	REQUIRE(texture);

	SpriteParams sprite;
	sprite.Texture = texture;

	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 32.0f, 32.0f }), sprite);
	Renderer2D::EndScene();

	// Half red over blue.
	const Image image = canvas.Capture("Renderer2D-Premultiplied");
	CHECK_PIXEL(image, 0.0f, 0.0f, 128, 0, 127, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D draws circles", "[renderer][renderer2d]")
{
	TestCanvas canvas;

	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	// A filled disc of radius 12 and a ring of radius 12 whose band is a quarter of the radius.
	Renderer2D::DrawCircle(MakeTransform({ -16.0f, 0.0f, 0.0f }, { 24.0f, 24.0f }), c_Red);
	Renderer2D::DrawCircle(MakeTransform({ 16.0f, 0.0f, 0.0f }, { 24.0f, 24.0f }), c_Green, 0.25f);
	Renderer2D::EndScene();

	const Image image = canvas.Capture("Renderer2D-Circles");

	// Disc: filled in the middle, empty in the corners of its bounding square.
	CHECK_PIXEL(image, -16.0f, 0.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, -16.0f, 10.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, -26.5f, 10.5f, 0, 0, 0, 255);
	CHECK_PIXEL(image, -5.5f, -10.5f, 0, 0, 0, 255);

	// Ring: hollow in the middle, solid inside the band (radius 9 to 12).
	CHECK_PIXEL(image, 16.0f, 0.0f, 0, 0, 0, 255);
	CHECK_PIXEL(image, 16.0f, 6.0f, 0, 0, 0, 255);
	CHECK_PIXEL(image, 16.0f, 10.5f, 0, 255, 0, 255);
	CHECK_PIXEL(image, 5.5f, 0.0f, 0, 255, 0, 255);
	CHECK_PIXEL(image, 26.5f, 10.5f, 0, 0, 0, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D draws circles of any thickness and fade", "[renderer][renderer2d]")
{
	TestCanvas canvas;

	// Discs and rings of radius 12, one in each quarter of the canvas.
	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawCircle(MakeTransform({ -16.0f, 16.0f, 0.0f }, { 24.0f, 24.0f }), c_Red, 5.0f);
	Renderer2D::DrawCircle(MakeTransform({ 16.0f, 16.0f, 0.0f }, { 24.0f, 24.0f }), c_Green, 0.0f);
	Renderer2D::DrawCircle(MakeTransform({ -16.0f, -16.0f, 0.0f }, { 24.0f, 24.0f }), c_Blue, -1.0f, 0.5f);
	Renderer2D::DrawCircle(MakeTransform({ 16.0f, -16.0f, 0.0f }, { 24.0f, 24.0f }), c_White, 1.0f, -1.0f);
	Renderer2D::EndScene();

	const Image image = canvas.Capture("Renderer2D-CircleRanges");

	// More than the whole radius is a disc.
	CHECK_PIXEL(image, -16.0f, 16.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, -16.0f, 26.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, -26.5f, 26.5f, 0, 0, 0, 255);

	// A ring without width is nothing, not even a trace of its edge, however soft: the
	// quarters of the green and the blue one are as they were.
	const uint32_t half = canvas.GetSize() / 2;
	uint64_t traces = 0;
	for (uint32_t y = 0; y < canvas.GetSize(); y++)
	{
		for (uint32_t x = 0; x < canvas.GetSize(); x++)
		{
			if ((x >= half) != (y >= half) && image.GetPixel(x, y) != glm::u8vec4(0, 0, 0, 255))
				traces++;
		}
	}
	CHECK(traces == 0);

	// Less than no fade is a hard edge: the disc reaches as far as with the least fade.
	CHECK_PIXEL(image, 16.0f, -16.0f, 255, 255, 255, 255);
	CHECK_PIXEL(image, 16.0f, -5.0f, 255, 255, 255, 255);
	CHECK_PIXEL(image, 26.5f, -26.5f, 0, 0, 0, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D draws lines and rectangle outlines", "[renderer][renderer2d]")
{
	TestCanvas canvas;

	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	// A horizontal and a vertical line, 2 units thick.
	Renderer2D::DrawLine({ -28.0f, 24.0f, 0.0f }, { 28.0f, 24.0f, 0.0f }, c_Red, 2.0f);
	Renderer2D::DrawLine({ -24.0f, -28.0f, 0.0f }, { -24.0f, 12.0f, 0.0f }, c_Green, 2.0f);
	// Degenerate lines are ignored.
	Renderer2D::DrawLine({ 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, c_White, 2.0f);
	Renderer2D::DrawLine({ -28.0f, 0.0f, 0.0f }, { 28.0f, 0.0f, 0.0f }, c_White, 0.0f);

	// A 24x16 outline, 2 units thick, drawn translucent: overlapping corners would show.
	Renderer2D::DrawRect({ 8.0f, -8.0f, 0.0f }, { 24.0f, 16.0f }, { 0.0f, 0.0f, 1.0f, 0.5f }, 2.0f);
	Renderer2D::EndScene();

	const Image image = canvas.Capture("Renderer2D-Lines");

	CHECK_PIXEL(image, 0.0f, 24.5f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 0.0f, 23.5f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 0.0f, 26.5f, 0, 0, 0, 255);
	CHECK_PIXEL(image, 0.0f, 21.5f, 0, 0, 0, 255);
	CHECK_PIXEL(image, -29.5f, 24.5f, 0, 0, 0, 255);

	CHECK_PIXEL(image, -24.5f, 0.0f, 0, 255, 0, 255);
	CHECK_PIXEL(image, -23.5f, -20.0f, 0, 255, 0, 255);
	CHECK_PIXEL(image, -21.5f, 0.0f, 0, 0, 0, 255);
	CHECK_PIXEL(image, -24.5f, 13.5f, 0, 0, 0, 255);

	// The outline spans x [-4, 20], y [-16, 0] and lies inside those bounds.
	CHECK_PIXEL(image, 8.0f, -0.5f, 0, 0, 128, 255);    // top edge
	CHECK_PIXEL(image, 8.0f, -15.5f, 0, 0, 128, 255);   // bottom edge
	CHECK_PIXEL(image, -3.5f, -8.0f, 0, 0, 128, 255);   // left edge
	CHECK_PIXEL(image, 19.5f, -8.0f, 0, 0, 128, 255);   // right edge
	CHECK_PIXEL(image, -3.5f, -0.5f, 0, 0, 128, 255);   // corner: blended exactly once
	CHECK_PIXEL(image, 19.5f, -15.5f, 0, 0, 128, 255);  // corner: blended exactly once
	CHECK_PIXEL(image, 8.0f, -8.0f, 0, 0, 0, 255);      // hollow inside
	CHECK_PIXEL(image, 8.0f, 0.5f, 0, 0, 0, 255);       // nothing outside
	CHECK_PIXEL(image, 20.5f, -8.0f, 0, 0, 0, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D keeps scenes drawn in the same frame apart", "[renderer][renderer2d]")
{
	TestCanvas canvas;
	TestCanvas other;

	// Three scenes recorded back to back share the vertex and constant buffers.
	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawQuad(glm::vec2(-16.0f, 0.0f), { 16.0f, 16.0f }, c_Red);
	Renderer2D::EndScene();

	Renderer2D::BeginScene(other.GetFramebuffer(), glm::scale(other.GetViewProjection(), { 2.0f, 2.0f, 1.0f }));
	Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), { 16.0f, 16.0f }, c_Blue);
	Renderer2D::EndScene();

	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawQuad(glm::vec2(16.0f, 0.0f), { 16.0f, 16.0f }, c_Green);
	Renderer2D::EndScene();

	const Image image = canvas.Capture("Renderer2D-Scenes-A");
	CHECK_PIXEL(image, -16.0f, 0.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 16.0f, 0.0f, 0, 255, 0, 255);
	CHECK_PIXEL(image, 0.0f, 0.0f, 0, 0, 0, 255);

	// The second scene was zoomed in by two: its 16-unit quad covers 32 pixels.
	const Image otherImage = other.Capture("Renderer2D-Scenes-B");
	CHECK_PIXEL(otherImage, 0.0f, 0.0f, 0, 0, 255, 255);
	CHECK_PIXEL(otherImage, 14.5f, -14.5f, 0, 0, 255, 255);
	CHECK_PIXEL(otherImage, 17.5f, 0.0f, 0, 0, 0, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D batches quads that share textures", "[renderer][renderer2d]")
{
	TestCanvas canvas;
	const Ref<Texture2D> textureA = CreateSolidTexture({ 255, 0, 0, 255 }, "A");
	const Ref<Texture2D> textureB = CreateSolidTexture({ 0, 255, 0, 255 }, "B");

	SpriteParams spriteA;
	spriteA.Texture = textureA;
	SpriteParams spriteB;
	spriteB.Texture = textureB;

	Renderer2D::ResetStats();
	CHECK(Renderer2D::GetStats().DrawCalls == 0);
	CHECK(Renderer2D::GetStats().QuadCount == 0);

	SECTION("an empty scene draws nothing")
	{
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::EndScene();

		CHECK(Renderer2D::GetStats().DrawCalls == 0);
		CHECK(Renderer2D::GetStats().QuadCount == 0);
	}

	SECTION("untextured quads, circles and lines share one draw call")
	{
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		for (int i = 0; i < 100; i++)
			Renderer2D::DrawQuad(glm::vec2((float)(i % 10) * 4.0f - 20.0f, (float)(i / 10) * 4.0f - 20.0f), { 2.0f, 2.0f }, c_Red);
		Renderer2D::DrawCircle(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 4.0f, 4.0f }), c_Green);
		Renderer2D::DrawLine({ -4.0f, 0.0f, 0.0f }, { 4.0f, 0.0f, 0.0f }, c_Blue, 1.0f);
		Renderer2D::EndScene();

		const Renderer2D::Statistics stats = Renderer2D::GetStats();
		CHECK(stats.DrawCalls == 1);
		CHECK(stats.QuadCount == 102);
		CHECK(stats.GetTotalVertexCount() == 408);
		CHECK(stats.GetTotalIndexCount() == 612);
	}

	SECTION("interleaved textures break batches unless sorting groups them")
	{
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		for (int i = 0; i < 10; i++)
		{
			Renderer2D::DrawSprite(MakeTransform({ -16.0f, 0.0f, 0.0f }, { 8.0f, 8.0f }), spriteA);
			Renderer2D::DrawSprite(MakeTransform({ 16.0f, 0.0f, 0.0f }, { 8.0f, 8.0f }), spriteB);
		}
		Renderer2D::EndScene();
		CHECK(Renderer2D::GetStats().DrawCalls == 20);

		Renderer2D::ResetStats();
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		for (int i = 0; i < 10; i++)
		{
			Renderer2D::SetSorting(0, 0);
			Renderer2D::DrawSprite(MakeTransform({ -16.0f, 0.0f, 0.0f }, { 8.0f, 8.0f }), spriteA);
			Renderer2D::SetSorting(0, 1);
			Renderer2D::DrawSprite(MakeTransform({ 16.0f, 0.0f, 0.0f }, { 8.0f, 8.0f }), spriteB);
		}
		Renderer2D::EndScene();
		CHECK(Renderer2D::GetStats().DrawCalls == 2);
		CHECK(Renderer2D::GetStats().QuadCount == 20);

		const Image image = canvas.Capture("Renderer2D-Batching");
		CHECK_PIXEL(image, -16.0f, 0.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 16.0f, 0.0f, 0, 255, 0, 255);
	}

	SECTION("statistics accumulate until reset")
	{
		for (int scene = 0; scene < 3; scene++)
		{
			Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
			Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), { 2.0f, 2.0f }, c_Red);
			Renderer2D::EndScene();
		}

		CHECK(Renderer2D::GetStats().DrawCalls == 3);
		CHECK(Renderer2D::GetStats().QuadCount == 3);

		Renderer2D::ResetStats();
		CHECK(Renderer2D::GetStats().QuadCount == 0);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D handles very large scenes", "[renderer][renderer2d]")
{
	TestCanvas canvas;
	Renderer2D::ResetStats();

	// Far more quads than the initial buffer capacity, drawn back to front in reverse
	// submission order so the result depends on the whole buffer being sorted correctly.
	const int count = 20000;
	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	for (int i = 0; i < count; i++)
	{
		const float depth = (float)(count - i);
		const glm::vec4 color = i == 0 ? c_Green : c_Red;
		Renderer2D::DrawQuad(glm::vec3(0.0f, 0.0f, depth), { 16.0f, 16.0f }, color);
	}
	Renderer2D::EndScene();

	CHECK(Renderer2D::GetStats().QuadCount == (uint32_t)count);
	CHECK(Renderer2D::GetStats().DrawCalls == 1);

	// The first submitted quad has the highest depth and must end up on top.
	const Image image = canvas.Capture("Renderer2D-Large");
	CHECK_PIXEL(image, 0.0f, 0.0f, 0, 255, 0, 255);

	// A later, smaller scene still works after the buffers have grown.
	canvas.Clear();
	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), { 16.0f, 16.0f }, c_Blue);
	Renderer2D::EndScene();

	const Image second = canvas.Capture("Renderer2D-Large-After");
	CHECK_PIXEL(second, 0.0f, 0.0f, 0, 0, 255, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D ignores draw calls outside of a scene", "[renderer][renderer2d]")
{
	TestCanvas canvas;
	Renderer2D::ResetStats();

	Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), { 16.0f, 16.0f }, c_Red);
	Renderer2D::DrawCircle(glm::mat4(1.0f), c_Red);
	Renderer2D::DrawLine({ 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 0.0f }, c_Red);
	Renderer2D::DrawString("ignored", Font::GetDefault(), glm::mat4(1.0f));
	Renderer2D::EndScene();

	CHECK(Renderer2D::GetStats().QuadCount == 0);

	// A scene without a target is refused and reported.
	ExpectErrors(1);
	Renderer2D::BeginScene(nullptr, canvas.GetViewProjection());
	Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), { 16.0f, 16.0f }, c_Red);
	Renderer2D::EndScene();
	CHECK(Renderer2D::GetStats().QuadCount == 0);

	const Image image = canvas.Capture("Renderer2D-NoScene");
	CHECK_PIXEL(image, 0.0f, 0.0f, 0, 0, 0, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer2D uses the camera transform", "[renderer][renderer2d]")
{
	TestCanvas canvas;

	// A camera that sees 64 world units vertically, moved 16 units to the right.
	const Camera camera(glm::ortho(-32.0f, 32.0f, -32.0f, 32.0f, -1.0f, 1.0f));
	const glm::mat4 cameraTransform = glm::translate(glm::mat4(1.0f), { 16.0f, 0.0f, 0.0f });

	Renderer2D::BeginScene(canvas.GetFramebuffer(), camera, cameraTransform);
	Renderer2D::DrawQuad(glm::vec2(16.0f, 0.0f), { 8.0f, 8.0f }, c_Red);
	Renderer2D::EndScene();

	// The quad at world x = 16 sits in the middle of the view.
	const Image image = canvas.Capture("Renderer2D-Camera");
	CHECK_PIXEL(image, 0.0f, 0.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 16.0f, 0.0f, 0, 0, 0, 255);
}
