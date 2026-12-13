#pragma once

#include <Strata/Core/UUID.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>

#include <glm/glm.hpp>

#include <string>

struct ImDrawList;

namespace Strata {

	class EditorCamera;
	class EditorScene;

	/// The handles that the view of the editor shows on the selected entity, which move, turn
	/// and scale it with the mouse. Every drag becomes one step of the history of the scene.
	///
	/// Points are in pixels of the viewport, as EditorCamera takes them. Arrows move the
	/// entity along the axes of the world and the square between them both ways; the ring
	/// turns it around its position; the axes of scaling scale it along its own axes, and the
	/// square between them both ways, in proportion. With snapping, moves end on the lines of
	/// the grid, turns go in steps of SnapDegrees from where they began, and scales end on
	/// multiples of SnapScale. Scaling multiplies: an axis whose scale is 0 stays so, and one
	/// whose scale is not does not become 0, which the entity could not be scaled back from.
	class TransformGizmo
	{
	public:
		/// What the handles do.
		enum class Mode
		{
			/// There are none: clicks into the view only select.
			Select = 0,
			Move,
			Rotate,
			Scale
		};

		/// A part of the handles that the mouse can take hold of: the arrow or the axis of X,
		/// that of Y, the square in the middle that goes both ways, or the ring that turns.
		enum class Handle
		{
			None = 0,
			X,
			Y,
			XY,
			Ring
		};

		static constexpr float SnapDegrees = 15.0f;
		static constexpr float SnapScale = 0.1f;
		/// How close to 0 scaling without snapping takes an axis of the entity, on either side;
		/// with snapping, it is SnapScale.
		static constexpr float MinScale = 0.001f;

		/// The colors of the handles of X, of Y, of both axes and of the ring, and that of
		/// the handle that the mouse is over or holds.
		static constexpr glm::vec4 XColor = { 0.9f, 0.25f, 0.25f, 1.0f };
		static constexpr glm::vec4 YColor = { 0.3f, 0.8f, 0.3f, 1.0f };
		static constexpr glm::vec4 XYColor = { 0.3f, 0.55f, 0.95f, 1.0f };
		static constexpr glm::vec4 RingColor = { 0.3f, 0.55f, 0.95f, 1.0f };
		static constexpr glm::vec4 HighlightColor = { 1.0f, 0.85f, 0.2f, 1.0f };

		/// What the handles do: Move at first.
		Mode GetMode() const { return m_Mode; }
		/// Changes what the handles do. A drag that is under way goes on as it began.
		void SetMode(Mode mode) { m_Mode = mode; }

		/// How long the arrows are, in pixels; the other parts are in proportion. Dragging an
		/// axis of scaling outwards by this length doubles the scale along it, and so does
		/// dragging the square of scaling right or up for both axes.
		float GetSize() const { return m_Size; }
		/// Sizes that are not finite numbers greater than 0 are not used.
		void SetSize(float pixels);

		/// The handle at @p point for @p entity, as the view shows it through @p camera. None
		/// in the mode Select.
		Handle HitTest(Entity entity, const EditorCamera& camera, const glm::vec2& point) const;

		/// Takes hold of @p handle of @p entity, an entity of @p scene, at @p point: starts the
		/// change of the scene that Drag goes on with and End finishes. A change that is open
		/// ends first, and so does a drag. Taking hold of a handle that the mode has none of is
		/// a mistake of the caller.
		void Begin(EditorScene& scene, Entity entity, Handle handle, const EditorCamera& camera, const glm::vec2& point);
		/// Moves, turns or scales the entity as far as the mouse has gone from where Begin took
		/// hold to @p point, snapping when @p snap; moves snap to the lines of a grid with
		/// @p gridSpacing between them, which has to be a finite number greater than 0. An
		/// entity whose parent has no area cannot move. Lets go when the entity is no longer
		/// in the scene. Calling it while nothing is held is a mistake of the caller.
		void Drag(EditorScene& scene, const EditorCamera& camera, const glm::vec2& point, bool snap, float gridSpacing);
		/// Lets go: the change becomes a step of the history if it changed anything. Does
		/// nothing while nothing is held.
		void End(EditorScene& scene);

		/// Whether a drag is under way: from Begin until End, or until Drag lets go of an entity
		/// that is no longer in the scene.
		bool IsDragging() const { return m_Handle != Handle::None; }
		/// The handle that is held, or None.
		Handle GetHeldHandle() const { return m_Handle; }

		/// Draws the handles of @p entity, as the view shows it through @p camera, into
		/// @p drawList, whose coordinates are those of the viewport moved by @p viewMin.
		/// @p highlighted takes HighlightColor. Draws nothing in the mode Select.
		void Draw(ImDrawList& drawList, const glm::vec2& viewMin, Entity entity, const EditorCamera& camera, Handle highlighted) const;
	private:
		void Move(TransformComponent& transform, Entity entity, const glm::vec2& pointer, bool snap, float gridSpacing) const;
		void Rotate(TransformComponent& transform, const glm::vec2& pointer, bool snap);
		void Resize(TransformComponent& transform, const glm::vec2& point, bool snap) const;
	private:
		Mode m_Mode = Mode::Move;
		float m_Size = 80.0f;

		// The drag under way: what it holds, in which mode, and how things were when it began.
		Handle m_Handle = Handle::None;
		Mode m_DragMode = Mode::Select;
		UUID m_Entity = UUID::Null();
		std::string m_StepName;
		TransformComponent m_StartTransform;
		// The position of the entity in the world.
		glm::vec3 m_StartPosition = { 0.0f, 0.0f, 0.0f };
		// Where the mouse took hold, in the viewport and in the world.
		glm::vec2 m_StartPoint = { 0.0f, 0.0f };
		glm::vec2 m_StartPointer = { 0.0f, 0.0f };
		// The directions of the axes of the entity in the viewport.
		glm::vec2 m_AxisX = { 1.0f, 0.0f };
		glm::vec2 m_AxisY = { 0.0f, -1.0f };
		// Turning adds up the angles between the positions of the mouse, so that it can go
		// round more than once. A mirrored parent turns its children the other way.
		glm::vec2 m_LastPointer = { 0.0f, 0.0f };
		float m_Angle = 0.0f;
		float m_RotationSign = 1.0f;
	};

}
