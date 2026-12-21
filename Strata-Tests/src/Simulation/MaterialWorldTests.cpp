#include "TestUtils.h"
#include "Simulation/SimulationTestUtils.h"

#include <Strata/Simulation/MaterialWorld.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <thread>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Ids = TestMaterialIds;

	// A basin of rock: a floor along the bottom row and walls along the left and right columns.
	void BuildBasin(MaterialWorld& world)
	{
		const int32_t width = (int32_t)world.GetWidth();
		const int32_t height = (int32_t)world.GetHeight();
		world.FillRect({ 0, height - 1, width, 1 }, Ids::Rock);
		world.FillRect({ 0, 0, 1, height }, Ids::Rock);
		world.FillRect({ width - 1, 0, 1, height }, Ids::Rock);
	}

	// Fills the cells of @p rect with a mix of materials and leaves some empty, the same for
	// the same @p seed.
	void FillBusy(MaterialWorld& world, const CellRect& rect, uint32_t seed)
	{
		constexpr std::array<MaterialId, 8> c_Choices = { 0, 0, Ids::Sand, Ids::Water, Ids::Oil, Ids::Steam, Ids::DirtPowder, Ids::Rock };
		uint32_t state = seed * 2654435761u + 1u;
		for (int32_t y = rect.Y; y < rect.Y + rect.Height; y++)
		{
			for (int32_t x = rect.X; x < rect.X + rect.Width; x++)
			{
				state = state * 1664525u + 1013904223u;
				const MaterialId material = c_Choices[(state >> 24) & 7];
				// Rock is rarer than the rest, so that it makes obstacles rather than walls.
				if (material == Ids::Rock && (state & 0xff) > 40)
					continue;
				world.SetCell(x, y, material);
			}
		}
	}

	std::map<MaterialId, uint64_t> CountEveryMaterial(const MaterialWorld& world)
	{
		std::map<MaterialId, uint64_t> counts;
		for (const MaterialId material : TakeMaterials(world))
			counts[material]++;
		return counts;
	}

}

TEST_CASE("Sand falls one cell a step and stops on solid ground", "[simulation][material-world]")
{
	Scope<MaterialWorld> world = CreateTestWorld(8, 16);
	world->FillRect({ 0, 15, 8, 1 }, Ids::Rock);
	world->SetCell(3, 2, Ids::Sand);

	for (int32_t step = 1; step <= 5; step++)
		world->Step();
	CHECK(world->GetMaterial(3, 2) == 0);
	CHECK(world->GetMaterial(3, 7) == Ids::Sand);
	CHECK(CountMaterial(*world, Ids::Sand) == 1);

	// Seven more steps take it from row 7 to row 14, on the rock. The step after that finds
	// it unable to move, and the one after that has nothing left to look at.
	for (int32_t step = 1; step <= 7; step++)
		world->Step();
	CHECK(world->GetMaterial(3, 14) == Ids::Sand);
	CHECK(StepUntilSettled(*world, 10) == 2);
	CHECK(world->GetMaterial(3, 14) == Ids::Sand);
	CHECK(CountMaterial(*world, Ids::Sand) == 1);
}

TEST_CASE("Sand keeps its shade as it falls", "[simulation][material-world]")
{
	Scope<MaterialWorld> world = CreateTestWorld(4, 8);
	world->SetCell(1, 0, Ids::Sand);
	const MaterialCell before = world->GetCell(1, 0);

	world->Step();
	world->Step();
	const MaterialCell after = world->GetCell(1, 2);
	CHECK(after.Material == Ids::Sand);
	CHECK(after.Shade == before.Shade);
	CHECK(after.Health == before.Health);
}

