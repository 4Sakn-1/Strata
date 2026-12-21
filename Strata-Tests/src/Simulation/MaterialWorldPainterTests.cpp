#include "GraphicsTestUtils.h"
#include "Simulation/SimulationTestUtils.h"

#include <Strata/Renderer/PixelTexture.h>
#include <Strata/Renderer/Renderer2D.h>
#include <Strata/Simulation/MaterialWorld.h>
#include <Strata/Simulation/MaterialWorldPainter.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Ids = TestMaterialIds;

	constexpr uint32_t c_Mark = PixelTexture::ToPixel(255, 0, 255);

	Ref<PixelTexture> CreateTexture(uint32_t width, uint32_t height)
	{
		TextureSpecification specification;
		specification.Width = width;
		specification.Height = height;
		specification.Filter = TextureFilter::Nearest;
		specification.DebugName = "TestWorldPicture";
		Ref<PixelTexture> texture = PixelTexture::Create(specification);
		REQUIRE(texture);
		return texture;
	}

	// What a texture of @p width by @p height texels shows of a world from an origin on: the
	// colours of its cells, premultiplied, and nothing beyond its edges.
	std::vector<uint32_t> ExpectedPixels(const MaterialWorld& world, uint32_t width, uint32_t height, int32_t originX = 0, int32_t originY = 0)
	{
		const std::vector<uint32_t> cells = RenderWorld(world);
		std::vector<uint32_t> pixels((size_t)width * height, 0);
		for (uint32_t y = 0; y < height; y++)
		{
			for (uint32_t x = 0; x < width; x++)
			{
				const int64_t cellX = (int64_t)originX + x;
				const int64_t cellY = (int64_t)originY + y;
				if (cellX >= 0 && cellY >= 0 && cellX < world.GetWidth() && cellY < world.GetHeight())
					pixels[(size_t)y * width + x] = PixelTexture::Premultiply(cells[(size_t)cellY * world.GetWidth() + (size_t)cellX]);
			}
		}
		return pixels;
	}

	std::vector<uint32_t> TakePixels(const PixelTexture& texture)
	{
		const std::span<const uint32_t> pixels = texture.GetPixels();
		return { pixels.begin(), pixels.end() };
	}

	// A world of 100 by 80 cells in which nothing has moved yet: rock below, sand and water
	// above it.
	Scope<MaterialWorld> CreateLayeredWorld()
	{
		Scope<MaterialWorld> world = CreateTestWorld(100, 80);
		world->FillRect({ 0, 60, 100, 20 }, Ids::Rock);
		world->FillRect({ 10, 5, 60, 40 }, Ids::Sand);
		world->FillRect({ 30, 50, 40, 8 }, Ids::Water);
		return world;
	}

	// Draws @p texture as a sprite that covers @p canvas.
	void DrawTexture(TestCanvas& canvas, const Ref<Texture2D>& texture)
	{
		canvas.Clear({ 0.0f, 0.0f, 1.0f, 1.0f });
		SpriteParams sprite;
		sprite.Texture = texture;
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 64.0f, 64.0f }), sprite);
		Renderer2D::EndScene();
	}

	// The colour that a canvas of 64 pixels shows for the texel at @p x, @p y of a texture of
	// 64 by 64 texels that DrawTexture drew.
	glm::ivec4 TexelColor(const Image& image, uint32_t x, uint32_t y)
	{
		return PixelAt(image, -32.0f + (float)x + 0.5f, 32.0f - (float)y - 0.5f);
	}

}

TEST_CASE("A painter draws a whole world first and then what changed", "[simulation][material-world-painter]")
{
	// Twelve chunks, in which sand and water fall and steam rises.
	Scope<MaterialWorld> world = CreateTestWorld(200, 150);
	world->FillRect({ 0, 140, 200, 10 }, Ids::Rock);
	world->FillRect({ 20, 10, 60, 30 }, Ids::Sand);
	world->FillRect({ 110, 20, 50, 20 }, Ids::Water);
	world->FillRect({ 90, 120, 20, 10 }, Ids::Steam);

	const Ref<PixelTexture> texture = CreateTexture(200, 150);
	MaterialWorldPainter painter(*world);
	CHECK(painter.GetPaintedTexels() == 0);

	painter.Paint(texture);
	CHECK(painter.GetPaintedTexels() == 200 * 150);
	CHECK(TakePixels(*texture) == ExpectedPixels(*world, 200, 150));

	// Nothing changed since: nothing is drawn.
	painter.Paint(texture);
	CHECK(painter.GetPaintedTexels() == 0);

	// While the world moves, the texture shows it as it is for the price of the parts that
	// changed: never the rock, which lies still.
	uint64_t mostPainted = 0;
	uint64_t leastPainted = 200 * 150;
	for (int32_t step = 0; step < 60; step++)
	{
		world->Step();
		painter.Paint(texture);
		mostPainted = std::max(mostPainted, painter.GetPaintedTexels());
		leastPainted = std::min(leastPainted, painter.GetPaintedTexels());
		INFO("Step " << step);
		REQUIRE(TakePixels(*texture) == ExpectedPixels(*world, 200, 150));
	}
	CHECK(leastPainted > 0);
	CHECK(mostPainted <= 200 * 140);
}

