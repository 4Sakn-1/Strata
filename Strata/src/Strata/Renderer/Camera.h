#pragma once

#include <glm/glm.hpp>

namespace Strata {

	/// A projection. Where the camera is and which way it faces comes from a transform.
	class Camera
	{
	public:
		Camera() = default;
		/// A camera with @p projection, which maps view space to clip space.
		Camera(const glm::mat4& projection)
			: m_Projection(projection) {}

		virtual ~Camera() = default;

		/// The projection matrix. Identity for a camera made without one.
		const glm::mat4& GetProjection() const { return m_Projection; }
	protected:
		glm::mat4 m_Projection = glm::mat4(1.0f);
	};

}