TEST_CASE("A column of sand forms a pile with slopes", "[simulation][material-world]")
{
	constexpr int32_t c_Floor = 39;
	constexpr int32_t c_Grains = 20;
	Scope<MaterialWorld> world = CreateTestWorld(64, 40);
	world->FillRect({ 0, c_Floor, 64, 1 }, Ids::Rock);
	world->FillRect({ 32, 0, 1, c_Grains }, Ids::Sand);

	REQUIRE(StepUntilSettled(*world, 2000) <= 2000);
	CHECK(CountMaterial(*world, Ids::Sand) == c_Grains);

	// Every column is a stack on the floor, and neighbouring stacks differ by at most one
	// grain: a top grain with a stack two lower beside it would slide down onto it.
	std::vector<int32_t> heights;
	int32_t tallest = 0;
	int32_t columns = 0;
	for (int32_t x = 0; x < 64; x++)
	{
		const int32_t height = MeasureColumn(*world, x, c_Floor - 1, Ids::Sand);
		int32_t total = 0;
		for (int32_t y = 0; y < c_Floor; y++)
			total += world->GetMaterial(x, y) == Ids::Sand ? 1 : 0;
		CHECK(total == height);
		heights.push_back(height);
		tallest = std::max(tallest, height);
		columns += height > 0 ? 1 : 0;
	}
	for (size_t x = 1; x < heights.size(); x++)
		CHECK(std::abs(heights[x] - heights[x - 1]) <= 1);

	// The column fell apart into a pile that slopes down to the floor on both sides of its
	// peak, one grain a column at most.
	CHECK(tallest < c_Grains);
	CHECK(columns >= 2 * tallest - 1);
}

TEST_CASE("Water levels out in a basin", "[simulation][material-world]")
{
	// Inside, the basin is six cells wide: within the dispersion of water (five) of each other,
	// so no column can stay two cells above another. Thirty cells make five in every column.
	Scope<MaterialWorld> world = CreateTestWorld(8, 40);
	BuildBasin(*world);
	world->FillRect({ 1, 8, 1, 30 }, Ids::Water);

	REQUIRE(StepUntilSettled(*world, 3000) <= 3000);
	CHECK(CountMaterial(*world, Ids::Water) == 30);
	for (int32_t x = 1; x <= 6; x++)
	{
		INFO("Column " << x);
		CHECK(MeasureColumn(*world, x, 38, Ids::Water) == 5);
	}
}

TEST_CASE("Water spreads over a floor and stops", "[simulation][material-world]")
{
	constexpr int32_t c_Floor = 31;
	Scope<MaterialWorld> world = CreateTestWorld(96, 32);
	world->FillRect({ 0, c_Floor, 96, 1 }, Ids::Rock);
	world->FillRect({ 48, 0, 1, 24 }, Ids::Water);

	REQUIRE(StepUntilSettled(*world, 3000) <= 3000);
	CHECK(CountMaterial(*world, Ids::Water) == 24);

	// The column is gone: neighbouring columns differ by at most one cell, and every column
	// is a stack on the floor.
	int32_t tallest = 0;
	for (int32_t x = 0; x < 96; x++)
	{
		const int32_t height = MeasureColumn(*world, x, c_Floor - 1, Ids::Water);
		tallest = std::max(tallest, height);
		if (x > 0)
			CHECK(std::abs(height - MeasureColumn(*world, x - 1, c_Floor - 1, Ids::Water)) <= 1);
	}
	CHECK(tallest <= 2);
}

TEST_CASE("Sand sinks through water, and water rises above it", "[simulation][material-world]")
{
	// Inside, the basin is six cells wide and holds 24 cells of sand above 60 of water, 14 in
	// every column once settled.
	Scope<MaterialWorld> world = CreateTestWorld(8, 24);
	BuildBasin(*world);
	world->FillRect({ 1, 13, 6, 10 }, Ids::Water);
	world->FillRect({ 1, 5, 6, 4 }, Ids::Sand);

	REQUIRE(StepUntilSettled(*world, 3000) <= 3000);
	CHECK(CountMaterial(*world, Ids::Sand) == 24);
	CHECK(CountMaterial(*world, Ids::Water) == 60);

	std::vector<int32_t> sandHeights;
	for (int32_t x = 1; x <= 6; x++)
	{
		INFO("Column " << x);
		// From the floor up: sand, then water, then nothing.
		const int32_t sand = MeasureColumn(*world, x, 22, Ids::Sand);
		const int32_t water = MeasureColumn(*world, x, 22 - sand, Ids::Water);
		CHECK(sand + water == 14);
		for (int32_t y = 0; y <= 22 - sand - water; y++)
			CHECK(world->GetMaterial(x, y) == 0);
		sandHeights.push_back(sand);
	}
	for (size_t x = 1; x < sandHeights.size(); x++)
		CHECK(std::abs(sandHeights[x] - sandHeights[x - 1]) <= 1);
}

