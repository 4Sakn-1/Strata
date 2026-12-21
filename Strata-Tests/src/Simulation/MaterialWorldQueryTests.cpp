#include "TestUtils.h"
#include "Simulation/SimulationTestUtils.h"

#include <Strata/Simulation/MaterialWorld.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <set>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Approx;

namespace {

	using Ids = TestMaterialIds;

	// Terrain of rock with caves, sand lying on it and water in its hollows.
	void BuildTerrain(MaterialWorld& world)
	{
		const int32_t width = (int32_t)world.GetWidth();
		const int32_t height = (int32_t)world.GetHeight();
		for (int32_t x = 0; x < width; x++)
		{
			const int32_t surface = height / 2 + (int32_t)(10.0 * std::sin(x * 0.07) + 5.0 * std::sin(x * 0.23));
			world.FillRect({ x, surface, 1, height - surface }, Ids::Rock);
			world.FillRect({ x, surface - 3, 1, 3 }, (x / 9) % 2 == 0 ? Ids::Sand : Ids::Water);
		}
		world.FillCircle(width / 3, height * 3 / 4, 9, 0);
		world.FillCircle(width * 2 / 3, height * 4 / 5, 6, Ids::Dirt);
		world.FillRect({ width / 2, height * 3 / 5, 12, 5 }, 0);
	}

	// Checks that @p rects cover each blocking cell of @p region exactly once and nothing else.
	void CheckCover(const MaterialWorld& world, const CellRect& region, const std::vector<CellRect>& rects)
	{
		std::vector<uint8_t> covered((size_t)region.Width * region.Height, 0);
		for (const CellRect& rect : rects)
		{
			REQUIRE_FALSE(rect.IsEmpty());
			REQUIRE(rect.Intersect(region) == rect);
			for (int32_t y = rect.Y; y < rect.Y + rect.Height; y++)
			{
				for (int32_t x = rect.X; x < rect.X + rect.Width; x++)
					covered[(size_t)(y - region.Y) * region.Width + (size_t)(x - region.X)]++;
			}
		}

		uint64_t wrong = 0;
		for (int32_t y = region.Y; y < region.Y + region.Height; y++)
		{
			for (int32_t x = region.X; x < region.X + region.Width; x++)
			{
				const uint8_t expected = world.IsBlocking(x, y) ? 1 : 0;
				wrong += covered[(size_t)(y - region.Y) * region.Width + (size_t)(x - region.X)] != expected ? 1 : 0;
			}
		}
		CHECK(wrong == 0);
	}

	uint8_t ExpectedChannel(float channel, float factor)
	{
		return (uint8_t)std::lround(std::clamp(channel * factor, 0.0f, 1.0f) * 255.0f);
	}

}

TEST_CASE("Solids and powders block, liquids and gases do not", "[simulation][material-world][queries]")
{
	Scope<MaterialWorld> world = CreateTestWorld(16, 16);
	world->SetCell(1, 1, Ids::Rock);
	world->SetCell(2, 1, Ids::Sand);
	world->SetCell(3, 1, Ids::Dirt);
	world->SetCell(4, 1, Ids::Water);
	world->SetCell(5, 1, Ids::Steam);

	CHECK(world->IsBlocking(1, 1));
	CHECK(world->IsBlocking(2, 1));
	CHECK(world->IsBlocking(3, 1));
	CHECK_FALSE(world->IsBlocking(4, 1));
	CHECK_FALSE(world->IsBlocking(5, 1));
	CHECK_FALSE(world->IsBlocking(6, 1));
	CHECK_FALSE(world->IsBlocking(-1, 1));
	CHECK_FALSE(world->IsBlocking(1, 16));

	CHECK(world->AnyBlockingInRect({ 0, 0, 2, 2 }));
	CHECK_FALSE(world->AnyBlockingInRect({ 4, 0, 4, 4 }));
	CHECK_FALSE(world->AnyBlockingInRect({ -5, -5, 3, 3 }));
	CHECK_FALSE(world->AnyBlockingInRect({ 1, 1, 0, 5 }));

	const CellRect row = { 0, 1, 16, 1 };
	CHECK(world->CountInRect(row, MaterialKindBit(MaterialKind::Solid)) == 2);
	CHECK(world->CountInRect(row, MaterialKindBit(MaterialKind::Powder)) == 1);
	CHECK(world->CountInRect(row, MaterialKindBit(MaterialKind::Liquid) | MaterialKindBit(MaterialKind::Gas)) == 2);
	CHECK(world->CountInRect(row, MaterialKindBit(MaterialKind::Empty)) == 11);
	// Unallocated parts of the world are empty cells as well.
	Scope<MaterialWorld> large = CreateTestWorld(300, 300);
	large->SetCell(299, 299, Ids::Rock);
	CHECK(large->CountInRect({ -10, -10, 400, 400 }, MaterialKindBit(MaterialKind::Empty)) == 300 * 300 - 1);
	CHECK(large->CountInRect({ 0, 0, 300, 300 }, MaterialKindBit(MaterialKind::Solid)) == 1);
	CHECK(large->GetAllocatedChunkCount() == 1);
}

