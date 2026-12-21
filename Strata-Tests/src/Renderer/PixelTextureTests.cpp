#include "GraphicsTestUtils.h"

#include <Strata/Asset/AssetRef.h>
#include <Strata/Renderer/GraphicsContext.h>
#include <Strata/Renderer/PixelTexture.h>
#include <Strata/Renderer/Renderer.h>
#include <Strata/Renderer/Renderer2D.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneRenderer.h>
#include <Strata/Scene/SceneSerializer.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	constexpr uint32_t c_Red = PixelTexture::ToPixel(255, 0, 0);
	constexpr uint32_t c_Green = PixelTexture::ToPixel(0, 255, 0);
	constexpr uint32_t c_Blue = PixelTexture::ToPixel(0, 0, 255);
	constexpr uint32_t c_Transparent = 0;
	const glm::vec4 c_CanvasColor = { 0.0f, 0.0f, 1.0f, 1.0f };

	Ref<PixelTexture> CreatePixelTexture(uint32_t width, uint32_t height)
	{
		TextureSpecification specification;
		specification.Width = width;
		specification.Height = height;
		specification.Filter = TextureFilter::Nearest;
		specification.DebugName = "TestPixelTexture";
		Ref<PixelTexture> texture = PixelTexture::Create(specification);
		REQUIRE(texture);
		return texture;
	}

	// Draws @p texture as a sprite that covers @p canvas, which shows the color c_CanvasColor
	// where the texture is transparent.
	void DrawTexture(TestCanvas& canvas, const Ref<Texture2D>& texture)
	{
		canvas.Clear(c_CanvasColor);
		SpriteParams sprite;
		sprite.Texture = texture;
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 64.0f, 64.0f }), sprite);
		Renderer2D::EndScene();
	}

	// The middle of a texel of a texture that DrawTexture draws, in units of the world: the
	// texture spans the 64 units of the canvas, row 0 at the top.
	glm::vec2 TexelCenter(const PixelTexture& texture, uint32_t x, uint32_t y)
	{
		const float texelWidth = 64.0f / (float)texture.GetWidth();
		const float texelHeight = 64.0f / (float)texture.GetHeight();
		return { -32.0f + ((float)x + 0.5f) * texelWidth, 32.0f - ((float)y + 0.5f) * texelHeight };
	}

	glm::ivec4 TexelColor(const Image& image, const PixelTexture& texture, uint32_t x, uint32_t y)
	{
		const glm::vec2 center = TexelCenter(texture, x, y);
		return PixelAt(image, center.x, center.y);
	}

	std::vector<uint32_t> Repeat(uint32_t pixel, size_t count)
	{
		return std::vector<uint32_t>(count, pixel);
	}

}

TEST_CASE_METHOD(GraphicsFixture, "Pixel textures show the pixels that code sets", "[renderer][pixeltexture]")
{
	TestCanvas canvas;
	const Ref<PixelTexture> texture = CreatePixelTexture(8, 8);

	// Three by two texels at 2, 3, given as a part of rows of five pixels; the last one is
	// half transparent.
	const std::array<uint32_t, 10> pixels = {
		c_Red, c_Red, c_Red, 0, 0,
		c_Green, c_Green, PixelTexture::ToPixel(255, 0, 0, 128), 0, 0
	};
	texture->SetPixels(2, 3, 3, 2, pixels.data(), 5);
	CHECK(texture->HasChanges());

	// Kept premultiplied, as the GPU has it.
	CHECK(texture->GetPixel(4, 4) == PixelTexture::ToPixel(128, 0, 0, 128));
	CHECK(texture->GetPixel(2, 3) == c_Red);
	CHECK(texture->GetPixel(1, 3) == c_Transparent);

	DrawTexture(canvas, texture);
	CHECK_FALSE(texture->HasChanges());
	const Image image = canvas.Capture("PixelTexture-SetPixels");

	CHECK(TexelColor(image, *texture, 2, 3) == glm::ivec4(255, 0, 0, 255));
	CHECK(TexelColor(image, *texture, 4, 3) == glm::ivec4(255, 0, 0, 255));
	CHECK(TexelColor(image, *texture, 2, 4) == glm::ivec4(0, 255, 0, 255));
	CHECK(TexelColor(image, *texture, 3, 4) == glm::ivec4(0, 255, 0, 255));
	// Half of the red over the blue of the canvas: premultiplied, red is 128 and the canvas
	// keeps 127 of its 255.
	CHECK(ColorsMatch(TexelColor(image, *texture, 4, 4), { 128, 0, 127, 255 }));
	// The rest is transparent, as the texture starts out.
	CHECK(TexelColor(image, *texture, 0, 0) == glm::ivec4(0, 0, 255, 255));
	CHECK(TexelColor(image, *texture, 5, 3) == glm::ivec4(0, 0, 255, 255));
	CHECK(TexelColor(image, *texture, 7, 7) == glm::ivec4(0, 0, 255, 255));
}

