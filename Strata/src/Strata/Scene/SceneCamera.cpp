#include "stpch.h"
#include "Strata/Scene/SceneCamera.h"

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

		m_AspectRatio = (float)width / (float)height;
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

	void SceneCamera::RecalculateProjection()
	{
		const float halfHeight = m_OrthographicSize * 0.5f;
		const float halfWidth = halfHeight * m_AspectRatio;
		m_Projection = glm::ortho(-halfWidth, halfWidth, -halfHeight, halfHeight, m_NearClip, m_FarClip);
	}

}