TEST_CASE("Rays stop at the first blocking cell", "[simulation][material-world][queries]")
{
	Scope<MaterialWorld> world = CreateTestWorld(32, 32);
	world->SetCell(10, 5, Ids::Rock);
	world->SetCell(6, 5, Ids::Water);

	// Water does not stop the ray; the left side of the rock does.
	std::optional<MaterialRayHit> hit = world->RayCast({ 0.5f, 5.5f }, { 20.5f, 5.5f });
	REQUIRE(hit.has_value());
	CHECK(hit->Cell == glm::ivec2(10, 5));
	CHECK(hit->Point.x == Approx(10.0f));
	CHECK(hit->Point.y == Approx(5.5f));
	CHECK(hit->Normal == glm::vec2(-1.0f, 0.0f));
	CHECK(hit->Distance == Approx(9.5f));

	// Down onto its top side.
	hit = world->RayCast({ 10.5f, 0.5f }, { 10.5f, 20.0f });
	REQUIRE(hit.has_value());
	CHECK(hit->Cell == glm::ivec2(10, 5));
	CHECK(hit->Point.y == Approx(5.0f));
	CHECK(hit->Normal == glm::vec2(0.0f, -1.0f));
	CHECK(hit->Distance == Approx(4.5f));

	// Diagonally from below right onto its right side: the ray (14.5, 9) to (8.5, 3) crosses
	// x = 11 at y = 5.5.
	hit = world->RayCast({ 14.5f, 9.0f }, { 8.5f, 3.0f });
	REQUIRE(hit.has_value());
	CHECK(hit->Cell == glm::ivec2(10, 5));
	CHECK(hit->Point.x == Approx(11.0f));
	CHECK(hit->Point.y == Approx(5.5f));
	CHECK(hit->Normal == glm::vec2(1.0f, 0.0f));
	CHECK(hit->Distance == Approx(3.5f * std::sqrt(2.0f)));

	// Short of it, past it and beside it, nothing.
	CHECK_FALSE(world->RayCast({ 0.5f, 5.5f }, { 9.5f, 5.5f }).has_value());
	CHECK_FALSE(world->RayCast({ 11.5f, 5.5f }, { 30.0f, 5.5f }).has_value());
	CHECK_FALSE(world->RayCast({ 0.5f, 6.5f }, { 30.0f, 6.5f }).has_value());

	// From within it: there at once, from no side.
	hit = world->RayCast({ 10.25f, 5.75f }, { 0.0f, 0.0f });
	REQUIRE(hit.has_value());
	CHECK(hit->Cell == glm::ivec2(10, 5));
	CHECK(hit->Distance == 0.0f);
	CHECK(hit->Normal == glm::vec2(0.0f, 0.0f));
	CHECK(world->RayCast({ 10.5f, 5.5f }, { 10.5f, 5.5f }).has_value());
	CHECK_FALSE(world->RayCast({ 3.5f, 3.5f }, { 3.5f, 3.5f }).has_value());

	// From outside of the world, it begins where it enters the world.
	world->SetCell(0, 20, Ids::Rock);
	hit = world->RayCast({ -5.0f, 20.5f }, { 20.0f, 20.5f });
	REQUIRE(hit.has_value());
	CHECK(hit->Cell == glm::ivec2(0, 20));
	CHECK(hit->Normal == glm::vec2(-1.0f, 0.0f));
	CHECK(hit->Distance == Approx(5.0f));
	hit = world->RayCast({ -5.0f, 5.5f }, { 40.0f, 5.5f });
	REQUIRE(hit.has_value());
	CHECK(hit->Distance == Approx(15.0f));
	CHECK_FALSE(world->RayCast({ -5.0f, -5.0f }, { -1.0f, 40.0f }).has_value());
	CHECK_FALSE(world->RayCast({ 40.0f, 5.5f }, { 50.0f, 5.5f }).has_value());

	constexpr float c_NotANumber = std::numeric_limits<float>::quiet_NaN();
	CHECK_THROWS_AS(world->RayCast({ c_NotANumber, 0.0f }, { 1.0f, 1.0f }), AssertionException);
	CHECK_THROWS_AS(world->RayCast({ 0.0f, 0.0f }, { std::numeric_limits<float>::infinity(), 1.0f }), AssertionException);
}

