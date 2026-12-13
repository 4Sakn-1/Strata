#include "GraphicsTestUtils.h"

#include <Strata/Renderer/Renderer.h>
#include <Strata/Renderer/Renderer2D.h>

#include <catch2/catch_test_macros.hpp>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// Draws a lit white sprite that covers the whole canvas and returns the result.
	Image RenderLitCanvas(TestCanvas& canvas, const SceneLighting& lighting, const std::string& name, const SpriteParams& sprite = SpriteParams())
	{
		canvas.Clear();
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection(), lighting);
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { (float)canvas.GetSize(), (float)canvas.GetSize() }), sprite);
		Renderer2D::EndScene();
		return canvas.Capture(name);
	}

	// What the shader computes for a white surface with a flat normal lit by a point light,
	// for the pixel of @p image that contains world position (x, y).
	int ExpectedPointLight(const Image& image, const Light& light, float x, float y)
	{
		const glm::vec2 pixel = PixelCenterAt(image, x, y);
		const glm::vec3 offset = light.Position - glm::vec3(pixel, 0.0f);
		const float diffuse = glm::normalize(offset).z;
		const float ratio = glm::clamp(glm::length(glm::vec2(offset)) / light.Radius, 0.0f, 1.0f);
		const float attenuation = std::pow(1.0f - ratio * ratio, light.Falloff);
		return (int)std::round(glm::clamp(light.Intensity * attenuation * diffuse, 0.0f, 1.0f) * 255.0f);
	}

	// A 1x1 normal map holding one tangent-space normal, made the way textures are made from
	// image files.
	Ref<Texture2D> CreateNormalMap(const glm::vec3& normal, uint8_t alpha = 255)
	{
		const glm::vec3 encoded = (glm::normalize(normal) * 0.5f + 0.5f) * 255.0f;

		Image image(1, 1);
		image.SetPixel(0, 0, { (uint8_t)std::round(encoded.x), (uint8_t)std::round(encoded.y), (uint8_t)std::round(encoded.z), alpha });

		TextureSpecification specification;
		specification.Filter = TextureFilter::Nearest;
		specification.DebugName = "TestNormalMap";
		return Texture2D::Create(image, specification);
	}

}

