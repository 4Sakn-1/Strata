#include "GraphicsTestUtils.h"

#include <Strata/Renderer/BindingSetCache.h>
#include <Strata/Renderer/GraphicsContext.h>
#include <Strata/Renderer/Renderer.h>
#include <Strata/Renderer/Renderer2D.h>

#include <catch2/catch_test_macros.hpp>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	const glm::vec4 c_Red = { 1.0f, 0.0f, 0.0f, 1.0f };
	const glm::vec4 c_Green = { 0.0f, 1.0f, 0.0f, 1.0f };
	const glm::vec4 c_Blue = { 0.0f, 0.0f, 1.0f, 1.0f };

	Ref<Framebuffer> CreateFramebuffer(uint32_t width, uint32_t height, TextureFilter filter = TextureFilter::Nearest)
	{
		FramebufferSpecification specification;
		specification.Width = width;
		specification.Height = height;
		specification.Filter = filter;
		specification.DebugName = "TestFramebuffer";
		Ref<Framebuffer> framebuffer = Framebuffer::Create(specification);
		REQUIRE(framebuffer);
		return framebuffer;
	}

	// View-projection that maps pixel coordinates (origin top-left, y down) to the framebuffer.
	glm::mat4 PixelSpace(const Ref<Framebuffer>& framebuffer)
	{
		return glm::ortho(0.0f, (float)framebuffer->GetWidth(), (float)framebuffer->GetHeight(), 0.0f, -1.0f, 1.0f);
	}

	// Fills the pixel rectangle [x, x + width) x [y, y + height) of a framebuffer.
	void FillRect(const Ref<Framebuffer>& framebuffer, float x, float y, float width, float height, const glm::vec4& color)
	{
		Renderer2D::BeginScene(framebuffer, PixelSpace(framebuffer));
		Renderer2D::DrawQuad(glm::vec2(x + width * 0.5f, y + height * 0.5f), { width, height }, color);
		Renderer2D::EndScene();
	}

	glm::ivec4 GetPixel(const Image& image, uint32_t x, uint32_t y)
	{
		return glm::ivec4(image.GetPixel(x, y));
	}

}

/// Checks a pixel addressed by its image coordinates (origin top-left).
#define CHECK_IMAGE_PIXEL(image, x, y, ...) \
	do \
	{ \
		const glm::ivec4 actualColor = GetPixel(image, x, y); \
		const glm::ivec4 expectedColor = glm::ivec4(__VA_ARGS__); \
		INFO("Pixel (" << (x) << ", " << (y) << ") is " << ::Strata::Tests::ToString(actualColor) << ", expected " << ::Strata::Tests::ToString(expectedColor)); \
		CHECK(::Strata::Tests::ColorsMatch(actualColor, expectedColor)); \
	} while (false)

TEST_CASE("GPU resources cannot be created without a renderer", "[renderer]")
{
	REQUIRE_FALSE(Renderer::IsInitialized());
	CHECK(Renderer::GetFrameIndex() == 0);

	const ScopedErrorCounter errors;

	CHECK(Framebuffer::Create(FramebufferSpecification()) == nullptr);
	CHECK(errors.GetErrorCount() == 1);

	const uint8_t pixel[] = { 255, 255, 255, 255 };
	CHECK(Texture2D::Create(TextureSpecification(), pixel) == nullptr);
	CHECK(errors.GetErrorCount() == 2);

	CHECK(Texture2D::Create(Image(2, 2)) == nullptr);
	CHECK(errors.GetErrorCount() == 3);

	// These are safe to call at any time.
	Renderer::Flush();
	Renderer::FlushAndWait();
	Renderer::EndFrame();
	Renderer::PresentToScreen(nullptr);
	Renderer::Shutdown();
	Renderer2D::EndScene();
	Renderer2D::SetSorting(1, 2);
	Renderer2D::ResetStats();
	Renderer2D::DrawQuad(glm::vec2(0.0f), glm::vec2(1.0f), c_Red);
	CHECK(Renderer2D::GetStats().QuadCount == 0);
	CHECK(errors.GetErrorCount() == 3);
}