TEST_CASE("Rays treat the right and bottom edges of the world as outside of it", "[simulation][material-world][queries]")
{
	Scope<MaterialWorld> world = CreateTestWorld(32, 16);
	world->SetCell(31, 10, Ids::Rock);
	world->SetCell(4, 15, Ids::Rock);
	world->SetCell(31, 15, Ids::Rock);
	world->SetCell(0, 0, Ids::Rock);

	// From the right or bottom edge outwards, the ray never enters the cells along it.
	CHECK_FALSE(world->RayCast({ 32.0f, 10.5f }, { 40.0f, 10.5f }).has_value());
	CHECK_FALSE(world->RayCast({ 32.0f, 10.5f }, { 40.0f, 12.5f }).has_value());
	CHECK_FALSE(world->RayCast({ 4.5f, 16.0f }, { 4.5f, 20.0f }).has_value());
	CHECK_FALSE(world->RayCast({ 32.0f, 10.5f }, { 32.0f, 2.5f }).has_value());

	// Inwards, it enters the last cell through its right or bottom side at once.
	std::optional<MaterialRayHit> hit = world->RayCast({ 32.0f, 10.5f }, { 20.0f, 10.5f });
	REQUIRE(hit.has_value());
	CHECK(hit->Cell == glm::ivec2(31, 10));
	CHECK(hit->Point == glm::vec2(32.0f, 10.5f));
	CHECK(hit->Normal == glm::vec2(1.0f, 0.0f));
	CHECK(hit->Distance == 0.0f);
	hit = world->RayCast({ 32.0f, 10.5f }, { 28.0f, 6.5f });
	REQUIRE(hit.has_value());
	CHECK(hit->Cell == glm::ivec2(31, 10));
	CHECK(hit->Normal == glm::vec2(1.0f, 0.0f));
	CHECK(hit->Distance == 0.0f);
	hit = world->RayCast({ 4.5f, 16.0f }, { 4.5f, 0.0f });
	REQUIRE(hit.has_value());
	CHECK(hit->Cell == glm::ivec2(4, 15));
	CHECK(hit->Point == glm::vec2(4.5f, 16.0f));
	CHECK(hit->Normal == glm::vec2(0.0f, 1.0f));
	CHECK(hit->Distance == 0.0f);

	// A ray that touches the bottom right corner of the world, in either direction, meets
	// no cell: the corner is beyond the bottom edge. The top left corner is in the cell there.
	CHECK_FALSE(world->RayCast({ 34.0f, 14.0f }, { 30.0f, 18.0f }).has_value());
	CHECK_FALSE(world->RayCast({ 30.0f, 18.0f }, { 34.0f, 14.0f }).has_value());
	hit = world->RayCast({ -2.0f, 2.0f }, { 2.0f, -2.0f });
	REQUIRE(hit.has_value());
	CHECK(hit->Cell == glm::ivec2(0, 0));
	CHECK(hit->Point == glm::vec2(0.0f, 0.0f));
	CHECK(hit->Normal == glm::vec2(-1.0f, 0.0f));
	CHECK(hit->Distance == Approx(2.0f * std::sqrt(2.0f)));
}

TEST_CASE("Rays from far away enter the world where they cross its edge", "[simulation][material-world][queries]")
{
	Scope<MaterialWorld> world = CreateTestWorld(96, 64);
	world->FillRect({ 0, 61, 96, 1 }, Ids::Rock);

	// So far away that the start and the way to the world cancel out in a sum, which would
	// put the entry at the left edge of the world rather than at its right edge.
	std::optional<MaterialRayHit> hit = world->RayCast({ 3.0e38f, 61.5f }, { -3.0e38f, 61.5f });
	REQUIRE(hit.has_value());
	CHECK(hit->Cell == glm::ivec2(95, 61));
	CHECK(hit->Point == glm::vec2(96.0f, 61.5f));
	CHECK(hit->Normal == glm::vec2(1.0f, 0.0f));
	CHECK(hit->Distance == Approx(3.0e38f));

	// The same holds for the border of a cell that the ray reaches later on.
	hit = world->RayCast({ 10.5f, -3.0e38f }, { 10.5f, 3.0e38f });
	REQUIRE(hit.has_value());
	CHECK(hit->Cell == glm::ivec2(10, 61));
	CHECK(hit->Point == glm::vec2(10.5f, 61.0f));
	CHECK(hit->Normal == glm::vec2(0.0f, -1.0f));
	CHECK(hit->Distance == Approx(3.0e38f));
}