TEST_CASE("Oil floats on water", "[simulation][material-world]")
{
	// 18 cells of each in a basin six cells wide inside: three rows of water under three of
	// oil, whichever was poured first.
	Scope<MaterialWorld> world = CreateTestWorld(8, 20);
	BuildBasin(*world);
	world->FillRect({ 1, 10, 6, 3 }, Ids::Oil);
	world->FillRect({ 1, 2, 6, 3 }, Ids::Water);

	REQUIRE(StepUntilSettled(*world, 3000) <= 3000);
	for (int32_t x = 1; x <= 6; x++)
	{
		INFO("Column " << x);
		for (int32_t y = 16; y <= 18; y++)
			CHECK(world->GetMaterial(x, y) == Ids::Water);
		for (int32_t y = 13; y <= 15; y++)
			CHECK(world->GetMaterial(x, y) == Ids::Oil);
		for (int32_t y = 0; y <= 12; y++)
			CHECK(world->GetMaterial(x, y) == 0);
	}
}

TEST_CASE("Gas rises and spreads under a ceiling", "[simulation][material-world]")
{
	// A closed box four cells wide inside, within the dispersion of steam (three) of each
	// other: eight cells of steam make the two rows under the ceiling.
	Scope<MaterialWorld> world = CreateTestWorld(6, 16);
	BuildBasin(*world);
	world->FillRect({ 0, 0, 6, 1 }, Ids::Rock);
	world->FillRect({ 1, 7, 1, 8 }, Ids::Steam);

	// The top cell rises one cell a step.
	world->Step();
	CHECK(world->GetMaterial(1, 6) == Ids::Steam);

	REQUIRE(StepUntilSettled(*world, 2000) <= 2000);
	CHECK(CountMaterial(*world, Ids::Steam) == 8);
	for (int32_t x = 1; x <= 4; x++)
	{
		INFO("Column " << x);
		CHECK(world->GetMaterial(x, 1) == Ids::Steam);
		CHECK(world->GetMaterial(x, 2) == Ids::Steam);
	}
}

TEST_CASE("Solids never move", "[simulation][material-world]")
{
	Scope<MaterialWorld> world = CreateTestWorld(96, 96, 7);
	FillBusy(*world, { 0, 0, 96, 96 }, 3);
	world->FillRect({ 20, 30, 10, 3 }, Ids::Rock);
	world->FillRect({ 60, 50, 5, 5 }, Ids::Dirt);
	world->FillRect({ 40, 70, 3, 1 }, Ids::Glass);

	std::vector<std::pair<int32_t, int32_t>> solids;
	for (int32_t y = 0; y < 96; y++)
	{
		for (int32_t x = 0; x < 96; x++)
		{
			const MaterialId material = world->GetMaterial(x, y);
			if (material == Ids::Rock || material == Ids::Dirt || material == Ids::Glass)
				solids.emplace_back(x, y);
		}
	}
	const std::vector<MaterialCell> before = TakeCells(*world);

	for (int32_t step = 0; step < 300; step++)
		world->Step();
	for (const auto& [x, y] : solids)
		CHECK(world->GetCell(x, y) == before[(size_t)y * 96 + (size_t)x]);
}

TEST_CASE("Damage breaks a solid into its powder exactly when its health runs out", "[simulation][material-world]")
{
	Scope<MaterialWorld> world = CreateTestWorld(16, 16);
	world->FillRect({ 0, 15, 16, 1 }, Ids::Rock);
	world->SetCell(5, 5, Ids::Dirt);
	const MaterialCell dirt = world->GetCell(5, 5);
	CHECK(dirt.Health == 10);

	// Hardness 10: 4 and 4 leave 2, and the next 4 breaks it.
	CHECK(world->Damage(5, 5, 0, 4) == 0);
	CHECK(world->GetCell(5, 5).Material == Ids::Dirt);
	CHECK(world->GetCell(5, 5).Health == 6);
	CHECK(world->Damage(5, 5, 0, 4) == 0);
	CHECK(world->GetCell(5, 5).Health == 2);
	CHECK(world->Damage(5, 5, 0, 4) == 1);
	const MaterialCell powder = world->GetCell(5, 5);
	CHECK(powder.Material == Ids::DirtPowder);
	CHECK(powder.Shade == dirt.Shade);
	CHECK(powder.Health == 0);

	// Powders take no damage; the powder falls once the world steps.
	CHECK(world->Damage(5, 5, 0, 100) == 0);
	world->Step();
	CHECK(world->GetMaterial(5, 6) == Ids::DirtPowder);

	// Exactly the health breaks a cell, and glass vanishes when it breaks.
	world->SetCell(8, 3, Ids::Glass);
	CHECK(world->Damage(8, 3, 0, 3) == 1);
	CHECK(world->GetMaterial(8, 3) == 0);

	// Rock is unbreakable, and damage of nothing does nothing.
	CHECK(world->Damage(3, 15, 3, 1000) == 0);
	CHECK(world->GetMaterial(3, 15) == Ids::Rock);
	world->SetCell(10, 3, Ids::Dirt);
	CHECK(world->Damage(10, 3, 0, 0) == 0);
	CHECK(world->GetCell(10, 3).Health == 10);
}

