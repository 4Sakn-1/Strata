#pragma once

#include <Strata/Scene/Entity.h>

#include <glm/glm.hpp>

#include <optional>

namespace Strata {

	class Scene;

	/// A rectangle in the space of an entity, given by its lower and its upper corner.
	struct EntityBounds
	{
		glm::vec2 Min = { 0.0f, 0.0f };
		glm::vec2 Max = { 0.0f, 0.0f };
	};

	/// The rectangle that the sprite, the circle and the text of an entity cover in its own
	/// space, whether they are visible or not. None for an entity that has none of them, or
	/// only an empty text.
	std::optional<EntityBounds> GetDrawBounds(Entity entity);

	/// The entity that is seen at a point of the world: of the visible sprites, circles and
	/// texts of the active entities that cover the point, that of the one SceneRenderer draws
	/// last there. Rings are seen where they are drawn, not in their middle, and sprites and
	/// texts all over their rectangles. Returns an entity that is not valid where nothing is
	/// seen. Hierarchies of any depth are gone through without recursion.
	Entity PickEntity(Scene& scene, const glm::vec2& point);

}