TEST_CASE_METHOD(GraphicsFixture, "Pixel textures take pixels as bytes, filled rectangles and whole contents", "[renderer][pixeltexture]")
{
	TestCanvas canvas;
	const Ref<PixelTexture> texture = CreatePixelTexture(4, 4);

	SECTION("bytes, which need not be aligned")
	{
		// One byte in front, so that the pixels do not start on a multiple of four.
		const std::vector<uint8_t> bytes = { 9, 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255, 0 };
		texture->SetPixels(1, 1, 2, 2, std::span<const uint8_t>(bytes).subspan(1, 16));
		DrawTexture(canvas, texture);
		const Image image = canvas.Capture("PixelTexture-Bytes");
		CHECK(TexelColor(image, *texture, 1, 1) == glm::ivec4(255, 0, 0, 255));
		CHECK(TexelColor(image, *texture, 2, 1) == glm::ivec4(0, 255, 0, 255));
		CHECK(TexelColor(image, *texture, 1, 2) == glm::ivec4(0, 0, 255, 255));
		CHECK(TexelColor(image, *texture, 2, 2) == glm::ivec4(255, 255, 255, 255));
		CHECK(TexelColor(image, *texture, 0, 0) == glm::ivec4(0, 0, 255, 255));
	}

	SECTION("filled")
	{
		texture->Fill(c_Green);
		texture->Fill(0, 3, 4, 1, PixelTexture::ToPixel({ 1.0f, 1.0f, 1.0f, 0.0f }));
		DrawTexture(canvas, texture);
		const Image image = canvas.Capture("PixelTexture-Fill");
		CHECK(TexelColor(image, *texture, 0, 0) == glm::ivec4(0, 255, 0, 255));
		CHECK(TexelColor(image, *texture, 3, 2) == glm::ivec4(0, 255, 0, 255));
		CHECK(TexelColor(image, *texture, 2, 3) == glm::ivec4(0, 0, 255, 255));
		CHECK(texture->GetPixel(2, 3) == c_Transparent);
	}

	SECTION("whole contents, premultiplied already")
	{
		std::vector<uint8_t> premultiplied(4 * 4 * 4, 0);
		for (size_t i = 0; i < premultiplied.size(); i += 4)
		{
			premultiplied[i + 0] = 64;
			premultiplied[i + 3] = 128;
		}

		texture->SetData(premultiplied);
		CHECK(texture->GetPixel(3, 3) == PixelTexture::ToPixel(64, 0, 0, 128));
		DrawTexture(canvas, texture);
		const Image image = canvas.Capture("PixelTexture-SetData");
		CHECK(ColorsMatch(TexelColor(image, *texture, 3, 3), { 64, 0, 127, 255 }));
	}
}