TEST_CASE("Collision rectangles cover exactly the blocking cells", "[simulation][material-world][queries]")
{
	Scope<MaterialWorld> world = CreateTestWorld(200, 150, 3);
	BuildTerrain(*world);

	const CellRect everything = { 0, 0, 200, 150 };
	std::vector<CellRect> rects;
	world->GetCollisionRects(everything, rects);
	CheckCover(*world, everything, rects);
	const uint64_t blocking = world->CountInRect(everything, MaterialKindBit(MaterialKind::Solid) | MaterialKindBit(MaterialKind::Powder));
	CHECK(rects.size() * 10 < blocking);

	// A part of the world is covered by the parts of the rectangles within it.
	const CellRect part = { 37, 61, 90, 47 };
	world->GetCollisionRects(part, rects);
	CheckCover(*world, part, rects);

	// After steps, in which sand falls into the caves, and changes, the rectangles follow.
	for (int32_t step = 0; step < 40; step++)
		world->Step();
	world->FillCircle(150, 100, 7, 0);
	world->SetCell(5, 5, Ids::Rock);
	world->GetCollisionRects(everything, rects);
	CheckCover(*world, everything, rects);

	// Nothing outside of the world.
	world->GetCollisionRects({ -50, -50, 20, 20 }, rects);
	CHECK(rects.empty());
}

TEST_CASE("Collision rectangles of solid chunks are one a chunk", "[simulation][material-world][queries]")
{
	Scope<MaterialWorld> world = CreateTestWorld(100, 100);
	world->FillRect({ 0, 0, 100, 100 }, Ids::Rock);
	std::vector<CellRect> rects;
	world->GetCollisionRects({ 0, 0, 100, 100 }, rects);
	std::sort(rects.begin(), rects.end(), [](const CellRect& a, const CellRect& b) { return std::make_pair(a.Y, a.X) < std::make_pair(b.Y, b.X); });
	REQUIRE(rects.size() == 4);
	CHECK(rects[0] == CellRect{ 0, 0, 64, 64 });
	CHECK(rects[1] == CellRect{ 64, 0, 36, 64 });
	CHECK(rects[2] == CellRect{ 0, 64, 64, 36 });
	CHECK(rects[3] == CellRect{ 64, 64, 36, 36 });

	world->FillRect({ 0, 0, 100, 100 }, Ids::Water);
	world->GetCollisionRects({ 0, 0, 100, 100 }, rects);
	CHECK(rects.empty());
}