TEST_CASE("A painter draws no more than the rectangles around what changed", "[simulation][material-world-painter]")
{
	Scope<MaterialWorld> world = CreateTestWorld(200, 150);
	world->FillRect({ 0, 100, 200, 50 }, Ids::Rock);
	const Ref<PixelTexture> texture = CreateTexture(200, 150);
	MaterialWorldPainter painter(*world);
	painter.Paint(texture);

	// One cell costs one texel.
	world->SetCell(70, 120, Ids::Dirt);
	painter.Paint(texture);
	CHECK(painter.GetPaintedTexels() == 1);
	CHECK(TakePixels(*texture) == ExpectedPixels(*world, 200, 150));

	// Cells of two chunks cost the rectangle around those of each: four by three texels in
	// one, and one texel in the other.
	world->SetCell(10, 110, Ids::Dirt);
	world->SetCell(13, 112, Ids::Dirt);
	world->SetCell(130, 140, Ids::Dirt);
	painter.Paint(texture);
	CHECK(painter.GetPaintedTexels() == 13);
	CHECK(TakePixels(*texture) == ExpectedPixels(*world, 200, 150));

	// A cell that is written as it is costs nothing.
	world->SetCell(70, 120, Ids::Dirt);
	painter.Paint(texture);
	CHECK(painter.GetPaintedTexels() == 0);

	// Of a block that is damaged, the cells that broke cost theirs: here the one of dirt.
	CHECK(world->DamageRect({ 64, 112, 16, 16 }, 255) == 1);
	painter.Paint(texture);
	CHECK(painter.GetPaintedTexels() == 1);
	CHECK(TakePixels(*texture) == ExpectedPixels(*world, 200, 150));
}

TEST_CASE("A painter shows as much of a world as its texture has texels, from an origin on", "[simulation][material-world-painter]")
{
	Scope<MaterialWorld> world = CreateLayeredWorld();
	MaterialWorldPainter painter(*world);
	const Ref<PixelTexture> texture = CreateTexture(64, 48);

	SECTION("a part of the world")
	{
		// The cells from 20, 10 to 83, 57.
		painter.Paint(texture, 20, 10);
		CHECK(painter.GetPaintedTexels() == 64 * 48);
		CHECK(TakePixels(*texture) == ExpectedPixels(*world, 64, 48, 20, 10));

		// What changes outside of that part is not drawn,
		world->SetCell(5, 30, Ids::Dirt);
		world->SetCell(90, 30, Ids::Dirt);
		world->SetCell(40, 70, Ids::Dirt);
		painter.Paint(texture, 20, 10);
		CHECK(painter.GetPaintedTexels() == 0);

		// and of what changes across its edge, the part inside is: four of ten columns.
		world->FillRect({ 80, 50, 10, 2 }, Ids::Dirt);
		painter.Paint(texture, 20, 10);
		CHECK(painter.GetPaintedTexels() == 4 * 2);
		CHECK(TakePixels(*texture) == ExpectedPixels(*world, 64, 48, 20, 10));

		// From another origin, everything is drawn again.
		painter.Paint(texture, 21, 10);
		CHECK(painter.GetPaintedTexels() == 64 * 48);
		CHECK(TakePixels(*texture) == ExpectedPixels(*world, 64, 48, 21, 10));
		painter.Paint(texture, 21, 9);
		CHECK(painter.GetPaintedTexels() == 64 * 48);
		CHECK(TakePixels(*texture) == ExpectedPixels(*world, 64, 48, 21, 9));
	}

	SECTION("a part across the edges of the world")
	{
		// What the texture held where there are no cells is gone.
		texture->Fill(c_Mark);
		painter.Paint(texture, -10, -5);
		CHECK(painter.GetPaintedTexels() == 54 * 43);
		CHECK(texture->GetPixel(0, 0) == 0);
		CHECK(texture->GetPixel(9, 47) == 0);
		CHECK(TakePixels(*texture) == ExpectedPixels(*world, 64, 48, -10, -5));

		texture->Fill(c_Mark);
		painter.Paint(texture, 60, 50);
		CHECK(painter.GetPaintedTexels() == 40 * 30);
		CHECK(texture->GetPixel(63, 47) == 0);
		CHECK(TakePixels(*texture) == ExpectedPixels(*world, 64, 48, 60, 50));

		// Changes are drawn where the texture shows them.
		world->FillRect({ 95, 75, 5, 5 }, Ids::Sand);
		painter.Paint(texture, 60, 50);
		CHECK(painter.GetPaintedTexels() == 5 * 5);
		CHECK(TakePixels(*texture) == ExpectedPixels(*world, 64, 48, 60, 50));
	}

	SECTION("no part of the world")
	{
		const std::vector<uint32_t> nothing(64 * 48, 0);
		constexpr int32_t c_Farthest = (int32_t)MaterialWorld::MaxSize;

		texture->Fill(c_Mark);
		painter.Paint(texture, 100, 0);
		CHECK(painter.GetPaintedTexels() == 0);
		CHECK(TakePixels(*texture) == nothing);

		texture->Fill(c_Mark);
		painter.Paint(texture, -64, -48);
		CHECK(TakePixels(*texture) == nothing);

		texture->Fill(c_Mark);
		painter.Paint(texture, -c_Farthest, c_Farthest);
		CHECK(painter.GetPaintedTexels() == 0);
		CHECK(TakePixels(*texture) == nothing);
	}

	SECTION("a world smaller than the texture")
	{
		const Ref<PixelTexture> large = CreateTexture(128, 96);
		large->Fill(c_Mark);
		painter.Paint(large);
		CHECK(painter.GetPaintedTexels() == 100 * 80);
		CHECK(large->GetPixel(100, 0) == 0);
		CHECK(large->GetPixel(127, 95) == 0);
		CHECK(TakePixels(*large) == ExpectedPixels(*world, 128, 96));
	}
}

