#pragma once

#include "Strata/Renderer/Camera.h"

#include <cstdint>

namespace Strata {

	/// The camera of a CameraComponent: an orthographic view that is a given number of world
	/// units high and as wide as the shape of what it draws into makes it.
	class SceneCamera : public Camera
	{
	public:
		SceneCamera();

		/// Sets the height of the view and the range of Z it shows in one go.
		void SetOrthographic(float size, float nearClip, float farClip);

		/// Fits the view to a target of this size in pixels. SceneRenderer does this for the
		/// camera it draws through. A size without area, such as that of a minimized window,
		/// changes nothing.
		void SetViewportSize(uint32_t width, uint32_t height);
		/// The size in pixels of the target that the view was last fitted to: 1280 by 720
		/// before then.
		const glm::uvec2& GetViewportSize() const { return m_ViewportSize; }

		/// Height of the view in world units. It has to be greater than zero.
		float GetOrthographicSize() const { return m_OrthographicSize; }
		/// Changes the height of the view and keeps the clip distances. A size that is not a
		/// finite number greater than zero is a mistake of the caller and changes nothing.
		void SetOrthographicSize(float size);

		/// An entity is drawn while it is no nearer to the camera than the near clip distance
		/// and no farther than the far one. The camera looks down the Z axis, so the distance
		/// of an entity is the Z of the camera minus its own, and negative for what is behind
		/// the camera. The near distance has to be the smaller.
		float GetNearClip() const { return m_NearClip; }
		/// The far clip distance, which is always greater than the near one.
		float GetFarClip() const { return m_FarClip; }
		/// Changes both clip distances at once, as one has to stay smaller than the other.
		/// Distances that are not finite, or a near one that is not the smaller, are a mistake
		/// of the caller and change nothing.
		void SetClip(float nearClip, float farClip);

		/// Width of the view divided by its height, which is the shape of the viewport.
		float GetAspectRatio() const { return (float)m_ViewportSize.x / (float)m_ViewportSize.y; }

		/// The point of the world that the camera shows at a point of its viewport, given in
		/// pixels from the top-left corner with Y going down, as Input::GetMousePosition gives
		/// the cursor over the picture of a game. @p cameraTransform is the world transform of
		/// the entity of the camera, of which only where it is and how it is turned count, as
		/// for drawing (SceneRenderer::GetViewMatrix). Points outside of the viewport give the
		/// points of the world that lie as far outside of the view.
		glm::vec2 ViewportToWorld(const glm::mat4& cameraTransform, const glm::vec2& point) const;
		/// The point of the viewport, in pixels from its top-left corner, at which the camera
		/// shows a point of the world: the reverse of ViewportToWorld.
		glm::vec2 WorldToViewport(const glm::mat4& cameraTransform, const glm::vec2& point) const;

		/// Cameras are equal when their settings are: the size of the target they were last
		/// fitted to does not count, as it is not theirs to keep.
		bool operator==(const SceneCamera& other) const
		{
			return m_OrthographicSize == other.m_OrthographicSize && m_NearClip == other.m_NearClip && m_FarClip == other.m_FarClip;
		}
	private:
		void RecalculateProjection();
	private:
		float m_OrthographicSize = 10.0f;
		float m_NearClip = -1000.0f;
		float m_FarClip = 1000.0f;
		glm::uvec2 m_ViewportSize = { 1280, 720 };
	};

}