TEST_CASE("Damage reaches the cells of a circle", "[simulation][material-world]")
{
	Scope<MaterialWorld> world = CreateTestWorld(32, 32);
	world->FillRect({ 0, 0, 32, 32 }, Ids::Dirt);

	// Within a radius of 2: five cells in the middle row, three in the rows next to it and
	// one in the rows above and below those.
	CHECK(world->Damage(10, 10, 2, 10) == 13);
	CHECK(CountMaterial(*world, Ids::DirtPowder) == 13);
	CHECK(world->GetMaterial(12, 10) == Ids::DirtPowder);
	CHECK(world->GetMaterial(10, 12) == Ids::DirtPowder);
	CHECK(world->GetMaterial(11, 11) == Ids::DirtPowder);
	CHECK(world->GetMaterial(12, 11) == Ids::Dirt);
	CHECK(world->GetMaterial(13, 10) == Ids::Dirt);

	// A circle over the corner of the world reaches the cells within it alone.
	CHECK(world->Damage(0, 0, 1, 10) == 3);
}

TEST_CASE("Damage breaks the cells of a rectangle together", "[simulation][material-world]")
{
	// A block of sixteen cells by sixteen over the corner where four chunks meet: rock along
	// its top, dirt below, and in the dirt a cell of glass, one of sand and an empty one.
	Scope<MaterialWorld> world = CreateTestWorld(128, 128);
	const CellRect block = { 56, 56, 16, 16 };
	constexpr uint32_t c_Dirt = 16 * 15 - 3;
	world->FillRect(block, Ids::Dirt);
	world->FillRect({ 56, 56, 16, 1 }, Ids::Rock);
	world->SetCell(60, 60, Ids::Glass);
	world->SetCell(61, 60, Ids::Sand);
	world->SetCell(62, 60, 0);

	// Hardness 10: nine leave every cell of dirt one, and break the glass, which has three.
	CHECK(world->DamageRect(block, 9) == 1);
	CHECK(world->GetMaterial(60, 60) == 0);
	CHECK(CountMaterial(*world, Ids::Dirt) == c_Dirt);
	CHECK(world->GetCell(57, 57).Health == 1);
	CHECK(world->GetCell(71, 71).Health == 1);

	// One more breaks all of the dirt at once and nothing else: not the rock, not the sand
	// and not the dirt next to the block.
	world->FillRect({ 40, 72, 48, 1 }, Ids::Dirt);
	CHECK(world->DamageRect(block, 1) == c_Dirt);
	CHECK(CountMaterial(*world, Ids::Dirt) == 48);
	CHECK(CountMaterial(*world, Ids::DirtPowder) == c_Dirt);
	CHECK(CountMaterial(*world, Ids::Rock) == 16);
	CHECK(world->GetMaterial(61, 60) == Ids::Sand);
	CHECK(world->GetCell(40, 72).Health == 10);

	// What broke falls where there is room: into the gaps that the glass and the empty cell
	// left.
	world->Step();
	CHECK(world->GetMaterial(60, 60) == Ids::DirtPowder);
	CHECK(world->GetMaterial(62, 60) == Ids::DirtPowder);
	CHECK(CountMaterial(*world, Ids::DirtPowder) == c_Dirt);

	// A rectangle that reaches beyond the world breaks the cells of the world in it. One
	// outside of the world, one without cells and damage of nothing break none.
	CHECK(world->DamageRect({ -8, 70, 60, 4 }, 255) == 12);
	CHECK(world->DamageRect({ 200, 200, 10, 10 }, 255) == 0);
	CHECK(world->DamageRect({ 52, 72, 0, 1 }, 255) == 0);
	CHECK(world->DamageRect({ 52, 72, 36, 1 }, 0) == 0);
	CHECK(CountMaterial(*world, Ids::Dirt) == 36);
}

