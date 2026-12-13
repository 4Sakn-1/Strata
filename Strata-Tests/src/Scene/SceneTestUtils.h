#pragma once

#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>

#include <string>
#include <string_view>
#include <vector>

namespace Strata::Tests {

	/// Creates an entity that has every component there is, with a value in every member
	/// that is not the one it starts out with. Different seeds give different values.
	Entity CreateEntityWithEverything(Scene& scene, std::string_view name, int seed = 0);

	/// An entity and everything below it, in the order of the hierarchy.
	std::vector<Entity> GetHierarchy(Entity root);
	/// Every entity of a scene, in the order of the hierarchy.
	std::vector<Entity> GetAllEntities(Scene& scene);
	/// The names of entities, for comparing an order with the expected one.
	std::vector<std::string> GetNames(const std::vector<Entity>& entities);

	/// Checks that two lists of entities are the same entity for entity: name, activity,
	/// transform, components and the place of each parent in its list. The identifiers have
	/// to be the same as well, or with @p sameIdentifiers false all different, as those of
	/// copies are.
	void CheckSameEntities(const std::vector<Entity>& actual, const std::vector<Entity>& expected, bool sameIdentifiers);

	/// Checks that two scenes hold the same entities in the same hierarchy and have the
	/// same settings.
	void CheckSameScene(Scene& actual, Scene& expected);

}