TEST_CASE_METHOD(GraphicsFixture, "Lighting defaults to fully lit", "[renderer][lighting]")
{
	TestCanvas canvas;

	const Image image = RenderLitCanvas(canvas, SceneLighting(), "Lighting-Default");
	CHECK_PIXEL(image, 0.0f, 0.0f, 255, 255, 255, 255);
	CHECK_PIXEL(image, -30.0f, 30.0f, 255, 255, 255, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Ambient light tints lit primitives only", "[renderer][lighting]")
{
	TestCanvas canvas;

	SceneLighting lighting;
	lighting.AmbientColor = { 0.5f, 0.25f, 1.0f };

	SpriteParams litSprite;
	SpriteParams unlitSprite;
	unlitSprite.Lit = false;

	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection(), lighting);
	Renderer2D::DrawSprite(MakeTransform({ -16.0f, 16.0f, 0.0f }, { 16.0f, 16.0f }), litSprite);
	Renderer2D::DrawSprite(MakeTransform({ 16.0f, 16.0f, 0.0f }, { 16.0f, 16.0f }), unlitSprite);
	Renderer2D::DrawQuad(glm::vec2(-16.0f, -16.0f), { 16.0f, 16.0f }, { 1.0f, 1.0f, 1.0f, 1.0f });
	Renderer2D::DrawCircle(MakeTransform({ 16.0f, -16.0f, 0.0f }, { 16.0f, 16.0f }), { 1.0f, 1.0f, 1.0f, 1.0f }, 1.0f, 0.005f, true);
	Renderer2D::EndScene();

	const Image image = canvas.Capture("Lighting-Ambient");
	CHECK_PIXEL(image, -16.0f, 16.0f, 128, 64, 255, 255);   // lit sprite
	CHECK_PIXEL(image, 16.0f, 16.0f, 255, 255, 255, 255);   // unlit sprite
	CHECK_PIXEL(image, -16.0f, -16.0f, 255, 255, 255, 255); // plain quads are unlit
	CHECK_PIXEL(image, 16.0f, -16.0f, 128, 64, 255, 255);   // lit circle
}

TEST_CASE_METHOD(GraphicsFixture, "Point lights fall off towards their radius", "[renderer][lighting]")
{
	TestCanvas canvas;

	SceneLighting lighting;
	lighting.AmbientColor = { 0.0f, 0.0f, 0.0f };

	Light light;
	light.Type = LightType::Point;
	light.Position = { 0.0f, 0.0f, 8.0f };
	light.Radius = 24.0f;
	lighting.Lights.push_back(light);

	SECTION("white light")
	{
		const Image image = RenderLitCanvas(canvas, lighting, "Lighting-Point");

		for (const glm::vec2 probe : { glm::vec2(0.0f, 0.0f), glm::vec2(6.0f, 0.0f), glm::vec2(12.0f, 0.0f), glm::vec2(0.0f, -12.0f), glm::vec2(-10.0f, 10.0f), glm::vec2(20.0f, 0.0f) })
		{
			const int expected = ExpectedPointLight(image, light, probe.x, probe.y);
			const glm::ivec4 actual = PixelAt(image, probe.x, probe.y);
			INFO("Probe (" << probe.x << ", " << probe.y << "): " << Strata::Tests::ToString(actual) << ", expected gray " << expected);
			CHECK(ColorsMatch(actual, { expected, expected, expected, 255 }, 2));
		}

		// Bright below the light, dark beyond the radius.
		CHECK(PixelAt(image, 0.0f, 0.0f).r > 245);
		CHECK_PIXEL(image, 26.0f, 0.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, -20.0f, -20.0f, 0, 0, 0, 255);
	}

	SECTION("color and intensity")
	{
		lighting.Lights[0].Color = { 1.0f, 0.5f, 0.0f };
		lighting.Lights[0].Intensity = 0.5f;

		const Image image = RenderLitCanvas(canvas, lighting, "Lighting-PointColor");
		const glm::ivec4 center = PixelAt(image, 0.0f, 0.0f);
		CHECK(std::abs(center.r - 127) <= 3);
		CHECK(std::abs(center.g - 63) <= 3);
		CHECK(center.b == 0);
	}

	SECTION("falloff concentrates the light")
	{
		const Image soft = RenderLitCanvas(canvas, lighting, "Lighting-PointSoft");
		lighting.Lights[0].Falloff = 4.0f;
		const Image hard = RenderLitCanvas(canvas, lighting, "Lighting-PointHard");

		CHECK(PixelAt(hard, 12.0f, 0.0f).r < PixelAt(soft, 12.0f, 0.0f).r - 20);

		Light expectedLight = light;
		expectedLight.Falloff = 4.0f;
		const int expected = ExpectedPointLight(hard, expectedLight, 12.0f, 0.0f);
		CHECK(std::abs(PixelAt(hard, 12.0f, 0.0f).r - expected) <= 2);
	}

	SECTION("lights add up on top of the ambient light")
	{
		lighting.AmbientColor = { 0.25f, 0.25f, 0.25f };
		lighting.Lights[0].Intensity = 0.5f;
		lighting.Lights.push_back(lighting.Lights[0]);

		// 0.25 ambient plus two lights of (almost) 0.5 each saturates.
		const Image image = RenderLitCanvas(canvas, lighting, "Lighting-PointSum");
		CHECK(PixelAt(image, 0.0f, 0.0f).r == 255);
		CHECK_PIXEL(image, 28.0f, 28.0f, 64, 64, 64, 255);
	}

	SECTION("lights with no reach or no power are skipped")
	{
		lighting.Lights[0].Radius = 0.0f;
		Light dark = light;
		dark.Intensity = 0.0f;
		lighting.Lights.push_back(dark);

		const Image image = RenderLitCanvas(canvas, lighting, "Lighting-PointSkipped");
		CHECK_PIXEL(image, 0.0f, 0.0f, 0, 0, 0, 255);
	}

	SECTION("a light at the height of the sprites lights nothing flat")
	{
		// Not even the pixel it is on, from where no direction leads to it. The ambient
		// light shows that this pixel is lit like the others rather than broken.
		lighting.AmbientColor = { 0.5f, 0.5f, 0.5f };
		lighting.Lights[0].Position = { 0.5f, -0.5f, 0.0f };

		const Image image = RenderLitCanvas(canvas, lighting, "Lighting-PointLevel");
		REQUIRE(PixelCenterAt(image, 0.0f, 0.0f) == glm::vec2(0.5f, -0.5f));

		Image expected(image.GetWidth(), image.GetHeight());
		expected.Fill({ 128, 128, 128, 255 });
		const ImageComparison comparison = Image::Compare(image, expected, 1);
		INFO(comparison.DifferentPixels << " pixels differ from the ambient light, by up to " << comparison.MaxDifference);
		CHECK(comparison.Match);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Spot lights are limited to their cone", "[renderer][lighting]")
{
	TestCanvas canvas;

	SceneLighting lighting;
	lighting.AmbientColor = { 0.0f, 0.0f, 0.0f };

	Light light;
	light.Type = LightType::Spot;
	light.Position = { 0.0f, 0.0f, 8.0f };
	light.Radius = 30.0f;
	light.Direction = { 1.0f, 0.0f, 0.0f };
	light.InnerAngle = glm::radians(20.0f);
	light.OuterAngle = glm::radians(30.0f);
	lighting.Lights.push_back(light);

	const Image image = RenderLitCanvas(canvas, lighting, "Lighting-Spot");

	// On the axis and inside the inner cone the spot behaves like a point light.
	CHECK(std::abs(PixelAt(image, 16.0f, 0.0f).r - ExpectedPointLight(image, light, 16.0f, 0.0f)) <= 2);
	CHECK(std::abs(PixelAt(image, 16.0f, 4.0f).r - ExpectedPointLight(image, light, 16.0f, 4.0f)) <= 2);

	// Behind, beside and outside the outer cone there is no light.
	CHECK_PIXEL(image, -16.0f, 0.0f, 0, 0, 0, 255);
	CHECK_PIXEL(image, 0.0f, 16.0f, 0, 0, 0, 255);
	CHECK_PIXEL(image, 12.0f, 12.0f, 0, 0, 0, 255);
	CHECK_PIXEL(image, 12.0f, -12.0f, 0, 0, 0, 255);

	// Between the inner and outer angle the light fades.
	const int edge = PixelAt(image, 16.0f, 7.5f).r; // about 25 degrees off axis
	CHECK(edge > 0);
	CHECK(edge < ExpectedPointLight(image, light, 16.0f, 7.5f));
}

TEST_CASE_METHOD(GraphicsFixture, "The cone of a spot light can have any size", "[renderer][lighting]")
{
	TestCanvas canvas;

	SceneLighting lighting;
	lighting.AmbientColor = { 0.0f, 0.0f, 0.0f };

	Light light;
	light.Type = LightType::Spot;
	light.Position = { 0.0f, 0.0f, 8.0f };
	light.Radius = 30.0f;
	light.Direction = { 1.0f, 0.0f, 0.0f };

	// What a point light in the same place makes of a pixel: inside the cone, at full
	// strength, the spot light is no different.
	const auto pointLight = [&](const Image& image, float x, float y)
	{
		return ExpectedPointLight(image, light, x, y);
	};

	SECTION("the same inner and outer angle make a hard edge")
	{
		light.InnerAngle = glm::radians(30.0f);
		light.OuterAngle = glm::radians(30.0f);
		lighting.Lights = { light };

		// About 24 degrees off the axis there is all of the light, about 35 degrees none.
		const Image image = RenderLitCanvas(canvas, lighting, "Lighting-SpotHardEdge");
		CHECK(std::abs(PixelAt(image, 16.0f, 8.0f).r - pointLight(image, 16.0f, 8.0f)) <= 2);
		CHECK(std::abs(PixelAt(image, 16.0f, -8.0f).r - pointLight(image, 16.0f, -8.0f)) <= 2);
		CHECK_PIXEL(image, 16.0f, 12.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, 16.0f, -12.0f, 0, 0, 0, 255);
	}

	SECTION("an outer angle smaller than the inner one makes a hard edge at the inner one")
	{
		light.InnerAngle = glm::radians(30.0f);
		light.OuterAngle = glm::radians(10.0f);
		lighting.Lights = { light };

		const Image image = RenderLitCanvas(canvas, lighting, "Lighting-SpotReversed");
		CHECK(std::abs(PixelAt(image, 16.0f, 8.0f).r - pointLight(image, 16.0f, 8.0f)) <= 2);
		CHECK_PIXEL(image, 16.0f, 12.0f, 0, 0, 0, 255);
	}

	SECTION("a cone of half a turn or more shines all around")
	{
		// Straight behind the light as well: its axis runs through the middles of a row of
		// pixels.
		light.Position = { 0.5f, 0.5f, 8.0f };
		light.InnerAngle = 4.0f;
		light.OuterAngle = 5.0f;
		lighting.Lights = { light };

		const Image image = RenderLitCanvas(canvas, lighting, "Lighting-SpotAllAround");
		REQUIRE(PixelCenterAt(image, -15.5f, 0.5f) == glm::vec2(-15.5f, 0.5f));
		for (const glm::vec2 probe : { glm::vec2(16.5f, 0.5f), glm::vec2(0.5f, 16.5f), glm::vec2(-15.5f, 0.5f), glm::vec2(-12.0f, -12.0f) })
		{
			INFO("Probe (" << probe.x << ", " << probe.y << ")");
			CHECK(std::abs(PixelAt(image, probe.x, probe.y).r - pointLight(image, probe.x, probe.y)) <= 2);
		}
	}

	SECTION("a cone of less than nothing shines nowhere")
	{
		light.InnerAngle = -1.0f;
		light.OuterAngle = -0.5f;
		lighting.Lights = { light };

		// Not even on the two rows of pixels its axis runs between.
		const Image image = RenderLitCanvas(canvas, lighting, "Lighting-SpotNothing");
		CHECK_PIXEL(image, 16.0f, 0.5f, 0, 0, 0, 255);
		CHECK_PIXEL(image, 16.0f, -0.5f, 0, 0, 0, 255);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Directional lights reach everything", "[renderer][lighting]")
{
	TestCanvas canvas;

	SceneLighting lighting;
	lighting.AmbientColor = { 0.0f, 0.0f, 0.0f };

	Light light;
	light.Type = LightType::Directional;
	light.Intensity = 0.5f;
	lighting.Lights.push_back(light);

	SECTION("straight down")
	{
		lighting.Lights[0].Direction = { 0.0f, 0.0f, -1.0f };

		const Image image = RenderLitCanvas(canvas, lighting, "Lighting-Directional");
		CHECK_PIXEL(image, 0.0f, 0.0f, 128, 128, 128, 255);
		CHECK_PIXEL(image, -30.0f, 30.0f, 128, 128, 128, 255);
		CHECK_PIXEL(image, 30.0f, -30.0f, 128, 128, 128, 255);
	}

	SECTION("at an angle")
	{
		// 45 degrees: a flat surface receives cos(45) of the light. The direction does not
		// have to be normalized.
		lighting.Lights[0].Direction = { 3.0f, 0.0f, -3.0f };

		const Image image = RenderLitCanvas(canvas, lighting, "Lighting-DirectionalAngle");
		CHECK_PIXEL(image, 0.0f, 0.0f, 90, 90, 90, 255);
		CHECK_PIXEL(image, 30.0f, 30.0f, 90, 90, 90, 255);
	}

	SECTION("from below the surface")
	{
		lighting.Lights[0].Direction = { 0.0f, 0.0f, 1.0f };

		const Image image = RenderLitCanvas(canvas, lighting, "Lighting-DirectionalBelow");
		CHECK_PIXEL(image, 0.0f, 0.0f, 0, 0, 0, 255);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Normal maps shade sprites by light direction", "[renderer][lighting]")
{
	TestCanvas canvas;

	// A surface tilted 45 degrees towards +X (the right-hand side of the texture).
	const Ref<Texture2D> tiltedRight = CreateNormalMap({ 1.0f, 0.0f, 1.0f });
	// A surface tilted 45 degrees towards +Y (the top of the texture).
	const Ref<Texture2D> tiltedUp = CreateNormalMap({ 0.0f, 1.0f, 1.0f });
	REQUIRE(tiltedRight);
	REQUIRE(tiltedUp);

	SceneLighting lightFromRight;
	lightFromRight.AmbientColor = { 0.0f, 0.0f, 0.0f };
	Light light;
	light.Position = { 40.0f, 0.0f, 8.0f };
	light.Radius = 200.0f;
	lightFromRight.Lights.push_back(light);

	SceneLighting lightFromLeft = lightFromRight;
	lightFromLeft.Lights[0].Position = { -40.0f, 0.0f, 8.0f };

	SceneLighting lightFromAbove = lightFromRight;
	lightFromAbove.Lights[0].Position = { 0.0f, 40.0f, 8.0f };

	SceneLighting lightFromBelow = lightFromRight;
	lightFromBelow.Lights[0].Position = { 0.0f, -40.0f, 8.0f };

	// The same sprite in the middle of the canvas, probed at its center.
	auto render = [&](const SceneLighting& lighting, const SpriteParams& sprite, float rotation, const glm::vec2& scale, const std::string& name)
	{
		canvas.Clear();
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection(), lighting);
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, scale * 16.0f, rotation), sprite);
		Renderer2D::EndScene();
		return PixelAt(canvas.Capture(name), 0.0f, 0.0f).r;
	};

	SpriteParams flat;
	SpriteParams right;
	right.NormalMap = tiltedRight;
	SpriteParams up;
	up.NormalMap = tiltedUp;

	const glm::vec2 one = { 1.0f, 1.0f };

	SECTION("a flat sprite does not care which side the light is on")
	{
		const int fromRight = render(lightFromRight, flat, 0.0f, one, "Normal-Flat-Right");
		const int fromLeft = render(lightFromLeft, flat, 0.0f, one, "Normal-Flat-Left");
		CHECK(fromRight > 20);
		CHECK(std::abs(fromRight - fromLeft) <= 4);
	}

	SECTION("a flat texel is exactly flat")
	{
		// Light that runs along the surface, strong enough to show the slightest tilt. The
		// flat texel is (128, 128, 255): 128 has to stand for zero, not for 1/255.
		SpriteParams flatMap;
		flatMap.NormalMap = CreateNormalMap({ 0.0f, 0.0f, 1.0f });
		REQUIRE(flatMap.NormalMap);

		Light sun;
		sun.Type = LightType::Directional;
		sun.Intensity = 100.0f;

		SceneLighting grazing;
		grazing.AmbientColor = { 0.0f, 0.0f, 0.0f };

		const glm::vec3 directions[] = { { 1.0f, 0.0f, 0.0f }, { -1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, -1.0f, 0.0f } };
		for (const glm::vec3& direction : directions)
		{
			INFO("Light travelling along (" << direction.x << ", " << direction.y << ")");
			sun.Direction = direction;
			grazing.Lights = { sun };

			CHECK(render(grazing, flat, 0.0f, one, "Normal-Grazing-NoMap") == 0);
			CHECK(render(grazing, flatMap, 0.0f, one, "Normal-Grazing-FlatMap") == 0);
		}

		// The same light from slightly above reaches the surface.
		sun.Direction = { 1.0f, 0.0f, -0.1f };
		grazing.Lights = { sun };
		CHECK(render(grazing, flatMap, 0.0f, one, "Normal-Grazing-Above") == 255);
	}

	SECTION("a tilted surface faces one side")
	{
		const int flatLevel = render(lightFromRight, flat, 0.0f, one, "Normal-Reference");
		const int facing = render(lightFromRight, right, 0.0f, one, "Normal-Right-Facing");
		const int away = render(lightFromLeft, right, 0.0f, one, "Normal-Right-Away");

		CHECK(facing > flatLevel + 80);
		CHECK(away == 0);
	}

	SECTION("green points up")
	{
		CHECK(render(lightFromAbove, up, 0.0f, one, "Normal-Up-Facing") > 150);
		CHECK(render(lightFromBelow, up, 0.0f, one, "Normal-Up-Away") == 0);
	}

	SECTION("normals rotate with the sprite")
	{
		// Rotated by 180 degrees the surface faces left.
		CHECK(render(lightFromRight, right, 180.0f, one, "Normal-Rotated180-Right") == 0);
		CHECK(render(lightFromLeft, right, 180.0f, one, "Normal-Rotated180-Left") > 150);

		// Rotated by 90 degrees counter-clockwise it faces up.
		CHECK(render(lightFromAbove, right, 90.0f, one, "Normal-Rotated90-Above") > 150);
		CHECK(render(lightFromBelow, right, 90.0f, one, "Normal-Rotated90-Below") == 0);
	}

	SECTION("normals mirror with flipping and negative scale")
	{
		SpriteParams flipped = right;
		flipped.FlipX = true;
		CHECK(render(lightFromRight, flipped, 0.0f, one, "Normal-FlipX-Right") == 0);
		CHECK(render(lightFromLeft, flipped, 0.0f, one, "Normal-FlipX-Left") > 150);

		SpriteParams flippedUp = up;
		flippedUp.FlipY = true;
		CHECK(render(lightFromAbove, flippedUp, 0.0f, one, "Normal-FlipY-Above") == 0);
		CHECK(render(lightFromBelow, flippedUp, 0.0f, one, "Normal-FlipY-Below") > 150);

		CHECK(render(lightFromRight, right, 0.0f, { -1.0f, 1.0f }, "Normal-Mirrored-Right") == 0);
		CHECK(render(lightFromLeft, right, 0.0f, { -1.0f, 1.0f }, "Normal-Mirrored-Left") > 150);
	}

	SECTION("a partly transparent normal map keeps its direction")
	{
		// Normal maps exported next to a sprite often carry the sprite's alpha.
		SpriteParams translucent;
		translucent.NormalMap = CreateNormalMap({ 1.0f, 0.0f, 1.0f }, 128);
		REQUIRE(translucent.NormalMap);

		const int opaqueFacing = render(lightFromRight, right, 0.0f, one, "Normal-Opaque-Facing");
		const int facing = render(lightFromRight, translucent, 0.0f, one, "Normal-Translucent-Facing");
		const int away = render(lightFromLeft, translucent, 0.0f, one, "Normal-Translucent-Away");

		// Half the alpha leaves half the precision, hence the small tolerance.
		CHECK(std::abs(facing - opaqueFacing) <= 4);
		CHECK(away == 0);
	}

	SECTION("a fully transparent normal map is flat")
	{
		SpriteParams transparent;
		transparent.NormalMap = CreateNormalMap({ 1.0f, 0.0f, 1.0f }, 0);
		REQUIRE(transparent.NormalMap);

		const int flatFromRight = render(lightFromRight, flat, 0.0f, one, "Normal-Flat-Reference-Right");
		const int flatFromLeft = render(lightFromLeft, flat, 0.0f, one, "Normal-Flat-Reference-Left");
		CHECK(flatFromRight > 20);
		CHECK(render(lightFromRight, transparent, 0.0f, one, "Normal-Transparent-Right") == flatFromRight);
		CHECK(render(lightFromLeft, transparent, 0.0f, one, "Normal-Transparent-Left") == flatFromLeft);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Scenes are lit by at most MaxLights lights", "[renderer][lighting]")
{
	TestCanvas canvas;

	SceneLighting lighting;
	lighting.AmbientColor = { 0.0f, 0.0f, 0.0f };

	Light light;
	light.Position = { 0.5f, -0.5f, 8.0f }; // exactly above the center of the probed pixel
	light.Radius = 1000.0f;
	light.Intensity = 1.0f / 64.0f;

	SECTION("lights that cannot reach the view are not counted")
	{
		// Far more than the limit, but all of them are far outside of the view.
		for (int i = 0; i < 200; i++)
		{
			Light distant = light;
			distant.Position = { 100000.0f + (float)i, 0.0f, 8.0f };
			distant.Radius = 10.0f;
			lighting.Lights.push_back(distant);
		}

		light.Intensity = 0.5f;
		lighting.Lights.push_back(light);

		const Image image = RenderLitCanvas(canvas, lighting, "Lighting-Culled");
		CHECK_PIXEL(image, 0.0f, 0.0f, 128, 128, 128, 255);
	}

	SECTION("the nearest lights win when too many are visible")
	{
		// 32 lights above the probe and 32 more further away: only the near ones count.
		for (uint32_t i = 0; i < Renderer2D::MaxLights; i++)
		{
			Light distant = light;
			distant.Position = { 30.5f, -0.5f, 8.0f };
			lighting.Lights.push_back(distant);
		}
		for (uint32_t i = 0; i < Renderer2D::MaxLights; i++)
			lighting.Lights.push_back(light);

		// 32 * (1 / 64) = 0.5. With all 64 lights the pixel would be noticeably brighter.
		const Image image = RenderLitCanvas(canvas, lighting, "Lighting-Limit");
		CHECK_PIXEL(image, 0.0f, 0.0f, 128, 128, 128, 255);
	}
}