TEST_CASE("The materials of a region are read and written in one go", "[simulation][material-world]")
{
	// A world of many materials over nine of its twelve chunks.
	Scope<MaterialWorld> world = CreateTestWorld(200, 150);
	FillBusy(*world, { 10, 10, 150, 120 }, 3);

	// Read into rows with room to spare, which stays as it was.
	const CellRect region = { 5, 3, 190, 140 };
	constexpr uint32_t c_Stride = 196;
	constexpr MaterialId c_Untouched = 0xEE;
	std::vector<MaterialId> materials((size_t)c_Stride * region.Height, c_Untouched);
	world->ReadMaterials(region, materials.data(), c_Stride);
	uint64_t different = 0;
	for (int32_t y = 0; y < region.Height; y++)
	{
		for (int32_t x = 0; x < (int32_t)c_Stride; x++)
		{
			const MaterialId expected = x < region.Width ? world->GetMaterial(region.X + x, region.Y + y) : c_Untouched;
			different += materials[(size_t)y * c_Stride + x] != expected ? 1 : 0;
		}
	}
	CHECK(different == 0);

	// Written into another world, they make the cells that writing them one by one makes.
	Scope<MaterialWorld> copy = CreateTestWorld(200, 150);
	Scope<MaterialWorld> reference = CreateTestWorld(200, 150);
	copy->WriteMaterials(region, materials.data(), c_Stride);
	for (int32_t y = 0; y < region.Height; y++)
	{
		for (int32_t x = 0; x < region.Width; x++)
			reference->SetCell(region.X + x, region.Y + y, materials[(size_t)y * c_Stride + x]);
	}
	CHECK(TakeMaterials(*copy) == TakeMaterials(*world));
	CHECK(TakeCells(*copy) == TakeCells(*reference));

	// Writing what is there already changes nothing.
	std::vector<CellRect> regions;
	copy->TakeChangedRegions(regions);
	CHECK_FALSE(regions.empty());
	copy->WriteMaterials(region, materials.data(), c_Stride);
	copy->TakeChangedRegions(regions);
	CHECK(regions.empty());

	// The cells move from there as those that were written one by one do.
	for (int32_t step = 0; step < 40; step++)
	{
		copy->Step();
		reference->Step();
	}
	CHECK(TakeCells(*copy) == TakeCells(*reference));
	CHECK(TakeMaterials(*copy) != TakeMaterials(*world));

	// Writing empty cells over everything frees the chunks.
	const std::vector<MaterialId> nothing((size_t)200 * 150, 0);
	copy->WriteMaterials({ 0, 0, 200, 150 }, nothing.data(), 200);
	CHECK(copy->GetAllocatedChunkCount() == 0);
}

TEST_CASE("Regions that are read and written lie within the world", "[simulation][material-world]")
{
	Scope<MaterialWorld> world = CreateTestWorld(100, 80);
	world->FillRect({ 0, 0, 100, 80 }, Ids::Sand);
	const std::vector<MaterialId> before = TakeMaterials(*world);
	std::vector<MaterialId> materials(100 * 80, Ids::Water);

	CHECK_THROWS_AS(world->ReadMaterials({ 0, 0, 101, 10 }, materials.data(), 200), AssertionException);
	CHECK_THROWS_AS(world->ReadMaterials({ 0, -1, 10, 10 }, materials.data(), 100), AssertionException);
	CHECK_THROWS_AS(world->ReadMaterials({ 0, 0, 10, 0 }, materials.data(), 100), AssertionException);
	CHECK_THROWS_AS(world->ReadMaterials({ 0, 0, 10, 10 }, nullptr, 100), AssertionException);
	CHECK_THROWS_AS(world->ReadMaterials({ 0, 0, 10, 10 }, materials.data(), 9), AssertionException);

	CHECK_THROWS_AS(world->WriteMaterials({ 0, 0, 10, 81 }, materials.data(), 100), AssertionException);
	CHECK_THROWS_AS(world->WriteMaterials({ -1, 0, 10, 10 }, materials.data(), 100), AssertionException);
	CHECK_THROWS_AS(world->WriteMaterials({ 0, 0, 0, 10 }, materials.data(), 100), AssertionException);
	CHECK_THROWS_AS(world->WriteMaterials({ 0, 0, 10, 10 }, nullptr, 100), AssertionException);
	CHECK_THROWS_AS(world->WriteMaterials({ 0, 0, 10, 10 }, materials.data(), 9), AssertionException);

	// A material that the table does not have keeps all of the others from being written.
	materials[100 * 5 + 7] = (MaterialId)world->GetMaterials().GetCount();
	CHECK_THROWS_AS(world->WriteMaterials({ 0, 0, 100, 80 }, materials.data(), 100), AssertionException);
	CHECK(TakeMaterials(*world) == before);
}

