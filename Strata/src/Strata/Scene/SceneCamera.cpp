#include "stpch.h"
#include "Strata/Scene/SceneCamera.h"

#include "Strata/Math/Math.h"

#include <glm/gtc/matrix_transform.hpp>

namespace Strata {

	namespace {

		bool IsUsableSize(float size)
		{
			return std::isfinite(size) && size > 0.0f;
		}

		bool IsUsableClip(float nearClip, float farClip)
		{
			return std::isfinite(nearClip) && std::isfinite(farClip) && nearClip < farClip;
		}

		// What counts of the transform of a camera: where it is and how far it is turned, as
		// for drawing (SceneRenderer::GetViewMatrix).
		struct Placement
		{
			glm::vec2 Position = { 0.0f, 0.0f };
			float Rotation = 0.0f;
		};

		Placement GetPlacement(const glm::mat4& cameraTransform)
		{
			glm::vec3 translation = { 0.0f, 0.0f, 0.0f };
			float rotation = 0.0f;
			glm::vec2 scale = { 1.0f, 1.0f };
			Math::DecomposeTransform(cameraTransform, translation, rotation, scale);
			return { glm::vec2(translation), rotation };
		}

		// Turns a vector counter-clockwise by @p angle radians.
		glm::vec2 Rotate(const glm::vec2& vector, float angle)
		{
			const float cosine = std::cos(angle);
			const float sine = std::sin(angle);
			return { cosine * vector.x - sine * vector.y, sine * vector.x + cosine * vector.y };
		}

	}

	SceneCamera::SceneCamera()
	{
		RecalculateProjection();
	}

	void SceneCamera::SetOrthographic(float size, float nearClip, float farClip)
	{
		// All of it or nothing: a camera is not left with half of what was asked for.
		ST_CORE_VERIFY(IsUsableSize(size), "The size of a camera has to be greater than zero, not {0}", size);
		ST_CORE_VERIFY(IsUsableClip(nearClip, farClip), "The near clip distance of a camera has to be smaller than the far one, not {0} and {1}", nearClip, farClip);
		if (!IsUsableSize(size) || !IsUsableClip(nearClip, farClip))
			return;

		m_OrthographicSize = size;
		m_NearClip = nearClip;
		m_FarClip = farClip;
		RecalculateProjection();
	}

	void SceneCamera::SetViewportSize(uint32_t width, uint32_t height)
	{
		if (width == 0 || height == 0)
			return;

		m_ViewportSize = { width, height };
		RecalculateProjection();
	}

	void SceneCamera::SetOrthographicSize(float size)
	{
		SetOrthographic(size, m_NearClip, m_FarClip);
	}

	void SceneCamera::SetClip(float nearClip, float farClip)
	{
		SetOrthographic(m_OrthographicSize, nearClip, farClip);
	}

	glm::vec2 SceneCamera::ViewportToWorld(const glm::mat4& cameraTransform, const glm::vec2& point) const
	{
		// Pixels count down from the top-left corner of the viewport; the projection maps the
		// view to -1 to 1, up from the bottom. Depth makes no difference to where things are.
		const glm::vec2 size(m_ViewportSize);
		const glm::vec4 projected = { point.x / size.x * 2.0f - 1.0f, 1.0f - point.y / size.y * 2.0f, 0.0f, 1.0f };

		// Measured from the camera first, in the small numbers that floats hold best, and only
		// then from the origin of the world, which can be far away.
		const glm::vec2 offset(glm::inverse(m_Projection) * projected);
		const Placement placement = GetPlacement(cameraTransform);
		return placement.Position + Rotate(offset, placement.Rotation);
	}

	glm::vec2 SceneCamera::WorldToViewport(const glm::mat4& cameraTransform, const glm::vec2& point) const
	{
		const Placement placement = GetPlacement(cameraTransform);
		const glm::vec2 offset = Rotate(point - placement.Position, -placement.Rotation);
		const glm::vec4 projected = m_Projection * glm::vec4(offset, 0.0f, 1.0f);

		const glm::vec2 size(m_ViewportSize);
		return { (projected.x + 1.0f) * 0.5f * size.x, (1.0f - projected.y) * 0.5f * size.y };
	}

	void SceneCamera::RecalculateProjection()
	{
		const float halfHeight = m_OrthographicSize * 0.5f;
		const float halfWidth = halfHeight * GetAspectRatio();
		m_Projection = glm::ortho(-halfWidth, halfWidth, -halfHeight, halfHeight, m_NearClip, m_FarClip);
	}

}
