#include "TestUtils.h"

#include <Strata/Scene/Components.h>
#include <Strata/Scene/Registry.h>

#include <catch2/catch_test_macros.hpp>

using namespace Strata;
using namespace Strata::Tests;

TEST_CASE("Entity handles have room for more entities and more reuse than a game needs", "[scene][registry]")
{
	STATIC_REQUIRE(sizeof(EntityHandle) == 8);

	// Half of a handle says which place in the registry it stands for, the other half how
	// often that place has been handed out.
	STATIC_REQUIRE(entt::entt_traits<EntityHandle>::entity_mask == 0xFFFFFFFF);
	STATIC_REQUIRE(entt::entt_traits<EntityHandle>::version_mask == 0xFFFFFFFF);
}

TEST_CASE("The registry tells a destroyed entity from the one created in its place", "[scene][registry]")
{
	Registry registry;

	const EntityHandle first = registry.create();
	registry.emplace<TagComponent>(first, "First");
	registry.destroy(first);

	const EntityHandle second = registry.create();
	CHECK(second != first);
	CHECK_FALSE(registry.valid(first));
	CHECK(registry.valid(second));
	CHECK_FALSE(registry.valid(entt::null));

	// The same place, used a second time.
	CHECK(entt::to_entity(second) == entt::to_entity(first));
	CHECK(entt::to_version(second) != entt::to_version(first));
}

#ifdef ST_ENABLE_ASSERTS

TEST_CASE("EnTT reports the misuse it notices the way the engine does", "[scene][registry]")
{
	Registry registry;
	const EntityHandle entity = registry.create();
	registry.destroy(entity);

	// With assert(), which is what EnTT uses when left to itself, this would stop the tests
	// with a dialog.
	CHECK_THROWS_AS(registry.emplace<TagComponent>(entity, "Too late"), AssertionException);
}

#endif
