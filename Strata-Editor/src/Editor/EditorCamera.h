#pragma once

#include <glm/glm.hpp>

#include <cstdint>

namespace Strata {

	/// The view of a scene in the editor, which is not one of the cameras of the scene: a
	/// window onto the world that the user moves around and zooms.
	///
	/// Points of the viewport are in pixels from its top-left corner, with Y going down, as
	/// the mouse gives them; the world is Y-up.
	class EditorCamera
	{
	public:
		/// The smallest and the largest height of the view, in world units.
		static constexpr float MinSize = 0.01f;
		/// The height of the view at first: that of the default SceneCamera.
		static constexpr float DefaultSize = 10.0f;
		static constexpr float MaxSize = 100000.0f;
		/// How much one step of the mouse wheel zooms.
		static constexpr float ZoomFactor = 1.2f;

		/// Fits the view to a viewport of this size in pixels. A size without area, such as
		/// that of a panel that is folded away, changes nothing.
		void SetViewportSize(uint32_t width, uint32_t height);
		/// The size of the viewport in pixels that the view was last fitted to: 1280 by 720
		/// before then.
		const glm::uvec2& GetViewportSize() const { return m_ViewportSize; }

		/// The point of the world in the middle of the view.
		const glm::vec2& GetPosition() const { return m_Position; }
		/// Moves the view. Points that are not finite are not used.
		void SetPosition(const glm::vec2& position);
		/// The height of the view in world units.
		float GetSize() const { return m_Size; }
		/// Sets the height of the view, limited to MinSize and MaxSize. Sizes that are not
		/// finite are not used.
		void SetSize(float size);

		/// The matrix that takes the world to the clip space of the renderer.
		glm::mat4 GetViewProjection() const;
		/// How many world units one pixel of the viewport covers.
		float GetUnitsPerPixel() const;
		/// The point of the world that is seen at a point of the viewport.
		glm::vec2 ViewportToWorld(const glm::vec2& point) const;
		/// The point of the viewport where a point of the world is seen.
		glm::vec2 WorldToViewport(const glm::vec2& point) const;

		/// Moves the view as when the world is dragged along by @p pixels: what was under the
		/// mouse stays under it.
		void Pan(const glm::vec2& pixels);
		/// Zooms in by @p steps of the mouse wheel, or out for negative steps, keeping the
		/// point of the world at @p anchor, a point of the viewport, where it is.
		void Zoom(float steps, const glm::vec2& anchor);
		/// Shows a rectangle of the world, given by two of its corners: centered, and as large
		/// as fits with a margin around it. A rectangle without area keeps the size.
		void Frame(const glm::vec2& min, const glm::vec2& max);
	private:
		glm::uvec2 m_ViewportSize = { 1280, 720 };
		glm::vec2 m_Position = { 0.0f, 0.0f };
		float m_Size = DefaultSize;
	};

}