TEST_CASE("The recommended number of threads suits the processor", "[simulation][material-world]")
{
	const uint32_t threads = MaterialWorld::GetRecommendedThreadCount();
	CHECK(threads >= 1);
	CHECK(threads <= 8);
	CHECK(threads <= std::max(std::thread::hardware_concurrency(), 1u));
	CHECK(threads <= MaterialWorld::MaxThreads);
}

TEST_CASE("Nothing passes through solids, not even diagonally between them", "[simulation][material-world]")
{
	// A wall of rock along the diagonal, whose cells only touch at their corners, parts the
	// world into the cells left of it and those right of it.
	for (const bool fillLeft : { true, false })
	{
		INFO((fillLeft ? "Filled below the wall" : "Filled above the wall"));
		Scope<MaterialWorld> world = CreateTestWorld(96, 96, 11);
		for (int32_t i = 0; i < 96; i++)
			world->SetCell(i, i, Ids::Rock);
		for (int32_t y = 0; y < 96; y++)
		{
			for (int32_t x = 0; x < 96; x++)
			{
				const bool left = x < y;
				if (x == y || left != fillLeft)
					continue;
				constexpr std::array<MaterialId, 4> c_Movers = { Ids::Sand, Ids::Water, Ids::Steam, Ids::Oil };
				if ((x * 7 + y * 13) % 3 != 0)
					world->SetCell(x, y, c_Movers[(size_t)(x + y) % 4]);
			}
		}
		const std::map<MaterialId, uint64_t> counts = CountEveryMaterial(*world);

		for (int32_t step = 1; step <= 600; step++)
		{
			world->Step();
			if (step % 100 != 0)
				continue;
			uint64_t crossed = 0;
			for (int32_t y = 0; y < 96; y++)
			{
				for (int32_t x = 0; x < 96; x++)
				{
					if (x != y && (x < y) != fillLeft && world->GetMaterial(x, y) != 0)
						crossed++;
				}
			}
			CHECK(crossed == 0);
		}
		CHECK(CountEveryMaterial(*world) == counts);
	}
}

TEST_CASE("The edges of the world are walls", "[simulation][material-world]")
{
	Scope<MaterialWorld> world = CreateTestWorld(100, 70);
	world->SetCell(99, 0, Ids::Sand);
	world->SetCell(0, 30, Ids::Water);
	world->SetCell(50, 69, Ids::Steam);

	REQUIRE(StepUntilSettled(*world, 500) <= 500);
	CHECK(world->GetMaterial(99, 69) == Ids::Sand);
	CHECK(world->GetMaterial(0, 69) == Ids::Water);
	CHECK(CountMaterial(*world, Ids::Steam) == 1);
	CHECK(world->CountInRect({ 0, 0, 100, 1 }, MaterialKindBit(MaterialKind::Gas)) == 1);
	CHECK(CountMaterial(*world, Ids::Sand) == 1);
	CHECK(CountMaterial(*world, Ids::Water) == 1);
}

TEST_CASE("Busy worlds keep every cell of every material", "[simulation][material-world]")
{
	for (const uint32_t threads : { 1u, 4u })
	{
		INFO(threads << " threads");
		Scope<MaterialWorld> world = CreateTestWorld(160, 128, 5, threads);
		FillBusy(*world, { 0, 0, 160, 128 }, 9);
		const std::map<MaterialId, uint64_t> counts = CountEveryMaterial(*world);

		for (int32_t step = 1; step <= 1000; step++)
		{
			world->Step();
			if (step % 250 == 0)
				CHECK(CountEveryMaterial(*world) == counts);
		}
	}
}

