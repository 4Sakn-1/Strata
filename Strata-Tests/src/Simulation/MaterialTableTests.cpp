#include "TestUtils.h"
#include "Simulation/SimulationTestUtils.h"

#include <Strata/Simulation/MaterialTable.h>
#include <Strata/Simulation/MaterialWorld.h>

#include <catch2/catch_test_macros.hpp>

#include <limits>

using namespace Strata;
using namespace Strata::Tests;

TEST_CASE("Material tables begin with the empty material", "[simulation][material-table]")
{
	MaterialTable table;
	CHECK(table.GetCount() == 1);
	CHECK(table.Get(0).Kind == MaterialKind::Empty);
	CHECK(table.Contains(0));
	CHECK_FALSE(table.Contains(1));

	MaterialDefinition sand;
	sand.Name = "Sand";
	sand.Kind = MaterialKind::Powder;
	CHECK(table.Add(sand) == 1);
	CHECK(table.Get(1).Name == "Sand");
	CHECK(table.GetCount() == 2);
	CHECK_THROWS_AS(table.Get(2), AssertionException);
}

TEST_CASE("Material definitions are limited to what the simulation can use", "[simulation][material-table]")
{
	MaterialTable table;
	MaterialDefinition strange;
	strange.Name = "Strange";
	strange.Kind = MaterialKind::Liquid;
	strange.Density = std::numeric_limits<float>::quiet_NaN();
	strange.Color = { 2.0f, -1.0f, std::numeric_limits<float>::quiet_NaN(), 0.5f };
	strange.ColorVariation = 3.0f;
	strange.Dispersion = 1000;
	const MaterialDefinition& added = table.Get(table.Add(strange));
	CHECK(added.Density == 0.0f);
	CHECK(added.Color == glm::vec4(1.0f, 0.0f, 0.0f, 0.5f));
	CHECK(added.ColorVariation == 1.0f);
	CHECK(added.Dispersion == MaterialTable::MaxDispersion);
}

TEST_CASE("Materials that break into no material vanish", "[simulation][material-table]")
{
	MaterialTable table;
	MaterialDefinition crystal;
	crystal.Name = "Crystal";
	crystal.Kind = MaterialKind::Solid;
	crystal.Hardness = 1;
	crystal.BreaksInto = 200;
	const MaterialId id = table.Add(crystal);

	Scope<MaterialWorld> world = MaterialWorld::Create({}, table);
	world->SetCell(3, 3, id);
	CHECK(world->Damage(3, 3, 0, 1) == 1);
	CHECK(world->GetMaterial(3, 3) == 0);
	CHECK(world->GetAllocatedChunkCount() == 0);
}

TEST_CASE("Material tables take materials of every kind but empty, up to their size", "[simulation][material-table]")
{
	MaterialTable table;
	MaterialDefinition definition;
	definition.Kind = MaterialKind::Empty;
	CHECK_THROWS_AS(table.Add(definition), AssertionException);
	definition.Kind = (MaterialKind)9;
	CHECK_THROWS_AS(table.Add(definition), AssertionException);
	CHECK(table.GetCount() == 1);

	definition.Kind = MaterialKind::Gas;
	while (table.GetCount() < MaterialTable::MaxMaterials)
		table.Add(definition);
	CHECK(table.Get(MaterialTable::MaxMaterials - 1).Kind == MaterialKind::Gas);
	CHECK_THROWS_AS(table.Add(definition), AssertionException);
	CHECK(table.GetCount() == MaterialTable::MaxMaterials);

	// A world takes a full table, and every material of it.
	Scope<MaterialWorld> world = MaterialWorld::Create({}, table);
	world->SetCell(0, 5, (MaterialId)(MaterialTable::MaxMaterials - 1));
	world->Step();
	CHECK((uint32_t)world->GetMaterial(0, 4) == MaterialTable::MaxMaterials - 1);
}