TEST_CASE("A painter draws everything again for another texture and when it is told to", "[simulation][material-world-painter]")
{
	Scope<MaterialWorld> world = CreateTestWorld(64, 64);
	world->FillRect({ 0, 32, 64, 32 }, Ids::Rock);
	MaterialWorldPainter painter(*world);
	Ref<PixelTexture> first = CreateTexture(64, 64);
	const Ref<PixelTexture> second = CreateTexture(64, 64);

	painter.Paint(first);
	painter.Paint(second);
	CHECK(painter.GetPaintedTexels() == 64 * 64);
	CHECK(TakePixels(*second) == ExpectedPixels(*world, 64, 64));

	// A texture that was not the last to be painted may have missed changes.
	world->SetCell(3, 3, Ids::Sand);
	painter.Paint(second);
	CHECK(painter.GetPaintedTexels() == 1);
	painter.Paint(first);
	CHECK(painter.GetPaintedTexels() == 64 * 64);
	CHECK(TakePixels(*first) == ExpectedPixels(*world, 64, 64));

	// What code draws into the texture itself stays where the world does not change,
	first->Fill(10, 40, 4, 4, c_Mark);
	world->SetCell(11, 41, Ids::Dirt);
	painter.Paint(first);
	CHECK(painter.GetPaintedTexels() == 1);
	CHECK(first->GetPixel(10, 40) == c_Mark);
	CHECK(first->GetPixel(11, 41) == ExpectedPixels(*world, 64, 64)[41 * 64 + 11]);

	// until the painter hears that the texture is not as it left it.
	painter.Invalidate();
	painter.Paint(first);
	CHECK(painter.GetPaintedTexels() == 64 * 64);
	CHECK(TakePixels(*first) == ExpectedPixels(*world, 64, 64));

	// A texture that is gone is not taken for the one that comes after it.
	first.reset();
	const Ref<PixelTexture> third = CreateTexture(64, 64);
	painter.Paint(third);
	CHECK(painter.GetPaintedTexels() == 64 * 64);
	CHECK(TakePixels(*third) == ExpectedPixels(*world, 64, 64));
}

TEST_CASE("A painter premultiplies the colours of materials that are not opaque", "[simulation][material-world-painter]")
{
	MaterialTable table;
	MaterialDefinition definition;
	definition.Kind = MaterialKind::Solid;
	definition.Name = "Glass";
	definition.Color = { 1.0f, 0.5f, 0.25f, 0.5f };
	const MaterialId glass = table.Add(definition);
	definition.Name = "Stone";
	definition.Color = { 0.2f, 0.4f, 0.6f, 1.0f };
	const MaterialId stone = table.Add(definition);
	definition.Name = "Air that counts";
	definition.Color = { 1.0f, 1.0f, 1.0f, 0.0f };
	const MaterialId air = table.Add(definition);

	MaterialWorldSpecification specification;
	specification.Width = 8;
	specification.Height = 4;
	Scope<MaterialWorld> world = MaterialWorld::Create(specification, table);
	world->SetCell(1, 1, glass);
	world->SetCell(2, 1, stone);
	world->SetCell(3, 1, air);

	const Ref<PixelTexture> texture = CreateTexture(8, 4);
	MaterialWorldPainter painter(*world);
	painter.Paint(texture);

	// Half of the colour of the glass, with its alpha as it is.
	const uint32_t straight = PixelTexture::ToPixel(255, 128, 64, 128);
	CHECK(texture->GetPixel(1, 1) == PixelTexture::Premultiply(straight));
	CHECK(texture->GetPixel(1, 1) != straight);
	CHECK(texture->GetPixel(1, 1) >> 24 == 128);
	CHECK(texture->GetPixel(2, 1) == PixelTexture::ToPixel(51, 102, 153, 255));
	// A material that cannot be seen leaves no colour behind.
	CHECK(texture->GetPixel(3, 1) == 0);
	CHECK(texture->GetPixel(0, 0) == 0);
}

