#include "TestUtils.h"
#include "Simulation/SimulationTestUtils.h"

#include <Strata/Core/Timer.h>
#include <Strata/Renderer/PixelTexture.h>
#include <Strata/Simulation/MaterialWorld.h>
#include <Strata/Simulation/MaterialWorldPainter.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <thread>

using namespace Strata;
using namespace Strata::Tests;

// Measurements of the speed of the simulation, which the default run leaves out: run them
// with the tag [benchmark] in Release or Dist, where they print their results.

namespace {

	using Ids = TestMaterialIds;

	uint32_t GetAllThreads()
	{
		return std::clamp(std::thread::hardware_concurrency(), 1u, MaterialWorld::MaxThreads);
	}

	// How long steps took, in milliseconds: the mean, and the fastest, which other programs
	// that share the processor slow down the least.
	struct StepTimes
	{
		double Mean = 0.0;
		double Fastest = 0.0;
	};

	StepTimes MeasureSteps(MaterialWorld& world, uint32_t steps)
	{
		StepTimes times;
		times.Fastest = 1.0e9;
		const Timer total;
		for (uint32_t step = 0; step < steps; step++)
		{
			const Timer timer;
			world.Step();
			times.Fastest = std::min(times.Fastest, (double)timer.ElapsedMillis());
		}
		times.Mean = (double)total.ElapsedMillis() / steps;
		return times;
	}

	// The top half of the world full of sand and water in columns eight cells wide, with
	// nothing below: everything falls.
	Scope<MaterialWorld> CreateFallingWorld(uint32_t threads)
	{
		Scope<MaterialWorld> world = CreateTestWorld(1024, 512, 1, threads);
		for (int32_t x = 0; x < 1024; x += 8)
			world->FillRect({ x, 0, 8, 256 }, (x / 8) % 2 == 0 ? Ids::Sand : Ids::Water);
		return world;
	}

}

TEST_CASE("Benchmark: a world in which everything falls", "[.][simulation][benchmark]")
{
	for (const uint32_t threads : { 1u, GetAllThreads() })
	{
		Scope<MaterialWorld> world = CreateFallingWorld(threads);
		// The first step looks at every written cell; then 100 steps in which a quarter of a million
		// cells fall.
		world->Step();
		const StepTimes times = MeasureSteps(*world, 100);
		std::printf("1024x512, half sand and water, all falling, %u thread(s): %.3f ms a step, fastest %.3f ms, %u cells simulated\n", threads, times.Mean, times.Fastest, world->GetStatistics().SimulatedCells);
		CHECK(world->GetStatistics().SimulatedCells > 0);
	}
}

TEST_CASE("Benchmark: a world in which nothing moves", "[.][simulation][benchmark]")
{
	Scope<MaterialWorld> world = CreateTestWorld(1024, 512, 1, GetAllThreads());
	world->FillRect({ 0, 256, 1024, 256 }, Ids::Sand);
	world->FillRect({ 0, 200, 1024, 56 }, Ids::Water);
	world->Step();
	world->Step();
	const StepTimes times = MeasureSteps(*world, 10000);
	std::printf("1024x512, half sand and water, settled: %.6f ms a step, fastest %.6f ms\n", times.Mean, times.Fastest);
	CHECK(world->GetStatistics().SimulatedCells == 0);
}

TEST_CASE("Benchmark: a world of rock with one active area", "[.][simulation][benchmark]")
{
	for (const uint32_t threads : { 1u, GetAllThreads() })
	{
		// The same active area alone, and inside a world of rock of 4096 by 4096 cells.
		for (const uint32_t size : { 256u, 4096u })
		{
			Scope<MaterialWorld> world = CreateTestWorld(size, size, 1, threads);
			const int32_t origin = (int32_t)size / 2 - 128;
			if (size > 256)
			{
				world->FillRect({ 0, 0, (int32_t)size, (int32_t)size }, Ids::Rock);
				world->FillRect({ origin, origin, 256, 256 }, 0);
				world->Step();
				world->Step();
			}
			for (int32_t x = origin; x < origin + 256; x += 8)
				world->FillRect({ x, origin, 8, 128 }, (x / 8) % 2 == 0 ? Ids::Sand : Ids::Water);
			world->Step();
			const StepTimes times = MeasureSteps(*world, 100);
			std::printf("%ux%u, a 256x256 area active, %u thread(s): %.3f ms a step, fastest %.3f ms, %u chunks allocated, %u active\n", size, size, threads, times.Mean, times.Fastest, world->GetStatistics().AllocatedChunks, world->GetStatistics().ActiveChunks);
			CHECK(world->GetStatistics().SimulatedCells > 0);
		}
	}
}

TEST_CASE("Benchmark: a world that is painted into a pixel texture", "[.][simulation][benchmark]")
{
	TextureSpecification specification;
	specification.Width = 1024;
	specification.Height = 512;
	const Ref<PixelTexture> texture = PixelTexture::Create(specification);
	REQUIRE(texture);

	// Every cell, as the first picture and a picture from another origin cost.
	Scope<MaterialWorld> world = CreateFallingWorld(GetAllThreads());
	MaterialWorldPainter painter(*world);
	double whole = 1.0e9;
	for (uint32_t paint = 0; paint < 20; paint++)
	{
		painter.Invalidate();
		const Timer timer;
		painter.Paint(texture);
		whole = std::min(whole, (double)timer.ElapsedMillis());
	}
	CHECK(painter.GetPaintedTexels() == 1024 * 512);

	// What changed in a step, while a quarter of a million cells fall.
	world->Step();
	painter.Paint(texture);
	double changed = 0.0;
	uint64_t texels = 0;
	for (uint32_t step = 0; step < 100; step++)
	{
		world->Step();
		const Timer timer;
		painter.Paint(texture);
		changed += timer.ElapsedMillis();
		texels += painter.GetPaintedTexels();
	}
	std::printf("1024x512, half sand and water, all falling: %.3f ms to paint all of it, %.3f ms and %.0f texels a step to paint what changed\n", whole,
		changed / 100.0, (double)texels / 100.0);
	CHECK(texels > 0);
}
