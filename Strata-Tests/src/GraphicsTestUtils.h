#pragma once

#include "TestUtils.h"

#include <Strata/Core/Application.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Renderer/Image.h>

#include <glm/glm.hpp>

#include <string>

namespace Strata::Tests {

	/// Specification of the application used by GPU tests: headless, deterministic timing and
	/// every validation facility switched on.
	ApplicationSpecification GetHeadlessSpecification(const std::string& name = "StrataTests");

	/// Ends a test that needs a graphics device on a machine that has none: skips it, or
	/// fails it where the environment variable STRATA_REQUIRE_GPU is set.
	void EndWithoutGraphicsDevice();

	/// Creates a headless application with a GPU device for the duration of a test.
	///
	/// The test is skipped when the machine has no Vulkan 1.3 capable device (set the
	/// STRATA_REQUIRE_GPU environment variable to turn that into a failure). When the fixture
	/// is destroyed it checks that the engine and the validation layers reported exactly as
	/// many errors as the test announced with ExpectErrors.
	class GraphicsFixture
	{
	public:
		GraphicsFixture();
		explicit GraphicsFixture(const ApplicationSpecification& specification);
		~GraphicsFixture();

		Application& GetApplication() { return *m_Application; }

		/// Announces that the test deliberately provokes @p count more logged errors.
		void ExpectErrors(uint64_t count) { m_ExpectedErrors += count; }
		/// Errors logged since the fixture was created.
		uint64_t GetErrorCount() const { return m_Errors.GetErrorCount(); }
	private:
		void Create(const ApplicationSpecification& specification);
	private:
		ScopedErrorCounter m_Errors;
		uint64_t m_ExpectedErrors = 0;
		Scope<Application> m_Application;
	};

	/// A square off-screen canvas where one world unit is one pixel and the origin is in the
	/// middle, which makes the expected color of any pixel easy to reason about.
	class TestCanvas
	{
	public:
		explicit TestCanvas(uint32_t size = 64, TextureFilter filter = TextureFilter::Nearest);

		const Ref<Framebuffer>& GetFramebuffer() const { return m_Framebuffer; }
		/// Maps world units to pixels: x right, y up, origin in the middle of the canvas.
		const glm::mat4& GetViewProjection() const { return m_ViewProjection; }
		uint32_t GetSize() const { return m_Size; }

		void Clear(const glm::vec4& color = { 0.0f, 0.0f, 0.0f, 1.0f });
		/// Reads the canvas back and stores it as "<test-output>/images/<name>.png".
		Image Capture(const std::string& name);

		/// Pixel containing world position (@p x, @p y).
		glm::ivec2 WorldToPixel(float x, float y) const;
	private:
		uint32_t m_Size;
		Ref<Framebuffer> m_Framebuffer;
		glm::mat4 m_ViewProjection;
	};

	/// Translation * rotation about Z (counter-clockwise, in degrees) * scale.
	glm::mat4 MakeTransform(const glm::vec3& position, const glm::vec2& size, float rotationDegrees = 0.0f);

	/// Color of the pixel containing world position (@p x, @p y) of a TestCanvas image.
	glm::ivec4 PixelAt(const Image& image, float x, float y);

	/// World position of the center of the pixel PixelAt reads for (@p x, @p y). This is
	/// where the GPU evaluates the fragment shader for that pixel.
	glm::vec2 PixelCenterAt(const Image& image, float x, float y);

	/// True when every channel of @p actual is within @p tolerance of @p expected.
	bool ColorsMatch(const glm::ivec4& actual, const glm::ivec4& expected, int tolerance = 1);

	/// Formats a color for test failure messages.
	std::string ToString(const glm::ivec4& color);

}

/// Checks that a pixel of a TestCanvas image has the expected color (within +-1 per channel).
#define CHECK_PIXEL(image, x, y, ...) \
	do \
	{ \
		const glm::ivec4 actualColor = ::Strata::Tests::PixelAt(image, x, y); \
		const glm::ivec4 expectedColor = glm::ivec4(__VA_ARGS__); \
		INFO("Pixel at world (" << (x) << ", " << (y) << ") is " << ::Strata::Tests::ToString(actualColor) << ", expected " << ::Strata::Tests::ToString(expectedColor)); \
		CHECK(::Strata::Tests::ColorsMatch(actualColor, expectedColor)); \
	} while (false)