TEST_CASE("Worlds with the same seed and changes are the same after the same steps", "[simulation][material-world]")
{
	auto run = [](uint64_t seed, uint32_t threads)
	{
		Scope<MaterialWorld> world = CreateTestWorld(256, 192, seed, threads);
		FillBusy(*world, { 0, 0, 256, 120 }, 21);
		world->FillRect({ 0, 180, 256, 12 }, Ids::Rock);
		for (int32_t step = 1; step <= 300; step++)
		{
			world->Step();
			if (step == 100)
				world->Damage(128, 185, 8, 5);
			if (step == 150)
				world->FillCircle(60, 20, 10, Ids::Water);
		}
		return TakeCells(*world);
	};

	const std::vector<MaterialCell> single = run(42, 1);
	CHECK(run(42, 1) == single);
	for (const uint32_t threads : { 2u, 4u, 8u })
	{
		INFO(threads << " threads");
		CHECK(run(42, threads) == single);
	}
	CHECK(run(43, 1) != single);
}

TEST_CASE("A world in which nothing moves sleeps", "[simulation][material-world]")
{
	Scope<MaterialWorld> world = CreateTestWorld(256, 256);
	world->FillRect({ 0, 128, 256, 128 }, Ids::Rock);
	world->FillRect({ 0, 100, 256, 28 }, Ids::Sand);
	world->FillRect({ 0, 90, 256, 10 }, Ids::Water);
	std::vector<CellRect> regions;
	world->TakeChangedRegions(regions);
	CHECK_FALSE(regions.empty());

	// The first step looks at what was written, and finds that nothing can move.
	world->Step();
	CHECK(world->GetStatistics().SimulatedCells > 0);
	world->Step();
	CHECK(world->GetStatistics().SimulatedCells == 0);
	CHECK(world->GetStatistics().ActiveChunks == 0);
	// The top row of chunks was never written.
	CHECK(world->GetStatistics().AllocatedChunks == 12);
	CHECK(world->GetStatistics().StepCount == 2);
	world->TakeChangedRegions(regions);
	CHECK(regions.empty());

	for (int32_t step = 0; step < 100; step++)
		world->Step();
	CHECK(world->GetStatistics().SimulatedCells == 0);
	world->TakeChangedRegions(regions);
	CHECK(regions.empty());

	// A hole in the sand wakes the cells around it, five to either side as far as water flows,
	// and one up and down.
	world->SetCell(10, 110, 0);
	world->Step();
	CHECK(world->GetStatistics().ActiveChunks == 1);
	CHECK(world->GetStatistics().SimulatedCells > 0);
	CHECK(world->GetStatistics().SimulatedCells == 3 * 11);
}

TEST_CASE("Chunks are allocated when written and freed when empty", "[simulation][material-world]")
{
	Scope<MaterialWorld> world = CreateTestWorld(4096, 4096);
	CHECK(world->GetAllocatedChunkCount() == 0);
	CHECK(world->GetCell(4000, 4000) == MaterialCell{});
	CHECK(world->GetAllocatedChunkCount() == 0);

	world->SetCell(4000, 4000, Ids::Rock);
	world->SetCell(4001, 4001, Ids::Rock);
	CHECK(world->GetAllocatedChunkCount() == 1);
	world->SetCell(4000, 4000, 0);
	CHECK(world->GetAllocatedChunkCount() == 1);
	world->SetCell(4001, 4001, 0);
	CHECK(world->GetAllocatedChunkCount() == 0);

	// Emptying what was never written allocates nothing.
	world->FillRect({ 0, 0, 4096, 4096 }, 0);
	CHECK(world->GetAllocatedChunkCount() == 0);

	// Sand that falls out of a chunk takes the chunk with it.
	world->SetCell(10, 63, Ids::Sand);
	CHECK(world->GetAllocatedChunkCount() == 1);
	world->Step();
	CHECK(world->GetMaterial(10, 64) == Ids::Sand);
	CHECK(world->GetAllocatedChunkCount() == 1);
	CHECK(world->GetStatistics().AllocatedChunks == 1);
	world->FillCircle(10, 64, 3, 0);
	CHECK(world->GetAllocatedChunkCount() == 0);
}