TEST_CASE_METHOD(GraphicsFixture, "The headless graphics context renders off-screen only", "[renderer][context]")
{
	REQUIRE(Renderer::IsInitialized());

	GraphicsContext& context = GetApplication().GetGraphicsContext();
	CHECK(&Renderer::GetContext() == &context);
	CHECK(Renderer::GetDevice() == context.GetDevice());
	CHECK(context.GetDevice() != nullptr);

	CHECK(context.IsHeadless());
	CHECK_FALSE(context.BeginFrame());
	CHECK(context.GetCurrentFramebuffer() == nullptr);
	CHECK(context.GetWidth() == 0);
	CHECK(context.GetHeight() == 0);
	CHECK_FALSE(context.GetAdapterName().empty());
	CHECK(context.GetValidationErrorCount() == 0);

	// Nothing to present to: these must be harmless.
	context.Present();
	context.Resize(640, 480);
	context.SetVSync(false);
	context.WaitForIdle();
	Renderer::PresentToScreen(CreateFramebuffer(8, 8));

	CHECK(context.GetValidationErrorCount() == 0);
}

TEST_CASE_METHOD(GraphicsFixture, "The renderer provides shared default resources", "[renderer]")
{
	const Ref<Texture2D> white = Renderer::GetWhiteTexture();
	REQUIRE(white);
	CHECK(white->GetWidth() == 1);
	CHECK(white->GetHeight() == 1);
	CHECK(white == Renderer::GetWhiteTexture());

	const Ref<Texture2D> flatNormal = Renderer::GetFlatNormalTexture();
	REQUIRE(flatNormal);
	CHECK(flatNormal->GetWidth() == 1);
	CHECK(flatNormal != white);

	// One sampler per combination of filter and wrap mode.
	std::vector<nvrhi::ISampler*> samplers;
	for (const TextureFilter filter : { TextureFilter::Nearest, TextureFilter::Linear })
	{
		for (const TextureWrap wrap : { TextureWrap::Clamp, TextureWrap::Repeat })
		{
			nvrhi::ISampler* sampler = Renderer::GetSampler(filter, wrap);
			REQUIRE(sampler != nullptr);
			CHECK(sampler == Renderer::GetSampler(filter, wrap));
			CHECK(std::find(samplers.begin(), samplers.end(), sampler) == samplers.end());
			samplers.push_back(sampler);
		}
	}

	// Built-in shaders are found by name; unknown names are reported.
	CHECK(Renderer::LoadShader("Renderer2D.vert", nvrhi::ShaderType::Vertex).Get() != nullptr);
	ExpectErrors(1);
	CHECK(Renderer::LoadShader("DoesNotExist.vert", nvrhi::ShaderType::Vertex).Get() == nullptr);
}

TEST_CASE_METHOD(GraphicsFixture, "The frame index advances once per application frame", "[renderer]")
{
	const uint64_t first = Renderer::GetFrameIndex();

	GetApplication().RunFrame();
	CHECK(Renderer::GetFrameIndex() == first + 1);

	GetApplication().RunFrame();
	GetApplication().RunFrame();
	CHECK(Renderer::GetFrameIndex() == first + 3);

	// Rendering spread over many frames keeps working while unused resources are collected.
	const Ref<Framebuffer> framebuffer = CreateFramebuffer(16, 16);
	for (int frame = 0; frame < 200; frame++)
	{
		const uint8_t value = (uint8_t)frame;
		TextureSpecification specification;
		specification.DebugName = "Temporary";
		const uint8_t pixel[] = { value, value, value, 255 };
		const Ref<Texture2D> texture = Texture2D::Create(specification, pixel);

		SpriteParams sprite;
		sprite.Texture = texture;

		Renderer2D::BeginScene(framebuffer, PixelSpace(framebuffer));
		Renderer2D::DrawSprite(MakeTransform({ 8.0f, 8.0f, 0.0f }, { 16.0f, 16.0f }), sprite);
		Renderer2D::EndScene();

		GetApplication().RunFrame();
	}

	const Image image = framebuffer->ReadPixels();
	CHECK_IMAGE_PIXEL(image, 8u, 8u, 199, 199, 199, 255);
}

