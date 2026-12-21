#include "GraphicsTestUtils.h"

#include <Strata/Core/Timer.h>
#include <Strata/Renderer/PixelTexture.h>
#include <Strata/Renderer/Renderer.h>
#include <Strata/Renderer/Renderer2D.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

// Measurements of what it costs to change the pixels of a texture every frame, which the
// default run leaves out: run them with the tag [benchmark] in Release or Dist, where they
// print their results. The times are those of the processor; the copies run on the GPU
// after the frame was handed over.

namespace {

	constexpr uint32_t c_Width = 1024;
	constexpr uint32_t c_Height = 512;
	constexpr uint32_t c_Frames = 300;

	Ref<PixelTexture> CreateLargeTexture()
	{
		TextureSpecification specification;
		specification.Width = c_Width;
		specification.Height = c_Height;
		specification.Filter = TextureFilter::Nearest;
		specification.DebugName = "BenchmarkPixelTexture";
		Ref<PixelTexture> texture = PixelTexture::Create(specification);
		REQUIRE(texture);
		return texture;
	}

	// Uploads the changes of the texture and draws a frame with it. Gives back how long the
	// upload took, in milliseconds.
	double DrawFrame(TestCanvas& canvas, const Ref<PixelTexture>& texture)
	{
		const Timer timer;
		texture->UploadChanges();
		const double upload = timer.ElapsedMillis();

		SpriteParams sprite;
		sprite.Texture = texture;
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 64.0f, 64.0f }), sprite);
		Renderer2D::EndScene();
		Renderer::EndFrame();
		return upload;
	}

}

TEST_CASE_METHOD(GraphicsFixture, "Benchmark: a pixel texture that changes everywhere every frame", "[.][renderer][benchmark]")
{
	TestCanvas canvas(256);
	const Ref<PixelTexture> texture = CreateLargeTexture();

	// Opaque pixels are copied as they are; the others are premultiplied on the way.
	std::mt19937 random(7);
	std::vector<uint32_t> opaque((size_t)c_Width * c_Height);
	std::vector<uint32_t> translucent(opaque.size());
	for (size_t i = 0; i < opaque.size(); i++)
	{
		opaque[i] = random() | 0xFF000000u;
		translucent[i] = random();
	}

	for (const std::vector<uint32_t>* pixels : { &opaque, &translucent })
	{
		double set = 0.0;
		double upload = 0.0;
		const Timer total;
		for (uint32_t frame = 0; frame < c_Frames; frame++)
		{
			const Timer timer;
			texture->SetPixels(0, 0, c_Width, c_Height, pixels->data(), c_Width);
			set += timer.ElapsedMillis();
			upload += DrawFrame(canvas, texture);
		}
		const double frame = (double)total.ElapsedMillis() / c_Frames;
		Renderer::FlushAndWait();
		std::printf("%ux%u %s pixels set every frame: SetPixels %.3f ms, UploadChanges %.3f ms, the frame %.3f ms, %zu staging textures\n", c_Width, c_Height,
			pixels == &opaque ? "opaque" : "translucent", set / c_Frames, upload / c_Frames, frame, texture->GetStagingTextureCount());
	}
	CHECK(texture->GetStats().Texels == (uint64_t)c_Width * c_Height * c_Frames * 2);
}

TEST_CASE_METHOD(GraphicsFixture, "Benchmark: a pixel texture that changes in many small places", "[.][renderer][benchmark]")
{
	TestCanvas canvas(256);
	const Ref<PixelTexture> texture = CreateLargeTexture();

	std::mt19937 random(7);
	std::uniform_int_distribution<uint32_t> x(0, c_Width - 4);
	std::uniform_int_distribution<uint32_t> y(0, c_Height - 4);
	const std::vector<uint32_t> block(16, PixelTexture::ToPixel(204, 102, 51));

	for (const uint32_t changes : { 100u, 1000u, 10000u })
	{
		texture->ResetStats();
		double set = 0.0;
		double upload = 0.0;
		for (uint32_t frame = 0; frame < c_Frames; frame++)
		{
			const Timer timer;
			for (uint32_t change = 0; change < changes; change++)
				texture->SetPixels(x(random), y(random), 4, 4, block.data(), 4);
			set += timer.ElapsedMillis();
			upload += DrawFrame(canvas, texture);
		}
		Renderer::FlushAndWait();
		std::printf("%u changes of 4x4 texels a frame in %ux%u: SetPixels %.3f ms, UploadChanges %.3f ms, %.1f copies and %.0f texels a frame\n", changes, c_Width,
			c_Height, set / c_Frames, upload / c_Frames, (double)texture->GetStats().Regions / c_Frames, (double)texture->GetStats().Texels / c_Frames);
		CHECK(texture->GetStats().Uploads == c_Frames);
	}
}
