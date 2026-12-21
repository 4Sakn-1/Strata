#include "Simulation/SimulationTestUtils.h"

#include <catch2/catch_test_macros.hpp>

namespace Strata::Tests {

	namespace {

		MaterialDefinition Define(const char* name, MaterialKind kind, float density, const glm::vec4& color)
		{
			MaterialDefinition definition;
			definition.Name = name;
			definition.Kind = kind;
			definition.Density = density;
			definition.Color = color;
			definition.ColorVariation = 0.2f;
			return definition;
		}

	}

	MaterialTable CreateTestMaterials()
	{
		MaterialTable table;

		REQUIRE(table.Add(Define("Rock", MaterialKind::Solid, 3.0f, { 0.4f, 0.4f, 0.45f, 1.0f })) == TestMaterialIds::Rock);

		MaterialDefinition dirt = Define("Dirt", MaterialKind::Solid, 2.0f, { 0.45f, 0.3f, 0.15f, 1.0f });
		dirt.Hardness = 10;
		dirt.BreaksInto = TestMaterialIds::DirtPowder;
		REQUIRE(table.Add(dirt) == TestMaterialIds::Dirt);

		REQUIRE(table.Add(Define("Dirt Powder", MaterialKind::Powder, 1.6f, { 0.5f, 0.35f, 0.2f, 1.0f })) == TestMaterialIds::DirtPowder);
		REQUIRE(table.Add(Define("Sand", MaterialKind::Powder, 1.5f, { 0.9f, 0.8f, 0.5f, 1.0f })) == TestMaterialIds::Sand);

		MaterialDefinition water = Define("Water", MaterialKind::Liquid, 1.0f, { 0.2f, 0.4f, 0.9f, 0.8f });
		water.Dispersion = 5;
		REQUIRE(table.Add(water) == TestMaterialIds::Water);

		MaterialDefinition oil = Define("Oil", MaterialKind::Liquid, 0.8f, { 0.2f, 0.15f, 0.1f, 0.9f });
		oil.Dispersion = 4;
		REQUIRE(table.Add(oil) == TestMaterialIds::Oil);

		MaterialDefinition steam = Define("Steam", MaterialKind::Gas, 0.01f, { 0.9f, 0.9f, 0.9f, 0.5f });
		steam.Dispersion = 3;
		REQUIRE(table.Add(steam) == TestMaterialIds::Steam);

		MaterialDefinition glass = Define("Glass", MaterialKind::Solid, 2.5f, { 0.8f, 0.9f, 1.0f, 0.4f });
		glass.Hardness = 3;
		REQUIRE(table.Add(glass) == TestMaterialIds::Glass);

		return table;
	}

	Scope<MaterialWorld> CreateTestWorld(uint32_t width, uint32_t height, uint64_t seed, uint32_t threadCount)
	{
		MaterialWorldSpecification specification;
		specification.Width = width;
		specification.Height = height;
		specification.Seed = seed;
		specification.ThreadCount = threadCount;
		return MaterialWorld::Create(specification, CreateTestMaterials());
	}

	uint64_t CountMaterial(const MaterialWorld& world, MaterialId material)
	{
		uint64_t count = 0;
		for (int32_t y = 0; y < (int32_t)world.GetHeight(); y++)
		{
			for (int32_t x = 0; x < (int32_t)world.GetWidth(); x++)
				count += world.GetMaterial(x, y) == material ? 1 : 0;
		}
		return count;
	}

	std::vector<MaterialCell> TakeCells(const MaterialWorld& world)
	{
		std::vector<MaterialCell> cells;
		cells.reserve((size_t)world.GetWidth() * world.GetHeight());
		for (int32_t y = 0; y < (int32_t)world.GetHeight(); y++)
		{
			for (int32_t x = 0; x < (int32_t)world.GetWidth(); x++)
				cells.push_back(world.GetCell(x, y));
		}
		return cells;
	}

	std::vector<MaterialId> TakeMaterials(const MaterialWorld& world)
	{
		std::vector<MaterialId> materials;
		materials.reserve((size_t)world.GetWidth() * world.GetHeight());
		for (int32_t y = 0; y < (int32_t)world.GetHeight(); y++)
		{
			for (int32_t x = 0; x < (int32_t)world.GetWidth(); x++)
				materials.push_back(world.GetMaterial(x, y));
		}
		return materials;
	}

	uint32_t StepUntilSettled(MaterialWorld& world, uint32_t maxSteps)
	{
		for (uint32_t step = 1; step <= maxSteps; step++)
		{
			world.Step();
			if (world.GetStatistics().SimulatedCells == 0)
				return step;
		}
		return maxSteps + 1;
	}

	std::vector<uint32_t> RenderWorld(const MaterialWorld& world)
	{
		std::vector<uint32_t> pixels((size_t)world.GetWidth() * world.GetHeight());
		world.RenderRegion({ 0, 0, (int32_t)world.GetWidth(), (int32_t)world.GetHeight() }, pixels.data(), world.GetWidth());
		return pixels;
	}

	int32_t MeasureColumn(const MaterialWorld& world, int32_t x, int32_t bottom, MaterialId material)
	{
		int32_t height = 0;
		while (bottom - height >= 0 && world.GetMaterial(x, bottom - height) == material)
			height++;
		return height;
	}

}
