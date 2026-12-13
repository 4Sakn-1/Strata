#include "Editor/TransformGizmo.h"

#include "Editor/EditorCamera.h"
#include "Editor/EditorScene.h"

#include <Strata/Core/Assert.h>
#include <Strata/Core/Log.h>
#include <Strata/Scene/Scene.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace Strata {

	namespace {

		// The parts of the handles, in multiples of the length of the arrows: how far from a
		// handle the mouse still takes hold of it, how wide the lines are, the heads of the
		// arrows, the ring, the squares at the ends of the axes of scaling and the square in
		// the middle.
		constexpr float c_Reach = 0.08f;
		constexpr float c_LineWidth = 0.04f;
		constexpr float c_HeadLength = 0.18f;
		constexpr float c_HeadHalfWidth = 0.08f;
		constexpr float c_RingRadius = 0.875f;
		constexpr float c_EndSize = 0.14f;
		constexpr float c_CenterSize = 0.2f;

		float DistanceToSegment(const glm::vec2& point, const glm::vec2& start, const glm::vec2& end)
		{
			const glm::vec2 segment = end - start;
			const float lengthSquared = glm::dot(segment, segment);
			const float along = lengthSquared > 0.0f ? std::clamp(glm::dot(point - start, segment) / lengthSquared, 0.0f, 1.0f) : 0.0f;
			return glm::length(point - (start + segment * along));
		}

		// The direction in the viewport, where Y goes down, of an axis of an entity given as a
		// column of its world transform. @p fallback for an axis that has no length.
		glm::vec2 GetViewportDirection(const glm::vec4& axis, const glm::vec2& fallback)
		{
			const glm::vec2 direction(axis.x, -axis.y);
			const float length = glm::length(direction);
			return length > 0.0f && std::isfinite(length) ? direction / length : fallback;
		}

		// The multiple of @p step closest to @p value. Values so large that the steps between
		// them are finer than a float can tell apart are on the grid as they are.
		float Snap(float value, float step)
		{
			const float snapped = std::round(value / step) * step;
			return std::isfinite(snapped) ? snapped : value;
		}

		// The scale of an axis that was @p start, times @p factor, on multiples of @p step when
		// it is not 0. A scale that was not 0 stays at least the smallest one away from 0, on
		// its side: 0 could not be scaled back from.
		float ScaleAxis(float start, float factor, float step)
		{
			const float scaled = start * factor;
			const float value = step > 0.0f ? Snap(scaled, step) : scaled;
			const float smallest = step > 0.0f ? step : TransformGizmo::MinScale;
			if (start == 0.0f || std::abs(value) >= smallest)
				return value;

			const float side = scaled != 0.0f ? scaled : start;
			return side < 0.0f ? -smallest : smallest;
		}

		bool HasHandle(TransformGizmo::Mode mode, TransformGizmo::Handle handle)
		{
			switch (mode)
			{
				case TransformGizmo::Mode::Move:
				case TransformGizmo::Mode::Scale:
					return handle == TransformGizmo::Handle::X || handle == TransformGizmo::Handle::Y || handle == TransformGizmo::Handle::XY;
				case TransformGizmo::Mode::Rotate:
					return handle == TransformGizmo::Handle::Ring;
				case TransformGizmo::Mode::Select:
					break;
			}
			return false;
		}

		ImVec2 ToImVec2(const glm::vec2& point)
		{
			return ImVec2(point.x, point.y);
		}

		ImU32 ToImColor(const glm::vec4& color)
		{
			return ImGui::ColorConvertFloat4ToU32(ImVec4(color.r, color.g, color.b, color.a));
		}

		// A square around @p center, @p size wide, turned to @p direction.
		void DrawSquare(ImDrawList& drawList, const glm::vec2& center, const glm::vec2& direction, float size, ImU32 color)
		{
			const glm::vec2 along = direction * (size * 0.5f);
			const glm::vec2 across(-along.y, along.x);
			drawList.AddQuadFilled(ToImVec2(center - along - across), ToImVec2(center + along - across), ToImVec2(center + along + across), ToImVec2(center - along + across), color);
		}

		// An arrow from @p origin in @p direction, @p length long, ending in a head.
		void DrawArrow(ImDrawList& drawList, const glm::vec2& origin, const glm::vec2& direction, float length, ImU32 color)
		{
			const glm::vec2 side(-direction.y, direction.x);
			const glm::vec2 tip = origin + direction * length;
			const glm::vec2 base = tip - direction * (length * c_HeadLength);
			drawList.AddLine(ToImVec2(origin), ToImVec2(base), color, length * c_LineWidth);
			drawList.AddTriangleFilled(ToImVec2(tip), ToImVec2(base - side * (length * c_HeadHalfWidth)), ToImVec2(base + side * (length * c_HeadHalfWidth)), color);
		}

	}

	void TransformGizmo::SetSize(float pixels)
	{
		if (std::isfinite(pixels) && pixels > 0.0f)
			m_Size = pixels;
	}

	TransformGizmo::Handle TransformGizmo::HitTest(Entity entity, const EditorCamera& camera, const glm::vec2& point) const
	{
		if (m_Mode == Mode::Select)
			return Handle::None;

		const glm::mat4 world = entity.GetWorldTransform();
		const glm::vec2 offset = point - camera.WorldToViewport(glm::vec2(world[3]));
		const float reach = m_Size * c_Reach;
		if (m_Mode == Mode::Rotate)
			return std::abs(glm::length(offset) - m_Size * c_RingRadius) <= reach ? Handle::Ring : Handle::None;

		// The square in the middle comes first: the arrows and the axes start under it.
		const float half = m_Size * c_CenterSize * 0.5f;
		if (std::abs(offset.x) <= half && std::abs(offset.y) <= half)
			return Handle::XY;

		const bool scale = m_Mode == Mode::Scale;
		const glm::vec2 axisX = scale ? GetViewportDirection(world[0], { 1.0f, 0.0f }) : glm::vec2(1.0f, 0.0f);
		const glm::vec2 axisY = scale ? GetViewportDirection(world[1], { 0.0f, -1.0f }) : glm::vec2(0.0f, -1.0f);
		if (DistanceToSegment(offset, glm::vec2(0.0f), axisX * m_Size) <= reach)
			return Handle::X;
		if (DistanceToSegment(offset, glm::vec2(0.0f), axisY * m_Size) <= reach)
			return Handle::Y;
		return Handle::None;
	}

	void TransformGizmo::Begin(EditorScene& scene, Entity entity, Handle handle, const EditorCamera& camera, const glm::vec2& point)
	{
		ST_VERIFY(HasHandle(m_Mode, handle), "TransformGizmo::Begin needs a handle of the mode of the gizmo");
		ST_VERIFY(entity.IsValid() && entity.GetScene() == scene.GetScene().get(), "TransformGizmo::Begin needs an entity of the scene");
		End(scene);

		const glm::mat4 world = entity.GetWorldTransform();
		m_Handle = handle;
		m_DragMode = m_Mode;
		m_Entity = entity.GetUUID();
		m_StartTransform = entity.GetComponent<TransformComponent>();
		m_StartPosition = glm::vec3(world[3]);
		m_StartPoint = point;
		m_StartPointer = camera.ViewportToWorld(point);
		m_AxisX = GetViewportDirection(world[0], { 1.0f, 0.0f });
		m_AxisY = GetViewportDirection(world[1], { 0.0f, -1.0f });
		m_LastPointer = m_StartPointer;
		m_Angle = 0.0f;
		const Entity parent = entity.GetParent();
		m_RotationSign = parent && glm::determinant(glm::mat2(parent.GetWorldTransform())) < 0.0f ? -1.0f : 1.0f;

		const char* action = m_DragMode == Mode::Move ? "Move" : (m_DragMode == Mode::Rotate ? "Rotate" : "Scale");
		m_StepName = fmt::format("{0} {1}", action, entity.GetName());
		if (scene.IsChanging())
			scene.EndChange();
		scene.BeginChange(m_StepName);
		scene.Record(entity);
	}

	void TransformGizmo::Drag(EditorScene& scene, const EditorCamera& camera, const glm::vec2& point, bool snap, float gridSpacing)
	{
		ST_VERIFY(IsDragging(), "TransformGizmo::Drag needs a handle that is held");
		ST_VERIFY(std::isfinite(gridSpacing) && gridSpacing > 0.0f, "TransformGizmo::Drag needs a grid spacing greater than 0, not {0}", gridSpacing);

		const Entity entity = scene.GetScene()->FindEntity(m_Entity);
		if (!entity)
		{
			End(scene);
			return;
		}

		// What ended the change meanwhile, as saving does, leaves the rest of the drag to a
		// change of its own.
		if (!scene.IsChanging())
		{
			scene.BeginChange(m_StepName);
			scene.Record(entity);
		}

		TransformComponent& transform = entity.GetComponent<TransformComponent>();
		const glm::vec2 pointer = camera.ViewportToWorld(point);
		switch (m_DragMode)
		{
			case Mode::Move:   Move(transform, entity, pointer, snap, gridSpacing); break;
			case Mode::Rotate: Rotate(transform, pointer, snap); break;
			case Mode::Scale:  Resize(transform, point, snap); break;
			case Mode::Select: break;
		}
	}

	void TransformGizmo::End(EditorScene& scene)
	{
		if (!IsDragging())
			return;

		m_Handle = Handle::None;
		if (scene.IsChanging())
			scene.EndChange();
	}

	void TransformGizmo::Move(TransformComponent& transform, Entity entity, const glm::vec2& pointer, bool snap, float gridSpacing) const
	{
		const glm::vec2 moved = pointer - m_StartPointer;
		glm::vec2 position(m_StartPosition);
		if (m_Handle != Handle::Y)
			position.x = snap ? Snap(position.x + moved.x, gridSpacing) : position.x + moved.x;
		if (m_Handle != Handle::X)
			position.y = snap ? Snap(position.y + moved.y, gridSpacing) : position.y + moved.y;

		// A move as far as a float cannot hold leaves the entity where it is.
		if (!std::isfinite(position.x) || !std::isfinite(position.y))
			return;

		// Where it began, the entity is as it was, which the way through the space of the
		// parent would round.
		if (position == glm::vec2(m_StartPosition))
		{
			transform.Translation = m_StartTransform.Translation;
			return;
		}

		// The translation is in the space of the parent, which a parent without an area
		// cannot take a position in the world back to.
		glm::vec2 translation = position;
		if (const Entity parent = entity.GetParent())
		{
			const glm::mat4 parentWorld = parent.GetWorldTransform();
			const glm::mat2 basis(parentWorld);
			if (glm::determinant(basis) == 0.0f)
				return;

			translation = glm::inverse(basis) * (position - glm::vec2(parentWorld[3]));
			if (!std::isfinite(translation.x) || !std::isfinite(translation.y))
				return;
		}

		transform.Translation.x = translation.x;
		transform.Translation.y = translation.y;
	}

	void TransformGizmo::Rotate(TransformComponent& transform, const glm::vec2& pointer, bool snap)
	{
		// The angle between where the mouse was and where it is, around the entity; over the
		// entity itself, the mouse turns nothing.
		const glm::vec2 center(m_StartPosition);
		const glm::vec2 from = m_LastPointer - center;
		const glm::vec2 to = pointer - center;
		if (glm::dot(from, from) > 0.0f && glm::dot(to, to) > 0.0f)
		{
			m_Angle += std::atan2(from.x * to.y - from.y * to.x, glm::dot(from, to));
			m_LastPointer = pointer;
		}

		const float angle = snap ? Snap(m_Angle, glm::radians(SnapDegrees)) : m_Angle;
		transform.Rotation = m_StartTransform.Rotation + angle * m_RotationSign;
	}

	void TransformGizmo::Resize(TransformComponent& transform, const glm::vec2& point, bool snap) const
	{
		const glm::vec2 moved = point - m_StartPoint;
		const float step = snap ? SnapScale : 0.0f;
		const glm::vec2& start = m_StartTransform.Scale;
		glm::vec2 scale = transform.Scale;
		switch (m_Handle)
		{
			case Handle::X:
				scale.x = ScaleAxis(start.x, 1.0f + glm::dot(moved, m_AxisX) / m_Size, step);
				break;
			case Handle::Y:
				scale.y = ScaleAxis(start.y, 1.0f + glm::dot(moved, m_AxisY) / m_Size, step);
				break;
			case Handle::XY:
			{
				// Right and up make it larger, wherever the axes of the entity point.
				const float factor = 1.0f + (moved.x - moved.y) / m_Size;
				scale = { ScaleAxis(start.x, factor, step), ScaleAxis(start.y, factor, step) };
				break;
			}
			case Handle::None:
			case Handle::Ring:
				break;
		}

		// A scale larger than a float can hold leaves the entity as it is.
		if (std::isfinite(scale.x) && std::isfinite(scale.y))
			transform.Scale = scale;
	}

	void TransformGizmo::Draw(ImDrawList& drawList, const glm::vec2& viewMin, Entity entity, const EditorCamera& camera, Handle highlighted) const
	{
		if (m_Mode == Mode::Select)
			return;

		const glm::mat4 world = entity.GetWorldTransform();
		const glm::vec2 origin = viewMin + camera.WorldToViewport(glm::vec2(world[3]));
		const auto color = [highlighted](Handle handle, const glm::vec4& normal)
		{
			return ToImColor(handle == highlighted ? HighlightColor : normal);
		};

		// The ring is drawn on its radius, where the mouse finds it, rather than inside, as
		// ImGui draws circles otherwise.
		if (m_Mode == Mode::Rotate)
		{
			drawList.AddCircle(ToImVec2(origin), m_Size * c_RingRadius, color(Handle::Ring, RingColor), 0, m_Size * c_LineWidth, ImDrawFlags_StrokeCenter);
			return;
		}

		const bool scale = m_Mode == Mode::Scale;
		const glm::vec2 axisX = scale ? GetViewportDirection(world[0], { 1.0f, 0.0f }) : glm::vec2(1.0f, 0.0f);
		const glm::vec2 axisY = scale ? GetViewportDirection(world[1], { 0.0f, -1.0f }) : glm::vec2(0.0f, -1.0f);
		for (const auto& [handle, axis, normal] : { std::tuple(Handle::X, axisX, XColor), std::tuple(Handle::Y, axisY, YColor) })
		{
			if (scale)
			{
				const glm::vec2 end = origin + axis * m_Size;
				drawList.AddLine(ToImVec2(origin), ToImVec2(end), color(handle, normal), m_Size * c_LineWidth);
				DrawSquare(drawList, end, axis, m_Size * c_EndSize, color(handle, normal));
			}
			else
			{
				DrawArrow(drawList, origin, axis, m_Size, color(handle, normal));
			}
		}

		// The square in the middle lies along the axes of the view, as the mouse finds it.
		DrawSquare(drawList, origin, { 1.0f, 0.0f }, m_Size * c_CenterSize, color(Handle::XY, XYColor));
	}

}
