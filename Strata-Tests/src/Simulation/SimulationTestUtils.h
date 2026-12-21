#pragma once

#include <Strata/Simulation/MaterialCell.h>
#include <Strata/Simulation/MaterialTable.h>
#include <Strata/Simulation/MaterialWorld.h>

#include <cstdint>
#include <vector>

namespace Strata::Tests {

	/// The materials of the tests of the simulation, with the numbers that TestMaterials gives
	/// them.
	struct TestMaterialIds
	{
		static constexpr MaterialId Rock = 1;        ///< An unbreakable solid.
		static constexpr MaterialId Dirt = 2;        ///< A solid of hardness 10 that breaks into dirt powder.
		static constexpr MaterialId DirtPowder = 3;  ///< A powder of density 1.6.
		static constexpr MaterialId Sand = 4;        ///< A powder of density 1.5.
		static constexpr MaterialId Water = 5;       ///< A liquid of density 1.0 with a dispersion of 5.
		static constexpr MaterialId Oil = 6;         ///< A liquid of density 0.8 with a dispersion of 4.
		static constexpr MaterialId Steam = 7;       ///< A gas of density 0.01 with a dispersion of 3.
		static constexpr MaterialId Glass = 8;       ///< A solid of hardness 3 that vanishes when it breaks.
	};

	/// A table with the materials of TestMaterialIds.
	MaterialTable CreateTestMaterials();

	/// A world of the materials of CreateTestMaterials.
	Scope<MaterialWorld> CreateTestWorld(uint32_t width, uint32_t height, uint64_t seed = 1, uint32_t threadCount = 1);

	/// How many cells of material @p material the world has.
	uint64_t CountMaterial(const MaterialWorld& world, MaterialId material);
	/// Every cell of the world, row by row from the top.
	std::vector<MaterialCell> TakeCells(const MaterialWorld& world);
	/// The material of every cell of the world, row by row from the top.
	std::vector<MaterialId> TakeMaterials(const MaterialWorld& world);

	/// Steps the world until a step looks at no cell, at most @p maxSteps times. Returns how many
	/// steps it took, or @p maxSteps + 1 when the world still moved after the last.
	uint32_t StepUntilSettled(MaterialWorld& world, uint32_t maxSteps);

	/// Draws the whole world, as MaterialWorld::RenderRegion does, into pixels of its own.
	std::vector<uint32_t> RenderWorld(const MaterialWorld& world);

	/// How many cells from the bottom of column @p x of the world are filled before the first
	/// cell that is not of @p material, from row @p bottom up.
	int32_t MeasureColumn(const MaterialWorld& world, int32_t x, int32_t bottom, MaterialId material);

}