TEST_CASE_METHOD(GraphicsFixture, "The changes of a frame are uploaded together", "[renderer][pixeltexture]")
{
	TestCanvas canvas;
	// Two bands of rows.
	const Ref<PixelTexture> texture = CreatePixelTexture(64, 2 * PixelTexture::BandHeight);
	static_assert(PixelTexture::BandHeight == 32);

	SECTION("changes in one band are one rectangle around them")
	{
		for (uint32_t i = 0; i < 100; i++)
			texture->SetPixels(3 + i % 10, 5 + i / 10, 1, 1, &c_Red, 1);

		DrawTexture(canvas, texture);
		CHECK(texture->GetStats().Uploads == 1);
		CHECK(texture->GetStats().Regions == 1);
		CHECK(texture->GetStats().Texels == 100);
		const Image image = canvas.Capture("PixelTexture-OneRegion");
		CHECK(TexelColor(image, *texture, 3, 5) == glm::ivec4(255, 0, 0, 255));
		CHECK(TexelColor(image, *texture, 12, 14) == glm::ivec4(255, 0, 0, 255));
		CHECK(TexelColor(image, *texture, 13, 14) == glm::ivec4(0, 0, 255, 255));
	}

	SECTION("changes at the ends of a band are one rectangle from one to the other")
	{
		texture->SetPixels(0, 3, 1, 1, &c_Red, 1);
		texture->SetPixels(63, 4, 1, 1, &c_Green, 1);

		DrawTexture(canvas, texture);
		CHECK(texture->GetStats().Regions == 1);
		CHECK(texture->GetStats().Texels == 64 * 2);
		const Image image = canvas.Capture("PixelTexture-OneBand");
		CHECK(TexelColor(image, *texture, 0, 3) == glm::ivec4(255, 0, 0, 255));
		CHECK(TexelColor(image, *texture, 63, 4) == glm::ivec4(0, 255, 0, 255));
		CHECK(TexelColor(image, *texture, 30, 3) == glm::ivec4(0, 0, 255, 255));
	}

	SECTION("changes in bands apart are a rectangle each")
	{
		texture->SetPixels(0, 0, 1, 1, &c_Red, 1);
		texture->SetPixels(63, 63, 1, 1, &c_Green, 1);

		DrawTexture(canvas, texture);
		CHECK(texture->GetStats().Uploads == 1);
		CHECK(texture->GetStats().Regions == 2);
		CHECK(texture->GetStats().Texels == 2);
		const Image image = canvas.Capture("PixelTexture-TwoRegions");
		CHECK(TexelColor(image, *texture, 0, 0) == glm::ivec4(255, 0, 0, 255));
		CHECK(TexelColor(image, *texture, 63, 63) == glm::ivec4(0, 255, 0, 255));
		CHECK(TexelColor(image, *texture, 63, 0) == glm::ivec4(0, 0, 255, 255));
		CHECK(TexelColor(image, *texture, 0, 63) == glm::ivec4(0, 0, 255, 255));
	}

	SECTION("changes everywhere are one rectangle")
	{
		for (uint32_t y = 0; y < texture->GetHeight(); y += 8)
		{
			for (uint32_t x = 0; x < texture->GetWidth(); x += 8)
				texture->Fill(x, y, 8, 8, (x + y) % 16 == 0 ? c_Red : c_Green);
		}

		DrawTexture(canvas, texture);
		CHECK(texture->GetStats().Uploads == 1);
		CHECK(texture->GetStats().Regions == 1);
		CHECK(texture->GetStats().Texels == 64 * 64);
		const Image image = canvas.Capture("PixelTexture-Everywhere");
		CHECK(TexelColor(image, *texture, 0, 0) == glm::ivec4(255, 0, 0, 255));
		CHECK(TexelColor(image, *texture, 8, 0) == glm::ivec4(0, 255, 0, 255));
		CHECK(TexelColor(image, *texture, 63, 63) == glm::ivec4(255, 0, 0, 255));
	}

	SECTION("a frame without changes uploads nothing")
	{
		texture->Fill(c_Red);
		DrawTexture(canvas, texture);
		texture->ResetStats();
		DrawTexture(canvas, texture);
		texture->UploadChanges();
		CHECK(texture->GetStats().Uploads == 0);
		const Image image = canvas.Capture("PixelTexture-Unchanged");
		CHECK(TexelColor(image, *texture, 40, 40) == glm::ivec4(255, 0, 0, 255));
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Pixel textures change while the GPU still draws earlier frames", "[renderer][pixeltexture]")
{
	const Ref<PixelTexture> texture = CreatePixelTexture(64, 32);
	const std::array<uint32_t, 4> colors = { c_Red, c_Green, c_Blue, PixelTexture::ToPixel(255, 255, 0) };

	SECTION("a change every frame")
	{
		// Frames end without waiting for the GPU: the staging memory of a frame must not be
		// written again while its copy may still be waiting to run.
		std::vector<Scope<TestCanvas>> canvases;
		for (uint32_t frame = 0; frame < 12; frame++)
		{
			texture->Fill(colors[frame % colors.size()]);
			texture->SetPixels(frame, frame, 1, 1, &c_Transparent, 1);
			canvases.push_back(CreateScope<TestCanvas>());
			DrawTexture(*canvases.back(), texture);
			Renderer::EndFrame();
		}

		CHECK(texture->GetStats().Uploads == 12);
		CHECK(texture->GetStagingTextureCount() <= GraphicsContext::MaxFramesInFlight + 1);

		for (uint32_t frame = 0; frame < 12; frame++)
		{
			INFO("Frame " << frame);
			const Image image = canvases[frame]->Capture("PixelTexture-Frame" + std::to_string(frame));
			const uint32_t color = colors[frame % colors.size()];
			const glm::ivec4 expected(color & 0xFF, (color >> 8) & 0xFF, (color >> 16) & 0xFF, 255);
			const uint32_t other = frame == 0 ? 1 : 0;
			CHECK(TexelColor(image, *texture, other, other) == expected);
			CHECK(TexelColor(image, *texture, 63, 31) == expected);
			CHECK(TexelColor(image, *texture, frame, frame) == glm::ivec4(0, 0, 255, 255));
		}
	}

	SECTION("changes between the scenes of one frame")
	{
		// More uploads in one frame than there are staging textures.
		std::vector<Scope<TestCanvas>> canvases;
		for (uint32_t scene = 0; scene < 6; scene++)
		{
			texture->Fill(colors[scene % colors.size()]);
			canvases.push_back(CreateScope<TestCanvas>());
			DrawTexture(*canvases.back(), texture);
		}

		CHECK(texture->GetStats().Uploads == 6);
		CHECK(texture->GetStagingTextureCount() == GraphicsContext::MaxFramesInFlight + 1);

		for (uint32_t scene = 0; scene < 6; scene++)
		{
			INFO("Scene " << scene);
			const Image image = canvases[scene]->Capture("PixelTexture-Scene" + std::to_string(scene));
			const uint32_t color = colors[scene % colors.size()];
			CHECK(TexelColor(image, *texture, 10, 10) == glm::ivec4(color & 0xFF, (color >> 8) & 0xFF, (color >> 16) & 0xFF, 255));
		}
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Pixel textures are from one texel to the largest size of the GPU", "[renderer][pixeltexture]")
{
	TestCanvas canvas;

	SECTION("one texel")
	{
		const Ref<PixelTexture> texture = CreatePixelTexture(1, 1);
		texture->Fill(c_Red);
		DrawTexture(canvas, texture);
		texture->SetPixels(0, 0, 1, 1, &c_Green, 1);
		DrawTexture(canvas, texture);
		const Image image = canvas.Capture("PixelTexture-OneTexel");
		CHECK_PIXEL(image, 0.0f, 0.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, -15.0f, 15.0f, 0, 255, 0, 255);
	}

	SECTION("the largest width, changed everywhere")
	{
		const uint32_t maxSize = Texture2D::GetMaxSize();
		CHECK(maxSize <= 16384);
		CHECK(maxSize >= 4096);

		const Ref<PixelTexture> texture = CreatePixelTexture(maxSize, 2);
		const std::vector<uint32_t> row = Repeat(c_Green, maxSize);
		texture->SetPixels(0, 0, maxSize, 1, row.data(), maxSize);
		texture->Fill(0, 1, maxSize, 1, c_Red);
		DrawTexture(canvas, texture);
		CHECK(texture->GetStats().Regions == 1);
		CHECK(texture->GetStats().Texels == (uint64_t)maxSize * 2);
		const Image image = canvas.Capture("PixelTexture-Largest");
		CHECK_PIXEL(image, -15.0f, 8.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, 15.0f, 8.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, 15.0f, -8.0f, 255, 0, 0, 255);
	}

	SECTION("beyond the largest size, and of no size")
	{
		TextureSpecification specification;
		specification.Width = Texture2D::GetMaxSize() + 1;
		ExpectErrors(1);
		CHECK(PixelTexture::Create(specification) == nullptr);

		specification.Width = 0;
		ExpectErrors(1);
		CHECK(PixelTexture::Create(specification) == nullptr);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Sprites of scenes draw pixel textures that are saved as nothing", "[renderer][pixeltexture][scene]")
{
	TestCanvas canvas;
	const Ref<PixelTexture> texture = CreatePixelTexture(2, 2);
	texture->Fill(c_Red);
	texture->Fill(1, 0, 1, 2, c_Green);

	Scene scene;
	const Entity camera = scene.CreateEntity("Camera");
	camera.AddComponent<CameraComponent>().Camera.SetOrthographicSize(64.0f);
	const Entity entity = scene.CreateEntity("Sand");
	entity.GetComponent<TransformComponent>().Scale = { 32.0f, 32.0f };
	SpriteRendererComponent& sprite = entity.AddComponent<SpriteRendererComponent>();
	sprite.Texture = AssetRef<Texture2D>(texture);
	sprite.PixelsPerUnit = 2.0f;
	CHECK(sprite.GetSize() == glm::vec2(1.0f, 1.0f));

	REQUIRE(SceneRenderer::Render(scene, canvas.GetFramebuffer()));
	const Image image = canvas.Capture("PixelTexture-Scene");
	CHECK_PIXEL(image, -8.0f, 0.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 8.0f, 0.0f, 0, 255, 0, 255);

	// A copy of the scene draws the same texture; a file holds no texture for it.
	const Ref<Scene> copy = Scene::Copy(scene);
	CHECK(copy->FindEntityByName("Sand").GetComponent<SpriteRendererComponent>().Texture.Get() == texture);
	const std::string saved = SceneSerializer::Serialize(scene);
	CHECK(saved.find("\"Texture\": \"\"") != std::string::npos);
}

TEST_CASE("Pixel textures keep their pixels without a renderer", "[renderer][pixeltexture]")
{
	const ScopedErrorCounter errors;
	REQUIRE_FALSE(Renderer::IsInitialized());
	CHECK(Texture2D::GetMaxSize() == 16384);

	const Ref<PixelTexture> texture = CreatePixelTexture(3, 2);
	CHECK(texture->GetHandle() == nullptr);
	CHECK(texture->GetSampler() == nullptr);
	CHECK(texture->GetPixels().size() == 6);

	const std::array<uint32_t, 2> pixels = { c_Red, PixelTexture::ToPixel(100, 200, 50, 51) };
	texture->SetPixels(1, 1, 2, 1, pixels.data(), 2);
	texture->Fill(0, 0, 3, 1, c_Blue);
	CHECK(texture->GetPixel(1, 1) == c_Red);
	CHECK(texture->GetPixel(2, 1) == PixelTexture::ToPixel(20, 40, 10, 51));
	CHECK(texture->GetPixel(2, 0) == c_Blue);
	CHECK(texture->GetPixel(0, 1) == c_Transparent);

	// Nothing waits for a GPU.
	CHECK_FALSE(texture->HasChanges());
	texture->UploadChanges();
	CHECK(texture->GetStats().Uploads == 0);
	CHECK(texture->GetStagingTextureCount() == 0);

	// Code can write the pixels itself.
	texture->GetPixelsForWriting()[0] = c_Green;
	texture->MarkChanged(0, 0, 1, 1);
	CHECK(texture->GetPixel(0, 0) == c_Green);

	// Sprites take it, and are as large as it is.
	SpriteRendererComponent sprite;
	sprite.Texture = AssetRef<Texture2D>(texture);
	sprite.PixelsPerUnit = 1.0f;
	CHECK(sprite.GetSize() == glm::vec2(3.0f, 2.0f));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Pixel textures made without a renderer are drawn as no texture", "[renderer][pixeltexture]")
{
	// Made before any GPU device exists, so there is no GPU texture.
	const Ref<PixelTexture> texture = CreatePixelTexture(2, 2);
	texture->Fill(c_Green);

	GraphicsFixture graphics;
	TestCanvas canvas;
	REQUIRE(texture->GetHandle() == nullptr);

	// As color and as normal map: a solid quad of the tint, lit as a flat surface.
	canvas.Clear(c_CanvasColor);
	SpriteParams sprite;
	sprite.Texture = texture;
	sprite.NormalMap = texture;
	sprite.Color = { 1.0f, 0.0f, 0.0f, 1.0f };
	Renderer2D::ResetStats();
	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 32.0f, 32.0f }), sprite);
	Renderer2D::EndScene();

	CHECK(Renderer2D::GetStats().QuadCount == 1);
	CHECK_FALSE(texture->HasChanges());
	const Image image = canvas.Capture("PixelTexture-NoGPUTexture");
	CHECK_PIXEL(image, -8.0f, 8.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 8.0f, -8.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 24.0f, 24.0f, 0, 0, 255, 255);
}

TEST_CASE("Pixels are premultiplied as images are", "[renderer][pixeltexture]")
{
	CHECK(PixelTexture::Premultiply(PixelTexture::ToPixel(255, 128, 1, 255)) == PixelTexture::ToPixel(255, 128, 1, 255));
	CHECK(PixelTexture::Premultiply(PixelTexture::ToPixel(255, 128, 1, 0)) == 0);
	for (uint32_t alpha = 0; alpha < 256; alpha += 17)
	{
		Image image(1, 1);
		image.SetPixel(0, 0, { 200, 100, 3, (uint8_t)alpha });
		image.PremultiplyAlpha();
		const glm::u8vec4 expected = image.GetPixel(0, 0);
		CHECK(PixelTexture::Premultiply(PixelTexture::ToPixel(200, 100, 3, (uint8_t)alpha)) == PixelTexture::ToPixel(expected.r, expected.g, expected.b, expected.a));
	}

	CHECK(PixelTexture::ToPixel({ 1.0f, 0.5f, 0.0f, 1.0f }) == PixelTexture::ToPixel(255, 128, 0, 255));
	CHECK(PixelTexture::ToPixel({ 2.0f, -1.0f, 0.0f, 1.0f }) == PixelTexture::ToPixel(255, 0, 0, 255));
}

TEST_CASE("Changing pixel textures outside of them is a mistake of the caller", "[renderer][pixeltexture]")
{
	const ScopedErrorCounter errors;
	const Ref<PixelTexture> texture = CreatePixelTexture(4, 4);
	const std::vector<uint32_t> pixels = Repeat(c_Red, 32);
	const std::vector<uint8_t> bytes(4 * 4, 255);

	// Every failed check is logged.
	CHECK_THROWS_AS(texture->SetPixels(3, 0, 2, 1, pixels.data(), 2), AssertionException);
	CHECK_THROWS_AS(texture->SetPixels(0, 4, 1, 1, pixels.data(), 1), AssertionException);
	CHECK_THROWS_AS(texture->SetPixels(0xFFFFFFFFu, 0, 2, 1, pixels.data(), 2), AssertionException);
	CHECK_THROWS_AS(texture->SetPixels(0, 0, 2, 2, pixels.data(), 1), AssertionException);
	CHECK_THROWS_AS(texture->SetPixels(0, 0, 2, 2, nullptr, 2), AssertionException);
	CHECK_THROWS_AS(texture->SetPixels(0, 0, 2, 3, bytes), AssertionException);
	CHECK_THROWS_AS(texture->Fill(2, 2, 3, 1, c_Red), AssertionException);
	CHECK_THROWS_AS(texture->MarkChanged(0, 0, 5, 5), AssertionException);
	CHECK_THROWS_AS(texture->GetPixel(4, 0), AssertionException);
	CHECK_THROWS_AS(texture->SetData(bytes), AssertionException);
	CHECK(errors.GetErrorCount() == 10);

	// Nothing changed, and empty rectangles change nothing.
	texture->SetPixels(4, 4, 0, 0, nullptr, 0);
	texture->Fill(0, 0, 0, 4, c_Red);
	for (const uint32_t pixel : texture->GetPixels())
		CHECK(pixel == c_Transparent);
}
