#include "GraphicsTestUtils.h"

#include <Strata/Renderer/GraphicsContext.h>
#include <Strata/Renderer/Renderer.h>
#include <Strata/Utils/PlatformUtils.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/interfaces/catch_interfaces_capture.hpp>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

namespace Strata::Tests {

	ApplicationSpecification GetHeadlessSpecification(const std::string& name)
	{
		ApplicationSpecification specification;
		specification.Name = name;
		specification.Headless = true;
		specification.FixedTimestep = 1.0f / 60.0f;
		specification.EnableGraphics = true;
		specification.EnableGraphicsValidation = true;
		return specification;
	}

	void EndWithoutGraphicsDevice()
	{
		if (!PlatformUtils::GetEnvironment("STRATA_REQUIRE_GPU").empty())
			FAIL("No Vulkan 1.3 capable graphics device is available and STRATA_REQUIRE_GPU is set");

		SKIP("No Vulkan 1.3 capable graphics device is available");
	}

	GraphicsFixture::GraphicsFixture()
	{
		Create(GetHeadlessSpecification());
	}

	GraphicsFixture::GraphicsFixture(const ApplicationSpecification& specification)
	{
		Create(specification);
	}

	void GraphicsFixture::Create(const ApplicationSpecification& specification)
	{
		m_Application = CreateScope<Application>(specification);

		if (!m_Application->HasGraphicsContext())
		{
			m_Application.reset();
			EndWithoutGraphicsDevice();
		}

		// Without the validation layer, misuse of the GPU goes unnoticed.
		if (specification.EnableGraphicsValidation && !m_Application->GetGraphicsContext().IsValidationEnabled()
			&& !PlatformUtils::GetEnvironment("STRATA_REQUIRE_GPU_VALIDATION").empty())
		{
			m_Application.reset();
			FAIL("The validation layer of Vulkan is not installed and STRATA_REQUIRE_GPU_VALIDATION is set");
		}
	}

	GraphicsFixture::~GraphicsFixture()
	{
		if (!m_Application)
			return;

		m_Application.reset();

		// Validation layer messages are logged as errors, so this covers GPU API misuse too.
		const uint64_t errorCount = m_Errors.GetErrorCount();
		INFO("The engine logged " << errorCount << " error(s), expected " << m_ExpectedErrors << ". See StrataTests.log, or the log of a run of the test alone: Logs/"
			<< GetLogFileName(Catch::getResultCapture().getCurrentTestName()) << ".");
		CHECK(errorCount == m_ExpectedErrors);
	}

	TestCanvas::TestCanvas(uint32_t size, TextureFilter filter)
		: m_Size(size)
	{
		FramebufferSpecification specification;
		specification.Width = size;
		specification.Height = size;
		specification.Filter = filter;
		specification.DebugName = "TestCanvas";
		m_Framebuffer = Framebuffer::Create(specification);
		REQUIRE(m_Framebuffer);

		const float halfSize = (float)size * 0.5f;
		m_ViewProjection = glm::ortho(-halfSize, halfSize, -halfSize, halfSize, -1.0f, 1.0f);

		Clear();
	}

	void TestCanvas::Clear(const glm::vec4& color)
	{
		m_Framebuffer->Clear(color);
	}

	Image TestCanvas::Capture(const std::string& name)
	{
		Image image = m_Framebuffer->ReadPixels();
		REQUIRE(image.IsValid());

		image.SavePNG(GetOutputDirectory() / "images" / (name + ".png"));
		return image;
	}

	glm::ivec2 TestCanvas::WorldToPixel(float x, float y) const
	{
		const float halfSize = (float)m_Size * 0.5f;
		return { (int)std::floor(x + halfSize), (int)std::floor(halfSize - y) };
	}

	glm::mat4 MakeTransform(const glm::vec3& position, const glm::vec2& size, float rotationDegrees)
	{
		return glm::translate(glm::mat4(1.0f), position)
			* glm::rotate(glm::mat4(1.0f), glm::radians(rotationDegrees), { 0.0f, 0.0f, 1.0f })
			* glm::scale(glm::mat4(1.0f), { size.x, size.y, 1.0f });
	}

	glm::ivec4 PixelAt(const Image& image, float x, float y)
	{
		const float halfWidth = (float)image.GetWidth() * 0.5f;
		const float halfHeight = (float)image.GetHeight() * 0.5f;
		const int pixelX = (int)std::floor(x + halfWidth);
		const int pixelY = (int)std::floor(halfHeight - y);

		REQUIRE(pixelX >= 0);
		REQUIRE(pixelY >= 0);
		REQUIRE(pixelX < (int)image.GetWidth());
		REQUIRE(pixelY < (int)image.GetHeight());

		return glm::ivec4(image.GetPixel((uint32_t)pixelX, (uint32_t)pixelY));
	}

	glm::vec2 PixelCenterAt(const Image& image, float x, float y)
	{
		const float halfWidth = (float)image.GetWidth() * 0.5f;
		const float halfHeight = (float)image.GetHeight() * 0.5f;
		const float pixelX = std::floor(x + halfWidth);
		const float pixelY = std::floor(halfHeight - y);

		return { pixelX + 0.5f - halfWidth, halfHeight - pixelY - 0.5f };
	}

	bool ColorsMatch(const glm::ivec4& actual, const glm::ivec4& expected, int tolerance)
	{
		for (int channel = 0; channel < 4; channel++)
		{
			if (std::abs(actual[channel] - expected[channel]) > tolerance)
				return false;
		}
		return true;
	}

	std::string ToString(const glm::ivec4& color)
	{
		return "(" + std::to_string(color.r) + ", " + std::to_string(color.g) + ", " + std::to_string(color.b) + ", " + std::to_string(color.a) + ")";
	}

}