TEST_CASE("Cells are drawn in the colours of their materials", "[simulation][material-world][rendering]")
{
	MaterialTable table;
	MaterialDefinition red;
	red.Name = "Red";
	red.Kind = MaterialKind::Solid;
	red.Color = { 1.0f, 0.0f, 0.0f, 1.0f };
	const MaterialId redId = table.Add(red);
	MaterialDefinition mud;
	mud.Name = "Mud";
	mud.Kind = MaterialKind::Powder;
	mud.Color = { 0.4f, 0.3f, 0.2f, 0.5f };
	mud.ColorVariation = 0.5f;
	const MaterialId mudId = table.Add(mud);

	MaterialWorldSpecification specification;
	specification.Width = 100;
	specification.Height = 80;
	Scope<MaterialWorld> world = MaterialWorld::Create(specification, table);
	world->SetCell(2, 1, redId);
	world->FillRect({ 60, 70, 30, 10 }, mudId);

	// A region across four chunks, two of which are not allocated, into rows with room to
	// spare, which stays as it was.
	const CellRect region = { 1, 0, 90, 80 };
	constexpr uint32_t c_Stride = 96;
	constexpr uint32_t c_Untouched = 0xdeadbeef;
	std::vector<uint32_t> pixels((size_t)c_Stride * region.Height, c_Untouched);
	world->RenderRegion(region, pixels.data(), c_Stride);

	auto pixel = [&](int32_t x, int32_t y)
	{
		uint8_t bytes[4];
		std::memcpy(bytes, &pixels[(size_t)(y - region.Y) * c_Stride + (size_t)(x - region.X)], sizeof(bytes));
		return std::vector<uint8_t>(bytes, bytes + 4);
	};
	CHECK(pixel(2, 1) == std::vector<uint8_t>{ 255, 0, 0, 255 });
	CHECK(pixel(3, 1) == std::vector<uint8_t>{ 0, 0, 0, 0 });
	CHECK(pixel(70, 20) == std::vector<uint8_t>{ 0, 0, 0, 0 });
	for (int32_t x = 60; x < 90; x += 7)
	{
		const MaterialCell cell = world->GetCell(x, 75);
		const float factor = 1.0f + 0.5f * (2.0f * cell.Shade / (MaterialCell::ShadeCount - 1) - 1.0f);
		CHECK(pixel(x, 75) == std::vector<uint8_t>{ ExpectedChannel(0.4f, factor), ExpectedChannel(0.3f, factor), ExpectedChannel(0.2f, factor), 128 });
	}
	for (int32_t y = 0; y < region.Height; y++)
	{
		for (uint32_t x = (uint32_t)region.Width; x < c_Stride; x++)
			CHECK(pixels[(size_t)y * c_Stride + x] == c_Untouched);
	}

	// Shades differ from cell to cell, and the same cell keeps its shade.
	std::set<uint8_t> shades;
	for (int32_t x = 60; x < 90; x++)
		shades.insert(world->GetCell(x, 75).Shade);
	CHECK(shades.size() > 4);

	CHECK_THROWS_AS(world->RenderRegion({ 0, 0, 101, 10 }, pixels.data(), c_Stride * 2), AssertionException);
	CHECK_THROWS_AS(world->RenderRegion({ -1, 0, 10, 10 }, pixels.data(), c_Stride), AssertionException);
	CHECK_THROWS_AS(world->RenderRegion({ 0, 0, 0, 10 }, pixels.data(), c_Stride), AssertionException);
	CHECK_THROWS_AS(world->RenderRegion({ 0, 0, 10, 10 }, nullptr, c_Stride), AssertionException);
	CHECK_THROWS_AS(world->RenderRegion({ 0, 0, 10, 10 }, pixels.data(), 9), AssertionException);
}

TEST_CASE("Changed regions cover every cell that looks different", "[simulation][material-world][rendering]")
{
	Scope<MaterialWorld> world = CreateTestWorld(200, 150, 8, 4);
	std::vector<CellRect> regions;
	world->TakeChangedRegions(regions);
	CHECK(regions.empty());

	BuildTerrain(*world);
	world->FillRect({ 20, 0, 160, 20 }, Ids::Sand);
	world->FillRect({ 100, 20, 60, 10 }, Ids::Water);
	world->FillRect({ 30, 40, 20, 10 }, Ids::Steam);

	std::vector<uint32_t> before(RenderWorld(*world).size(), 0);
	for (int32_t step = 0; step <= 150; step++)
	{
		if (step > 0)
			world->Step();
		if (step == 75)
			world->Damage(100, 100, 12, 255);
		const std::vector<uint32_t> after = RenderWorld(*world);
		world->TakeChangedRegions(regions);

		std::set<uint32_t> chunks;
		for (const CellRect& region : regions)
		{
			CHECK(region.Intersect({ 0, 0, 200, 150 }) == region);
			CHECK_FALSE(region.IsEmpty());
			// One a chunk.
			CHECK(region.X / 64 == (region.X + region.Width - 1) / 64);
			CHECK(region.Y / 64 == (region.Y + region.Height - 1) / 64);
			CHECK(chunks.insert((uint32_t)(region.Y / 64 * 4 + region.X / 64)).second);
		}

		uint64_t uncovered = 0;
		for (int32_t y = 0; y < 150; y++)
		{
			for (int32_t x = 0; x < 200; x++)
			{
				const size_t index = (size_t)y * 200 + (size_t)x;
				if (before[index] != after[index] && std::none_of(regions.begin(), regions.end(), [&](const CellRect& region) { return region.Contains(x, y); }))
					uncovered++;
			}
		}
		INFO("Step " << step);
		CHECK(uncovered == 0);
		before = after;
	}

	world->TakeChangedRegions(regions);
	CHECK(regions.empty());
}