TEST_CASE("BindingSetCache forgets entries that are no longer used", "[renderer]")
{
	// The cache never dereferences its keys, so any distinct addresses will do.
	int a = 0, b = 0, c = 0;
	const BindingSetCache::Key keyA = { (nvrhi::IResource*)&a, nullptr, nullptr };
	const BindingSetCache::Key keyB = { (nvrhi::IResource*)&b, nullptr, nullptr };
	const BindingSetCache::Key keyC = { (nvrhi::IResource*)&a, (nvrhi::IResource*)&c, nullptr };

	BindingSetCache cache;
	CHECK(cache.Size() == 0);
	CHECK(cache.Find(keyA, 0) == nullptr);

	cache.Insert(keyA, nullptr, 0);
	cache.Insert(keyB, nullptr, 0);
	cache.Insert(keyC, nullptr, 0);
	CHECK(cache.Size() == 3);

	// Inserting the same key again replaces the entry.
	cache.Insert(keyA, nullptr, 0);
	CHECK(cache.Size() == 3);

	// Nothing is old enough yet.
	cache.Collect(120);
	CHECK(cache.Size() == 3);

	// Using an entry keeps it alive.
	cache.Find(keyB, 100);
	cache.Collect(121);
	CHECK(cache.Size() == 1);

	cache.Collect(220);
	CHECK(cache.Size() == 1);
	cache.Collect(221);
	CHECK(cache.Size() == 0);

	// A custom age limit.
	cache.Insert(keyA, nullptr, 300);
	cache.Collect(302, 2);
	CHECK(cache.Size() == 1);
	cache.Collect(303, 2);
	CHECK(cache.Size() == 0);

	cache.Insert(keyA, nullptr, 0);
	cache.Clear();
	CHECK(cache.Size() == 0);
}

