#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Renderer/Framebuffer.h"
#include "Strata/Scene/Scene.h"

#include <glm/glm.hpp>

namespace Strata {

	/// Draws scenes with Renderer2D.
	///
	/// Drawn are the sprites, circles and texts of the entities that are active (see
	/// Entity::IsActiveInHierarchy) and marked as visible, in the ambient color of the scene
	/// and the light of the enabled lights of active entities. Where sorting layer, order in
	/// layer and Z leave it open what is in front, it is what comes later in the hierarchy.
	/// Through a camera, only entities between its clip distances are drawn; lights shine
	/// wherever their entities are.
	class SceneRenderer
	{
	public:
		/// Draws a scene as its primary camera sees it (Scene::GetPrimaryCameraEntity), on
		/// the background color of that camera. The camera takes the shape of @p target for
		/// this (SceneCamera::SetViewportSize).
		///
		/// Returns false and leaves @p target alone when the scene has no primary camera,
		/// and also, after logging an error, when @p target cannot be drawn into.
		static bool Render(Scene& scene, const Ref<Framebuffer>& target);

		/// Draws a scene through a view that is not one of its cameras, that of an editor for
		/// example, over what @p target holds already. Nothing is left out for its Z. Returns
		/// false, after logging an error, when @p target cannot be drawn into.
		static bool Render(const Scene& scene, const Ref<Framebuffer>& target, const glm::mat4& viewProjection);

		/// The matrix that takes the world to the space of a camera, given the world
		/// transform of its entity. It undoes where the entity is and how it is turned, but
		/// not its scale: scaling a camera, or what it is a child of, does not zoom.
		static glm::mat4 GetViewMatrix(const glm::mat4& cameraTransform);
	private:
		// Draws the entities whose Z in the world lies between @p minZ and @p maxZ.
		static void DrawScene(const Scene& scene, const Ref<Framebuffer>& target, const glm::mat4& viewProjection, float minZ, float maxZ);
	};

}