TEST_CASE("A world of one cell", "[simulation][material-world]")
{
	Scope<MaterialWorld> world = CreateTestWorld(1, 1);
	for (const MaterialId material : { Ids::Sand, Ids::Water, Ids::Steam, Ids::Rock })
	{
		world->SetCell(0, 0, material);
		for (int32_t step = 0; step < 3; step++)
			world->Step();
		CHECK(world->GetMaterial(0, 0) == material);
	}
	CHECK(world->IsBlocking(0, 0));
	CHECK(RenderWorld(*world).size() == 1);
}

TEST_CASE("Worlds can be as large as the largest size", "[simulation][material-world]")
{
	constexpr int32_t c_Last = (int32_t)MaterialWorld::MaxSize - 1;
	Scope<MaterialWorld> world = CreateTestWorld(MaterialWorld::MaxSize, MaterialWorld::MaxSize);
	world->SetCell(c_Last, c_Last - 1, Ids::Sand);
	world->SetCell(0, 0, Ids::Water);
	world->Step();
	CHECK(world->GetMaterial(c_Last, c_Last) == Ids::Sand);
	CHECK(world->GetMaterial(0, 1) == Ids::Water);
	world->Step();
	world->Step();
	CHECK(world->GetMaterial(c_Last, c_Last) == Ids::Sand);
	CHECK(world->GetAllocatedChunkCount() == 2);
}

TEST_CASE("Worlds are made with sizes and thread counts that they can use", "[simulation][material-world]")
{
	const MaterialTable materials = CreateTestMaterials();
	auto create = [&](uint32_t width, uint32_t height, uint32_t threads)
	{
		MaterialWorldSpecification specification;
		specification.Width = width;
		specification.Height = height;
		specification.ThreadCount = threads;
		return MaterialWorld::Create(specification, materials);
	};
	CHECK_THROWS_AS(create(0, 10, 1), AssertionException);
	CHECK_THROWS_AS(create(10, 0, 1), AssertionException);
	CHECK_THROWS_AS(create(MaterialWorld::MaxSize + 1, 10, 1), AssertionException);
	CHECK_THROWS_AS(create(10, MaterialWorld::MaxSize + 1, 1), AssertionException);
	CHECK_THROWS_AS(create(10, 10, MaterialWorld::MaxThreads + 1), AssertionException);

	Scope<MaterialWorld> world = create(10, 10, 0);
	CHECK(world->GetThreadCount() == 1);
	world->SetThreadCount(MaterialWorld::MaxThreads);
	CHECK(world->GetThreadCount() == MaterialWorld::MaxThreads);
	CHECK_THROWS_AS(world->SetThreadCount(MaterialWorld::MaxThreads + 1), AssertionException);
	world->SetThreadCount(0);
	CHECK(world->GetThreadCount() == 1);
}

TEST_CASE("Cells are only written with materials of the table", "[simulation][material-world]")
{
	Scope<MaterialWorld> world = CreateTestWorld(32, 32);
	const MaterialId missing = (MaterialId)world->GetMaterials().GetCount();
	CHECK_THROWS_AS(world->SetCell(1, 1, missing), AssertionException);
	CHECK_THROWS_AS(world->FillRect({ 0, 0, 4, 4 }, missing), AssertionException);
	CHECK_THROWS_AS(world->FillCircle(5, 5, 2, missing), AssertionException);
	CHECK_THROWS_AS(world->FillCircle(5, 5, -1, Ids::Sand), AssertionException);
	CHECK_THROWS_AS(world->Damage(5, 5, -1, 1), AssertionException);
	CHECK(world->GetAllocatedChunkCount() == 0);

	// Cells outside of the world are left alone.
	world->SetCell(-1, 5, Ids::Sand);
	world->SetCell(32, 5, Ids::Sand);
	world->FillRect({ -10, -10, 5, 5 }, Ids::Sand);
	world->FillCircle(-5, -5, 3, Ids::Sand);
	CHECK(world->GetAllocatedChunkCount() == 0);
	world->FillRect({ -2, -2, 4, 4 }, Ids::Sand);
	CHECK(CountMaterial(*world, Ids::Sand) == 4);
}