TEST_CASE_METHOD(GraphicsFixture, "Framebuffers validate their size", "[renderer][framebuffer]")
{
	FramebufferSpecification specification;
	specification.DebugName = "Sized";

	SECTION("a valid size")
	{
		specification.Width = 48;
		specification.Height = 16;
		specification.Filter = TextureFilter::Nearest;

		const Ref<Framebuffer> framebuffer = Framebuffer::Create(specification);
		REQUIRE(framebuffer);
		CHECK(framebuffer->GetWidth() == 48);
		CHECK(framebuffer->GetHeight() == 16);
		CHECK(framebuffer->GetSpecification().DebugName == "Sized");
		CHECK(framebuffer->GetHandle() != nullptr);
		CHECK(framebuffer->GetColorAttachment() != nullptr);
		CHECK(framebuffer->GetSampler() == Renderer::GetSampler(TextureFilter::Nearest, TextureWrap::Clamp));
	}

	SECTION("zero")
	{
		specification.Width = 0;
		ExpectErrors(1);
		CHECK(Framebuffer::Create(specification) == nullptr);
	}

	SECTION("too large")
	{
		specification.Height = 100000;
		ExpectErrors(1);
		CHECK(Framebuffer::Create(specification) == nullptr);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Framebuffers are cleared and read back", "[renderer][framebuffer]")
{
	const Ref<Framebuffer> framebuffer = CreateFramebuffer(48, 16);

	SECTION("clear fills every pixel")
	{
		// The color is stored as given: framebuffers hold premultiplied alpha.
		framebuffer->Clear({ 0.5f, 0.25f, 0.0f, 0.5f });

		const Image image = framebuffer->ReadPixels();
		REQUIRE(image.IsValid());
		CHECK(image.GetWidth() == 48);
		CHECK(image.GetHeight() == 16);

		for (uint32_t y = 0; y < image.GetHeight(); y++)
		{
			for (uint32_t x = 0; x < image.GetWidth(); x++)
			{
				if (!ColorsMatch(GetPixel(image, x, y), { 128, 64, 0, 128 }))
					FAIL("Pixel (" << x << ", " << y << ") is " << Strata::Tests::ToString(GetPixel(image, x, y)));
			}
		}
	}

	SECTION("the default clear color is opaque black")
	{
		framebuffer->Clear();
		const Image image = framebuffer->ReadPixels();
		CHECK_IMAGE_PIXEL(image, 0u, 0u, 0, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 47u, 15u, 0, 0, 0, 255);
	}

	SECTION("row 0 of the image is the top of the framebuffer")
	{
		framebuffer->Clear();
		FillRect(framebuffer, 0.0f, 0.0f, 4.0f, 4.0f, c_Red);     // top left
		FillRect(framebuffer, 44.0f, 12.0f, 4.0f, 4.0f, c_Green); // bottom right

		const Image image = framebuffer->ReadPixels();
		CHECK_IMAGE_PIXEL(image, 0u, 0u, 255, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 3u, 3u, 255, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 4u, 4u, 0, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 47u, 15u, 0, 255, 0, 255);
		CHECK_IMAGE_PIXEL(image, 44u, 12u, 0, 255, 0, 255);
		CHECK_IMAGE_PIXEL(image, 43u, 11u, 0, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 47u, 0u, 0, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 0u, 15u, 0, 0, 0, 255);
	}

	SECTION("reading back does not disturb the contents")
	{
		framebuffer->Clear();
		FillRect(framebuffer, 8.0f, 4.0f, 8.0f, 8.0f, c_Blue);

		const Image first = framebuffer->ReadPixels();
		const Image second = framebuffer->ReadPixels();
		CHECK(Image::Compare(first, second).Match);

		// Drawing continues on top of what is there.
		FillRect(framebuffer, 32.0f, 4.0f, 8.0f, 8.0f, c_Red);
		const Image third = framebuffer->ReadPixels();
		CHECK_IMAGE_PIXEL(third, 12u, 8u, 0, 0, 255, 255);
		CHECK_IMAGE_PIXEL(third, 36u, 8u, 255, 0, 0, 255);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Framebuffers can be resized", "[renderer][framebuffer]")
{
	const Ref<Framebuffer> framebuffer = CreateFramebuffer(32, 32);
	framebuffer->Clear();
	FillRect(framebuffer, 0.0f, 0.0f, 32.0f, 32.0f, c_Red);

	SECTION("to a new size")
	{
		// Resizing while commands that use the old attachments are still pending.
		framebuffer->Resize(64, 24);
		CHECK(framebuffer->GetWidth() == 64);
		CHECK(framebuffer->GetHeight() == 24);
		REQUIRE(framebuffer->GetHandle() != nullptr);

		framebuffer->Clear();
		FillRect(framebuffer, 60.0f, 20.0f, 4.0f, 4.0f, c_Green);

		const Image image = framebuffer->ReadPixels();
		CHECK(image.GetWidth() == 64);
		CHECK(image.GetHeight() == 24);
		CHECK_IMAGE_PIXEL(image, 63u, 23u, 0, 255, 0, 255);
		CHECK_IMAGE_PIXEL(image, 0u, 0u, 0, 0, 0, 255);
	}

	SECTION("to the same size is a no-op that keeps the contents")
	{
		nvrhi::IFramebuffer* handle = framebuffer->GetHandle();
		framebuffer->Resize(32, 32);
		CHECK(framebuffer->GetHandle() == handle);

		const Image image = framebuffer->ReadPixels();
		CHECK_IMAGE_PIXEL(image, 16u, 16u, 255, 0, 0, 255);
	}

	SECTION("invalid sizes are ignored")
	{
		framebuffer->Resize(0, 32);
		framebuffer->Resize(32, 0);
		framebuffer->Resize(100000, 32);
		CHECK(framebuffer->GetWidth() == 32);
		CHECK(framebuffer->GetHeight() == 32);

		const Image image = framebuffer->ReadPixels();
		CHECK_IMAGE_PIXEL(image, 16u, 16u, 255, 0, 0, 255);
	}

	SECTION("repeatedly, as when a window is dragged")
	{
		for (uint32_t size = 8; size <= 256; size += 31)
		{
			framebuffer->Resize(size, size / 2 + 1);
			framebuffer->Clear({ 0.0f, 0.0f, 1.0f, 1.0f });
			GetApplication().RunFrame();
		}

		const Image image = framebuffer->ReadPixels();
		CHECK(image.GetWidth() == framebuffer->GetWidth());
		CHECK(image.GetHeight() == framebuffer->GetHeight());
		CHECK_IMAGE_PIXEL(image, 0u, 0u, 0, 0, 255, 255);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Textures validate their specification and data", "[renderer][texture]")
{
	TextureSpecification specification;
	specification.Width = 2;
	specification.Height = 2;
	specification.DebugName = "Checked";
	const std::vector<uint8_t> pixels(16, 255);

	SECTION("valid")
	{
		const Ref<Texture2D> texture = Texture2D::Create(specification, pixels);
		REQUIRE(texture);
		CHECK(texture->GetWidth() == 2);
		CHECK(texture->GetHeight() == 2);
		CHECK(texture->GetHandle() != nullptr);
		CHECK(texture->GetSampler() == Renderer::GetSampler(TextureFilter::Linear, TextureWrap::Clamp));
		CHECK(*texture == *texture);
		CHECK_FALSE(*texture == *Renderer::GetWhiteTexture());

		texture->SetSampling(TextureFilter::Nearest, TextureWrap::Repeat);
		CHECK(texture->GetSpecification().Filter == TextureFilter::Nearest);
		CHECK(texture->GetSpecification().Wrap == TextureWrap::Repeat);
		CHECK(texture->GetSampler() == Renderer::GetSampler(TextureFilter::Nearest, TextureWrap::Repeat));
	}

	SECTION("without initial data")
	{
		const Ref<Texture2D> texture = Texture2D::Create(specification);
		REQUIRE(texture);
		texture->SetData(pixels);
	}

	SECTION("zero size")
	{
		specification.Height = 0;
		ExpectErrors(1);
		CHECK(Texture2D::Create(specification) == nullptr);
	}

	SECTION("too large")
	{
		specification.Width = 100000;
		ExpectErrors(1);
		CHECK(Texture2D::Create(specification) == nullptr);
	}

	SECTION("pixel data of the wrong size")
	{
		const std::vector<uint8_t> tooFew(12, 255);
		ExpectErrors(1);
		CHECK(Texture2D::Create(specification, tooFew) == nullptr);
	}

	SECTION("SetData with the wrong size is a contract violation")
	{
		const Ref<Texture2D> texture = Texture2D::Create(specification, pixels);
		REQUIRE(texture);

		const std::vector<uint8_t> tooMany(20, 255);
		ExpectErrors(1); // the failed check is logged
		CHECK_THROWS_AS(texture->SetData(tooMany), AssertionException);
	}

	SECTION("an invalid image")
	{
		ExpectErrors(1);
		CHECK(Texture2D::Create(Image()) == nullptr);
	}

	SECTION("an image determines the size")
	{
		specification.Width = 100;
		specification.Height = 100;
		const Ref<Texture2D> texture = Texture2D::Create(Image(8, 4), specification);
		REQUIRE(texture);
		CHECK(texture->GetWidth() == 8);
		CHECK(texture->GetHeight() == 4);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Texture contents can be replaced", "[renderer][texture]")
{
	TestCanvas canvas;

	TextureSpecification specification;
	specification.Filter = TextureFilter::Nearest;
	const uint8_t red[] = { 255, 0, 0, 255 };
	const uint8_t blue[] = { 0, 0, 255, 255 };

	const Ref<Texture2D> texture = Texture2D::Create(specification, red);
	REQUIRE(texture);

	SpriteParams sprite;
	sprite.Texture = texture;

	// Draw, replace the contents, draw again elsewhere: each draw sees the data of its time.
	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawSprite(MakeTransform({ -16.0f, 0.0f, 0.0f }, { 16.0f, 16.0f }), sprite);
	Renderer2D::EndScene();

	texture->SetData(blue);

	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawSprite(MakeTransform({ 16.0f, 0.0f, 0.0f }, { 16.0f, 16.0f }), sprite);
	Renderer2D::EndScene();

	const Image image = canvas.Capture("Texture-SetData");
	CHECK_PIXEL(image, -16.0f, 0.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 16.0f, 0.0f, 0, 0, 255, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Textures made from images are premultiplied on request", "[renderer][texture]")
{
	TestCanvas canvas;
	canvas.Clear({ 0.0f, 0.0f, 0.0f, 0.0f });

	Image source(1, 1);
	source.SetPixel(0, 0, { 255, 0, 0, 128 });

	TextureSpecification specification;
	specification.Filter = TextureFilter::Nearest;

	SpriteParams premultiplied;
	premultiplied.Texture = Texture2D::Create(source, specification);
	SpriteParams raw;
	raw.Texture = Texture2D::Create(source, specification, false);
	REQUIRE(premultiplied.Texture);
	REQUIRE(raw.Texture);

	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawSprite(MakeTransform({ -16.0f, 0.0f, 0.0f }, { 16.0f, 16.0f }), premultiplied);
	Renderer2D::DrawSprite(MakeTransform({ 16.0f, 0.0f, 0.0f }, { 16.0f, 16.0f }), raw);
	Renderer2D::EndScene();

	// Over a transparent background the texel values come out unchanged.
	const Image image = canvas.Capture("Texture-Premultiply");
	CHECK_PIXEL(image, -16.0f, 0.0f, 128, 0, 0, 128);
	CHECK_PIXEL(image, 16.0f, 0.0f, 255, 0, 0, 128);

	// The source image is left alone.
	CHECK(source.GetPixel(0, 0) == glm::u8vec4(255, 0, 0, 128));
}

TEST_CASE_METHOD(GraphicsFixture, "Texture filtering and wrapping follow the specification", "[renderer][texture]")
{
	TestCanvas canvas;

	// Two texels: black on the left, white on the right.
	const uint8_t pixels[] = { 0, 0, 0, 255,   255, 255, 255, 255 };
	TextureSpecification specification;
	specification.Width = 2;
	specification.Height = 1;
	specification.Filter = TextureFilter::Nearest;
	const Ref<Texture2D> texture = Texture2D::Create(specification, pixels);
	REQUIRE(texture);

	SpriteParams sprite;
	sprite.Texture = texture;

	auto render = [&](const std::string& name)
	{
		canvas.Clear({ 1.0f, 0.0f, 0.0f, 1.0f });
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 32.0f, 32.0f }), sprite);
		Renderer2D::EndScene();
		return canvas.Capture(name);
	};

	SECTION("nearest keeps texels sharp")
	{
		const Image image = render("Texture-Nearest");
		CHECK_PIXEL(image, -15.5f, 0.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, -0.5f, 0.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, 0.5f, 0.0f, 255, 255, 255, 255);
		CHECK_PIXEL(image, 15.5f, 0.0f, 255, 255, 255, 255);
	}

	SECTION("linear blends between texels")
	{
		texture->SetSampling(TextureFilter::Linear, TextureWrap::Clamp);
		const Image image = render("Texture-Linear");

		// Texel centers are a quarter and three quarters of the way across.
		CHECK_PIXEL(image, -15.5f, 0.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, 15.5f, 0.0f, 255, 255, 255, 255);

		const int left = PixelAt(image, -4.5f, 0.0f).r;
		const int middleLeft = PixelAt(image, -0.5f, 0.0f).r;
		const int middleRight = PixelAt(image, 0.5f, 0.0f).r;
		const int right = PixelAt(image, 4.5f, 0.0f).r;
		CHECK(left > 20);
		CHECK(left < middleLeft);
		CHECK(middleLeft < middleRight);
		CHECK(middleRight < right);
		CHECK(right < 235);
		CHECK(std::abs(middleLeft + middleRight - 255) <= 2);
	}

	SECTION("clamp repeats the edge texel outside the texture")
	{
		sprite.Tiling = { 2.0f, 1.0f };
		const Image image = render("Texture-Clamp");
		CHECK_PIXEL(image, -12.0f, 0.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, -4.0f, 0.0f, 255, 255, 255, 255);
		// Beyond the texture: still the white edge texel.
		CHECK_PIXEL(image, 4.0f, 0.0f, 255, 255, 255, 255);
		CHECK_PIXEL(image, 12.0f, 0.0f, 255, 255, 255, 255);
	}

	SECTION("repeat tiles the texture")
	{
		texture->SetSampling(TextureFilter::Nearest, TextureWrap::Repeat);
		sprite.Tiling = { 2.0f, 1.0f };
		const Image image = render("Texture-Repeat");
		CHECK_PIXEL(image, -12.0f, 0.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, -4.0f, 0.0f, 255, 255, 255, 255);
		CHECK_PIXEL(image, 4.0f, 0.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, 12.0f, 0.0f, 255, 255, 255, 255);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Textures may be released while draws that use them are pending", "[renderer][texture]")
{
	TestCanvas canvas;

	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	{
		TextureSpecification specification;
		specification.Filter = TextureFilter::Nearest;
		const uint8_t green[] = { 0, 255, 0, 255 };

		SpriteParams sprite;
		sprite.Texture = Texture2D::Create(specification, green);
		REQUIRE(sprite.Texture);
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 16.0f, 16.0f }), sprite);
	}
	// The test no longer holds the texture; the renderer keeps it alive until it has been drawn.
	Renderer2D::EndScene();

	const Image image = canvas.Capture("Texture-Released");
	CHECK_PIXEL(image, 0.0f, 0.0f, 0, 255, 0, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer::Blit copies one framebuffer into another", "[renderer][framebuffer][blit]")
{
	// A 32x16 image: left half red, right half green.
	const Ref<Framebuffer> source = CreateFramebuffer(32, 16);
	source->Clear();
	FillRect(source, 0.0f, 0.0f, 16.0f, 16.0f, c_Red);
	FillRect(source, 16.0f, 0.0f, 16.0f, 16.0f, c_Green);

	SECTION("letterboxed into a square target")
	{
		const Ref<Framebuffer> target = CreateFramebuffer(64, 64);
		target->Clear({ 1.0f, 1.0f, 1.0f, 1.0f });
		Renderer::Blit(source, target, ScreenFit::Letterbox, c_Blue);

		// Scaled by two to 64x32 and centered: rows 16 to 47.
		const Image image = target->ReadPixels();
		CHECK_IMAGE_PIXEL(image, 0u, 0u, 0, 0, 255, 255);
		CHECK_IMAGE_PIXEL(image, 63u, 15u, 0, 0, 255, 255);
		CHECK_IMAGE_PIXEL(image, 0u, 16u, 255, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 31u, 47u, 255, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 32u, 16u, 0, 255, 0, 255);
		CHECK_IMAGE_PIXEL(image, 63u, 47u, 0, 255, 0, 255);
		CHECK_IMAGE_PIXEL(image, 0u, 48u, 0, 0, 255, 255);
		CHECK_IMAGE_PIXEL(image, 63u, 63u, 0, 0, 255, 255);
	}

	SECTION("letterboxed into a wide target")
	{
		const Ref<Framebuffer> target = CreateFramebuffer(96, 16);
		Renderer::Blit(source, target, ScreenFit::Letterbox, c_Blue);

		// Unscaled and centered: columns 32 to 63.
		const Image image = target->ReadPixels();
		CHECK_IMAGE_PIXEL(image, 0u, 8u, 0, 0, 255, 255);
		CHECK_IMAGE_PIXEL(image, 31u, 8u, 0, 0, 255, 255);
		CHECK_IMAGE_PIXEL(image, 32u, 0u, 255, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 47u, 15u, 255, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 48u, 0u, 0, 255, 0, 255);
		CHECK_IMAGE_PIXEL(image, 63u, 15u, 0, 255, 0, 255);
		CHECK_IMAGE_PIXEL(image, 64u, 8u, 0, 0, 255, 255);
		CHECK_IMAGE_PIXEL(image, 95u, 8u, 0, 0, 255, 255);
	}

	SECTION("stretched over the whole target")
	{
		const Ref<Framebuffer> target = CreateFramebuffer(64, 64);
		Renderer::Blit(source, target, ScreenFit::Stretch, c_Blue);

		const Image image = target->ReadPixels();
		CHECK_IMAGE_PIXEL(image, 0u, 0u, 255, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 31u, 63u, 255, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 32u, 0u, 0, 255, 0, 255);
		CHECK_IMAGE_PIXEL(image, 63u, 63u, 0, 255, 0, 255);
	}

	SECTION("scaled down")
	{
		const Ref<Framebuffer> target = CreateFramebuffer(16, 16);
		Renderer::Blit(source, target, ScreenFit::Letterbox, c_Blue);

		// Halved to 16x8 and centered: rows 4 to 11.
		const Image image = target->ReadPixels();
		CHECK_IMAGE_PIXEL(image, 8u, 3u, 0, 0, 255, 255);
		CHECK_IMAGE_PIXEL(image, 0u, 4u, 255, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 7u, 11u, 255, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 8u, 4u, 0, 255, 0, 255);
		CHECK_IMAGE_PIXEL(image, 15u, 11u, 0, 255, 0, 255);
		CHECK_IMAGE_PIXEL(image, 8u, 12u, 0, 0, 255, 255);
	}

	SECTION("the same size is an exact copy")
	{
		const Ref<Framebuffer> target = CreateFramebuffer(32, 16);
		Renderer::Blit(source, target);
		CHECK(Image::Compare(source->ReadPixels(), target->ReadPixels()).Match);
	}

	SECTION("the result is opaque")
	{
		// A translucent source and a translucent border color.
		source->Clear({ 0.0f, 0.5f, 0.0f, 0.5f });

		const Ref<Framebuffer> target = CreateFramebuffer(64, 64);
		Renderer::Blit(source, target, ScreenFit::Letterbox, { 0.0f, 0.0f, 1.0f, 0.25f });

		const Image image = target->ReadPixels();
		CHECK_IMAGE_PIXEL(image, 32u, 0u, 0, 0, 255, 255);
		CHECK_IMAGE_PIXEL(image, 32u, 32u, 0, 128, 0, 255);
	}

	SECTION("invalid arguments are reported")
	{
		const Ref<Framebuffer> target = CreateFramebuffer(8, 8);
		target->Clear();

		ExpectErrors(3);
		Renderer::Blit(nullptr, target);
		Renderer::Blit(source, nullptr);
		Renderer::Blit(source, source);

		CHECK_IMAGE_PIXEL(target->ReadPixels(), 4u, 4u, 0, 0, 0, 255);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Renderer::Blit scales with the filter of the source", "[renderer][framebuffer][blit]")
{
	// A tiny 2x2 "pixel art" image: red, green / blue, white.
	auto createSource = [](TextureFilter filter)
	{
		const Ref<Framebuffer> source = CreateFramebuffer(2, 2, filter);
		source->Clear();
		FillRect(source, 0.0f, 0.0f, 1.0f, 1.0f, c_Red);
		FillRect(source, 1.0f, 0.0f, 1.0f, 1.0f, c_Green);
		FillRect(source, 0.0f, 1.0f, 1.0f, 1.0f, c_Blue);
		FillRect(source, 1.0f, 1.0f, 1.0f, 1.0f, { 1.0f, 1.0f, 1.0f, 1.0f });
		return source;
	};

	const Ref<Framebuffer> target = CreateFramebuffer(64, 64);

	SECTION("nearest gives crisp blocks")
	{
		Renderer::Blit(createSource(TextureFilter::Nearest), target, ScreenFit::Stretch);

		const Image image = target->ReadPixels();
		CHECK_IMAGE_PIXEL(image, 0u, 0u, 255, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 31u, 31u, 255, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 32u, 31u, 0, 255, 0, 255);
		CHECK_IMAGE_PIXEL(image, 31u, 32u, 0, 0, 255, 255);
		CHECK_IMAGE_PIXEL(image, 32u, 32u, 255, 255, 255, 255);
		CHECK_IMAGE_PIXEL(image, 63u, 63u, 255, 255, 255, 255);
	}

	SECTION("linear blends between source pixels")
	{
		Renderer::Blit(createSource(TextureFilter::Linear), target, ScreenFit::Stretch);

		const Image image = target->ReadPixels();
		CHECK_IMAGE_PIXEL(image, 0u, 0u, 255, 0, 0, 255);
		CHECK_IMAGE_PIXEL(image, 63u, 63u, 255, 255, 255, 255);

		// Halfway between red and green.
		const glm::ivec4 between = GetPixel(image, 31u, 0u);
		CHECK(between.r > 100);
		CHECK(between.r < 155);
		CHECK(between.g > 100);
		CHECK(between.g < 155);
	}
}
