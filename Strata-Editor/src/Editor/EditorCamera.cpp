#include "Editor/EditorCamera.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace Strata {

	namespace {

		// The share of the view that a framed rectangle leaves free around it.
		constexpr float c_FrameMargin = 1.25f;

	}

	void EditorCamera::SetViewportSize(uint32_t width, uint32_t height)
	{
		if (width == 0 || height == 0)
			return;

		m_ViewportSize = { width, height };
	}

	void EditorCamera::SetPosition(const glm::vec2& position)
	{
		if (std::isfinite(position.x) && std::isfinite(position.y))
			m_Position = position;
	}

	void EditorCamera::SetSize(float size)
	{
		if (std::isfinite(size))
			m_Size = std::clamp(size, MinSize, MaxSize);
	}

	glm::mat4 EditorCamera::GetViewProjection() const
	{
		const float halfHeight = m_Size * 0.5f;
		const float halfWidth = halfHeight * (float)m_ViewportSize.x / (float)m_ViewportSize.y;
		const glm::mat4 projection = glm::ortho(-halfWidth, halfWidth, -halfHeight, halfHeight, -1.0f, 1.0f);
		return projection * glm::translate(glm::mat4(1.0f), { -m_Position.x, -m_Position.y, 0.0f });
	}

	float EditorCamera::GetUnitsPerPixel() const
	{
		return m_Size / (float)m_ViewportSize.y;
	}

	glm::vec2 EditorCamera::ViewportToWorld(const glm::vec2& point) const
	{
		const glm::vec2 center = glm::vec2(m_ViewportSize) * 0.5f;
		const glm::vec2 offset = point - center;
		return m_Position + glm::vec2(offset.x, -offset.y) * GetUnitsPerPixel();
	}

	glm::vec2 EditorCamera::WorldToViewport(const glm::vec2& point) const
	{
		const glm::vec2 center = glm::vec2(m_ViewportSize) * 0.5f;
		const glm::vec2 offset = (point - m_Position) / GetUnitsPerPixel();
		return center + glm::vec2(offset.x, -offset.y);
	}

	void EditorCamera::Pan(const glm::vec2& pixels)
	{
		SetPosition(m_Position - glm::vec2(pixels.x, -pixels.y) * GetUnitsPerPixel());
	}

	void EditorCamera::Zoom(float steps, const glm::vec2& anchor)
	{
		if (!std::isfinite(steps))
			return;

		// So many steps that the factor overflows still zoom as far as the limits go.
		const glm::vec2 before = ViewportToWorld(anchor);
		m_Size = std::clamp(m_Size / std::pow(ZoomFactor, steps), MinSize, MaxSize);
		const glm::vec2 after = ViewportToWorld(anchor);
		SetPosition(m_Position + before - after);
	}

	void EditorCamera::Frame(const glm::vec2& min, const glm::vec2& max)
	{
		const glm::vec2 lower = glm::min(min, max);
		const glm::vec2 upper = glm::max(min, max);
		SetPosition((lower + upper) * 0.5f);

		const glm::vec2 extent = upper - lower;
		if (extent.x <= 0.0f && extent.y <= 0.0f)
			return;

		// High enough for the rectangle, and wide enough, which the shape of the viewport
		// turns into a height.
		const float aspectRatio = (float)m_ViewportSize.x / (float)m_ViewportSize.y;
		SetSize(std::max(extent.y, extent.x / aspectRatio) * c_FrameMargin);
	}

}