TEST_CASE("A painter that cannot paint leaves the changes to the next time", "[simulation][material-world-painter]")
{
	constexpr int32_t c_TooFar = (int32_t)MaterialWorld::MaxSize + 1;
	Scope<MaterialWorld> world = CreateTestWorld(64, 64);
	const Ref<PixelTexture> texture = CreateTexture(64, 64);
	MaterialWorldPainter painter(*world);
	painter.Paint(texture);

	world->SetCell(20, 20, Ids::Rock);
	CHECK_THROWS_AS(painter.Paint(nullptr), AssertionException);
	CHECK_THROWS_AS(painter.Paint(texture, c_TooFar, 0), AssertionException);
	CHECK_THROWS_AS(painter.Paint(texture, 0, -c_TooFar), AssertionException);
	CHECK(painter.GetPaintedTexels() == 0);
	CHECK(texture->GetPixel(20, 20) == 0);

	painter.Paint(texture);
	CHECK(painter.GetPaintedTexels() == 1);
	CHECK(TakePixels(*texture) == ExpectedPixels(*world, 64, 64));
}

TEST_CASE_METHOD(GraphicsFixture, "A painted world costs the upload of what changed", "[simulation][material-world-painter][renderer]")
{
	MaterialTable table;
	MaterialDefinition definition;
	definition.Kind = MaterialKind::Solid;
	definition.Name = "Red";
	definition.Color = { 1.0f, 0.0f, 0.0f, 1.0f };
	const MaterialId red = table.Add(definition);
	definition.Kind = MaterialKind::Powder;
	definition.Name = "Green";
	definition.Color = { 0.0f, 1.0f, 0.0f, 1.0f };
	const MaterialId green = table.Add(definition);

	MaterialWorldSpecification specification;
	specification.Width = 64;
	specification.Height = 64;
	Scope<MaterialWorld> world = MaterialWorld::Create(specification, table);
	world->FillRect({ 0, 48, 64, 16 }, red);

	TestCanvas canvas;
	const Ref<PixelTexture> texture = CreateTexture(64, 64);
	MaterialWorldPainter painter(*world);

	// The first picture is all of the texture.
	painter.Paint(texture);
	DrawTexture(canvas, texture);
	CHECK(texture->GetStats().Uploads == 1);
	CHECK(texture->GetStats().Texels == 64 * 64);
	{
		const Image image = canvas.Capture("MaterialWorldPainter-Whole");
		CHECK(TexelColor(image, 0, 48) == glm::ivec4(255, 0, 0, 255));
		CHECK(TexelColor(image, 63, 63) == glm::ivec4(255, 0, 0, 255));
		CHECK(TexelColor(image, 30, 47) == glm::ivec4(0, 0, 255, 255));
	}

	// A frame in which nothing changed uploads nothing.
	texture->ResetStats();
	painter.Paint(texture);
	DrawTexture(canvas, texture);
	CHECK(texture->GetStats().Uploads == 0);

	// A grain of sand that falls costs the two texels it leaves and enters.
	world->SetCell(30, 10, green);
	painter.Paint(texture);
	DrawTexture(canvas, texture);
	CHECK(texture->GetStats().Texels == 1);
	for (int32_t step = 1; step <= 5; step++)
	{
		texture->ResetStats();
		world->Step();
		painter.Paint(texture);
		DrawTexture(canvas, texture);
		INFO("Step " << step);
		CHECK(texture->GetStats().Uploads == 1);
		CHECK(texture->GetStats().Regions == 1);
		CHECK(texture->GetStats().Texels == 2);
	}
	const Image image = canvas.Capture("MaterialWorldPainter-Grain");
	CHECK(TexelColor(image, 30, 15) == glm::ivec4(0, 255, 0, 255));
	CHECK(TexelColor(image, 30, 14) == glm::ivec4(0, 0, 255, 255));
	CHECK(TexelColor(image, 30, 10) == glm::ivec4(0, 0, 255, 255));
	CHECK(TexelColor(image, 30, 48) == glm::ivec4(255, 0, 0, 255));
}
