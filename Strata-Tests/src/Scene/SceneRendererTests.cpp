#include "GraphicsTestUtils.h"
#include "MathTestUtils.h"

#include <Strata/Asset/AssetRef.h>
#include <Strata/Renderer/Renderer2D.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneRenderer.h>
#include <Strata/Scene/SceneSerializer.h>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>
#include <string_view>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	const glm::vec4 c_Red = { 1.0f, 0.0f, 0.0f, 1.0f };
	const glm::vec4 c_Green = { 0.0f, 1.0f, 0.0f, 1.0f };
	const glm::vec4 c_Blue = { 0.0f, 0.0f, 1.0f, 1.0f };
	const glm::vec4 c_White = { 1.0f, 1.0f, 1.0f, 1.0f };
	const glm::vec4 c_Black = { 0.0f, 0.0f, 0.0f, 1.0f };

	// A camera 64 units high. From the origin, where it starts out, it sees what the view of
	// a TestCanvas sees: one unit is one pixel.
	Entity CreateCamera(Scene& scene, const glm::vec4& background = c_Black)
	{
		const Entity camera = scene.CreateEntity("Camera");
		CameraComponent& component = camera.AddComponent<CameraComponent>();
		component.Camera.SetOrthographicSize(64.0f);
		component.BackgroundColor = background;
		return camera;
	}

	// An entity with a sprite of one color, @p size units wide and high.
	Entity CreateSprite(Scene& scene, std::string_view name, const glm::vec3& position, const glm::vec2& size, const glm::vec4& color)
	{
		const Entity entity = scene.CreateEntity(name);
		TransformComponent& transform = entity.GetComponent<TransformComponent>();
		transform.Translation = position;
		transform.Scale = size;
		entity.AddComponent<SpriteRendererComponent>().Color = color;
		return entity;
	}

	// Draws a scene through its primary camera into a canvas and reads the canvas back.
	Image RenderScene(Scene& scene, TestCanvas& canvas, const std::string& name)
	{
		REQUIRE(SceneRenderer::Render(scene, canvas.GetFramebuffer()));
		return canvas.Capture(name);
	}

	// An image of one color, as large as those of a TestCanvas.
	Image CreateFilledImage(const glm::u8vec4& color)
	{
		Image image(64, 64);
		image.Fill(color);
		return image;
	}

	// Checks that two images are the same but for rounding.
	void CheckSameImage(const Image& actual, const Image& expected)
	{
		const ImageComparison comparison = Image::Compare(actual, expected, 1);
		INFO(comparison.DifferentPixels << " pixels differ, by up to " << comparison.MaxDifference);
		CHECK(comparison.Match);
	}

	// How many pixels of an image are of another color than @p color.
	uint64_t CountPixelsOtherThan(const Image& image, const glm::u8vec4& color)
	{
		uint64_t count = 0;
		for (uint32_t y = 0; y < image.GetHeight(); y++)
		{
			for (uint32_t x = 0; x < image.GetWidth(); x++)
			{
				if (image.GetPixel(x, y) != color)
					count++;
			}
		}

		return count;
	}

	// Whether a point that went through a matrix ended up at @p expected, within rounding.
	bool IsAt(const glm::vec4& point, const glm::vec3& expected)
	{
		const glm::vec3 difference = glm::abs(glm::vec3(point) - expected);
		return difference.x <= 1e-4f && difference.y <= 1e-4f && difference.z <= 1e-4f && std::abs(point.w - 1.0f) <= 1e-4f;
	}

}

TEST_CASE_METHOD(GraphicsFixture, "Scenes are drawn through their primary camera", "[scene][scenerenderer]")
{
	TestCanvas canvas;

	Scene scene;
	const Entity camera = CreateCamera(scene, { 0.0f, 0.0f, 0.5f, 1.0f });
	CreateSprite(scene, "Red", { 16.0f, 16.0f, 0.0f }, { 16.0f, 16.0f }, c_Red);
	CreateSprite(scene, "Green", { -16.0f, -8.0f, 0.0f }, { 8.0f, 24.0f }, c_Green);

	const Image image = RenderScene(scene, canvas, "SceneRenderer-Camera");

	// On the background color of the camera, one unit to a pixel.
	CHECK_PIXEL(image, 0.0f, 0.0f, 0, 0, 128, 255);
	CHECK_PIXEL(image, 16.0f, 16.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 8.5f, 8.5f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 23.5f, 23.5f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 7.5f, 16.0f, 0, 0, 128, 255);
	CHECK_PIXEL(image, 24.5f, 16.0f, 0, 0, 128, 255);

	CHECK_PIXEL(image, -16.0f, -8.0f, 0, 255, 0, 255);
	CHECK_PIXEL(image, -16.0f, 3.5f, 0, 255, 0, 255);
	CHECK_PIXEL(image, -16.0f, 4.5f, 0, 0, 128, 255);
	CHECK_PIXEL(image, -12.5f, -19.5f, 0, 255, 0, 255);
	CHECK_PIXEL(image, -11.5f, -8.0f, 0, 0, 128, 255);

	// The camera has taken the shape of the canvas.
	CHECK(camera.GetComponent<CameraComponent>().Camera.GetAspectRatio() == 1.0f);
}

TEST_CASE_METHOD(GraphicsFixture, "Scenes are drawn through the first primary camera of their hierarchy", "[scene][scenerenderer]")
{
	TestCanvas canvas;

	Scene scene;
	CreateSprite(scene, "Sprite", { 0.0f, 0.0f, 0.0f }, { 8.0f, 8.0f }, c_Red);
	const Entity first = CreateCamera(scene, c_Green);
	const Entity second = CreateCamera(scene, c_Blue);
	second.GetComponent<TransformComponent>().Translation = { 16.0f, 0.0f, 0.0f };

	SECTION("the first one, while it can be used")
	{
		const Image image = RenderScene(scene, canvas, "SceneRenderer-FirstCamera");
		CHECK_PIXEL(image, 0.0f, 0.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 16.0f, 0.0f, 0, 255, 0, 255);
	}

	SECTION("the next one when the first is not active")
	{
		first.SetActive(false);

		const Image image = RenderScene(scene, canvas, "SceneRenderer-FirstCameraInactive");
		CHECK_PIXEL(image, -16.0f, 0.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 0.0f, 0.0f, 0, 0, 255, 255);
	}

	SECTION("the next one when the first is not primary")
	{
		first.GetComponent<CameraComponent>().Primary = false;

		const Image image = RenderScene(scene, canvas, "SceneRenderer-FirstCameraNotPrimary");
		CHECK_PIXEL(image, -16.0f, 0.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 0.0f, 0.0f, 0, 0, 255, 255);
	}

	SECTION("whichever comes first")
	{
		second.SetSiblingIndex(0);

		const Image image = RenderScene(scene, canvas, "SceneRenderer-SecondCameraFirst");
		CHECK_PIXEL(image, -16.0f, 0.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 0.0f, 0.0f, 0, 0, 255, 255);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Scenes without a primary camera are not drawn", "[scene][scenerenderer]")
{
	TestCanvas canvas;
	canvas.Clear({ 1.0f, 0.0f, 1.0f, 1.0f });

	Scene scene;
	CreateSprite(scene, "Sprite", { 0.0f, 0.0f, 0.0f }, { 32.0f, 32.0f }, c_White);

	SECTION("no camera at all")
	{
	}

	SECTION("a camera that is not primary")
	{
		CreateCamera(scene).GetComponent<CameraComponent>().Primary = false;
	}

	SECTION("a primary camera that is not active")
	{
		CreateCamera(scene).SetActive(false);
	}

	SECTION("a primary camera below an entity that is not active")
	{
		const Entity rig = scene.CreateEntity("Rig");
		CreateCamera(scene).SetParent(rig);
		rig.SetActive(false);
	}

	// A scene without a camera for a while is nothing to complain about: the fixture
	// checks that nothing was logged.
	CHECK_FALSE(SceneRenderer::Render(scene, canvas.GetFramebuffer()));

	const Image image = canvas.Capture("SceneRenderer-NoCamera");
	CHECK_PIXEL(image, 0.0f, 0.0f, 255, 0, 255, 255);
	CHECK_PIXEL(image, 30.0f, -30.0f, 255, 0, 255, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Scenes are seen from where their camera is", "[scene][scenerenderer]")
{
	TestCanvas canvas;

	Scene scene;
	const Entity camera = CreateCamera(scene);
	CreateSprite(scene, "Right", { 16.0f, 0.0f, 0.0f }, { 8.0f, 8.0f }, c_Red);
	CreateSprite(scene, "Up", { 0.0f, 16.0f, 0.0f }, { 8.0f, 8.0f }, c_Green);

	TransformComponent& transform = camera.GetComponent<TransformComponent>();

	SECTION("moved")
	{
		transform.Translation = { 16.0f, 16.0f, 0.0f };

		const Image image = RenderScene(scene, canvas, "SceneRenderer-CameraMoved");
		CHECK_PIXEL(image, 0.0f, -16.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, -16.0f, 0.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, 0.0f, 0.0f, 0, 0, 0, 255);
	}

	SECTION("turned")
	{
		// A quarter turn to the left: what is to the right of the camera is below the middle
		// of the view now, and what is above it to the right.
		transform.Rotation = glm::radians(90.0f);

		const Image image = RenderScene(scene, canvas, "SceneRenderer-CameraTurned");
		CHECK_PIXEL(image, 0.0f, -16.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 16.0f, 0.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, 0.0f, 16.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, -16.0f, 0.0f, 0, 0, 0, 255);
	}

	SECTION("scaled, which does not zoom")
	{
		transform.Scale = { 4.0f, 0.5f };

		const Image image = RenderScene(scene, canvas, "SceneRenderer-CameraScaled");
		CHECK_PIXEL(image, 16.0f, 0.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 19.5f, 0.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 20.5f, 0.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, 0.0f, 16.0f, 0, 255, 0, 255);
	}

	SECTION("below other entities, which move and turn it but do not zoom")
	{
		const Entity rig = scene.CreateEntity("Rig");
		TransformComponent& rigTransform = rig.GetComponent<TransformComponent>();
		rigTransform.Translation = { 16.0f, 16.0f, 0.0f };
		rigTransform.Rotation = glm::radians(90.0f);
		rigTransform.Scale = { 3.0f, 3.0f };
		camera.SetParent(rig, false);

		// Seen from (16, 16) and turned a quarter to the left.
		const Image image = RenderScene(scene, canvas, "SceneRenderer-CameraBelowRig");
		CHECK_PIXEL(image, -16.0f, 0.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, -19.5f, 0.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, -12.5f, 0.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, -11.5f, 0.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, 0.0f, 16.0f, 0, 255, 0, 255);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "The camera of a scene takes the shape of what it draws into", "[scene][scenerenderer]")
{
	FramebufferSpecification specification;
	specification.Width = 128;
	specification.Height = 64;
	specification.DebugName = "SceneRendererTarget";
	const Ref<Framebuffer> target = Framebuffer::Create(specification);
	REQUIRE(target);

	Scene scene;
	const Entity camera = CreateCamera(scene);
	CreateSprite(scene, "Left", { -56.0f, 0.0f, 0.0f }, { 8.0f, 8.0f }, c_Red);
	CreateSprite(scene, "Right", { 56.0f, 24.0f, 0.0f }, { 8.0f, 8.0f }, c_Green);
	CreateSprite(scene, "Middle", { 8.0f, -8.0f, 0.0f }, { 8.0f, 8.0f }, c_Blue);

	// 64 units high and twice as wide: one unit is one pixel still.
	REQUIRE(SceneRenderer::Render(scene, target));
	const Image wide = target->ReadPixels();
	REQUIRE(wide.SavePNG(GetOutputDirectory() / "images" / "SceneRenderer-Wide.png"));

	CHECK(camera.GetComponent<CameraComponent>().Camera.GetViewportSize() == glm::uvec2(128, 64));
	CHECK(camera.GetComponent<CameraComponent>().Camera.GetAspectRatio() == 2.0f);
	CHECK_PIXEL(wide, -56.0f, 0.0f, 255, 0, 0, 255);
	CHECK_PIXEL(wide, -59.5f, 0.0f, 255, 0, 0, 255);
	CHECK_PIXEL(wide, -60.5f, 0.0f, 0, 0, 0, 255);
	CHECK_PIXEL(wide, 56.0f, 24.0f, 0, 255, 0, 255);
	CHECK_PIXEL(wide, 8.0f, -8.0f, 0, 0, 255, 255);

	// Half as wide as high: the height stays, and what is at the sides is out of view.
	target->Resize(32, 64);
	REQUIRE(SceneRenderer::Render(scene, target));
	const Image narrow = target->ReadPixels();
	REQUIRE(narrow.SavePNG(GetOutputDirectory() / "images" / "SceneRenderer-Narrow.png"));

	CHECK(camera.GetComponent<CameraComponent>().Camera.GetViewportSize() == glm::uvec2(32, 64));
	CHECK(camera.GetComponent<CameraComponent>().Camera.GetAspectRatio() == 0.5f);
	CHECK_PIXEL(narrow, 8.0f, -8.0f, 0, 0, 255, 255);
	CHECK_PIXEL(narrow, 11.5f, -11.5f, 0, 0, 255, 255);
	CHECK_PIXEL(narrow, 12.5f, -8.0f, 0, 0, 0, 255);
	CHECK(CountPixelsOtherThan(narrow, { 0, 0, 0, 255 }) == 64);
}

TEST_CASE_METHOD(GraphicsFixture, "Cameras say where in what they draw into they show the points of the world", "[scene][scenerenderer]")
{
	FramebufferSpecification specification;
	specification.Width = 96;
	specification.Height = 48;
	specification.DebugName = "SceneRendererTarget";
	const Ref<Framebuffer> target = Framebuffer::Create(specification);
	REQUIRE(target);

	// Sixteen units high in 48 pixels: three pixels to a unit. The camera stands below a rig
	// that moves and turns it, and is moved itself.
	Scene scene;
	const Entity camera = CreateCamera(scene);
	SceneCamera& sceneCamera = camera.GetComponent<CameraComponent>().Camera;
	sceneCamera.SetOrthographicSize(16.0f);
	const Entity rig = scene.CreateEntity("Rig");
	TransformComponent& rigTransform = rig.GetComponent<TransformComponent>();
	rigTransform.Translation = { 5.0f, -3.0f, 0.0f };
	rigTransform.Rotation = glm::radians(30.0f);
	camera.SetParent(rig, false);
	camera.GetComponent<TransformComponent>().Translation = { 1.0f, 2.0f, 0.0f };

	struct Mark
	{
		glm::vec2 Position;
		glm::ivec4 Color;
	};
	const Mark marks[] = { { { 2.0f, 1.0f }, { 255, 0, 0, 255 } }, { { 10.0f, -3.0f }, { 0, 255, 0, 255 } } };
	CreateSprite(scene, "Red", glm::vec3(marks[0].Position, 0.0f), { 2.0f, 2.0f }, c_Red);
	CreateSprite(scene, "Green", glm::vec3(marks[1].Position, 0.0f), { 2.0f, 2.0f }, c_Green);

	REQUIRE(SceneRenderer::Render(scene, target));
	const Image image = target->ReadPixels();
	REQUIRE(image.SavePNG(GetOutputDirectory() / "images" / "SceneRenderer-ViewportPoints.png"));
	CHECK(sceneCamera.GetViewportSize() == glm::uvec2(96, 48));

	const glm::mat4 transform = camera.GetWorldTransform();
	const auto colorAt = [&image](const glm::vec2& pixel)
	{
		REQUIRE(pixel.x >= 0.0f);
		REQUIRE(pixel.y >= 0.0f);
		REQUIRE(pixel.x < (float)image.GetWidth());
		REQUIRE(pixel.y < (float)image.GetHeight());
		return glm::ivec4(image.GetPixel((uint32_t)pixel.x, (uint32_t)pixel.y));
	};

	for (const Mark& mark : marks)
	{
		INFO("Sprite at (" << mark.Position.x << ", " << mark.Position.y << ")");

		// The pixel where the camera says the middle of a sprite is shows the sprite, and the
		// middle of that pixel is within half of its diagonal of the middle of the sprite.
		const glm::vec2 pixel = sceneCamera.WorldToViewport(transform, mark.Position);
		INFO("Seen at pixel (" << pixel.x << ", " << pixel.y << ")");
		CHECK(ColorsMatch(colorAt(pixel), mark.Color));
		const glm::vec2 seen = sceneCamera.ViewportToWorld(transform, glm::floor(pixel) + 0.5f);
		CHECK(glm::distance(seen, mark.Position) <= std::sqrt(0.5f) / 3.0f + 1e-4f);

		// Two and a half units away in the world, beyond its corners, is the background.
		CHECK(ColorsMatch(colorAt(sceneCamera.WorldToViewport(transform, mark.Position + glm::vec2(0.0f, 2.5f))), { 0, 0, 0, 255 }));
		CHECK(ColorsMatch(colorAt(sceneCamera.WorldToViewport(transform, mark.Position + glm::vec2(-2.5f, 0.0f))), { 0, 0, 0, 255 }));
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Entities are drawn where the hierarchy puts them", "[scene][scenerenderer]")
{
	TestCanvas canvas;

	Scene scene;
	CreateCamera(scene);

	// An arm turned a quarter to the left and twice as large, with a hand at its end.
	const Entity arm = CreateSprite(scene, "Arm", { -16.0f, 0.0f, 0.0f }, { 2.0f, 2.0f }, c_Red);
	arm.GetComponent<TransformComponent>().Rotation = glm::radians(90.0f);

	const Entity hand = CreateSprite(scene, "Hand", { 8.0f, 0.0f, 0.0f }, { 4.0f, 2.0f }, c_Green);
	hand.SetParent(arm, false);

	// The hand is 16 units above the arm, 8 units high and 4 wide.
	const Image image = RenderScene(scene, canvas, "SceneRenderer-Hierarchy");
	CHECK_PIXEL(image, -16.0f, 0.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, -17.5f, 0.0f, 0, 0, 0, 255);
	CHECK_PIXEL(image, -16.0f, 16.0f, 0, 255, 0, 255);
	CHECK_PIXEL(image, -17.5f, 19.5f, 0, 255, 0, 255);
	CHECK_PIXEL(image, -14.5f, 12.5f, 0, 255, 0, 255);
	CHECK_PIXEL(image, -18.5f, 16.0f, 0, 0, 0, 255);
	CHECK_PIXEL(image, -13.5f, 16.0f, 0, 0, 0, 255);
	CHECK_PIXEL(image, -16.0f, 20.5f, 0, 0, 0, 255);
	CHECK_PIXEL(image, -16.0f, 11.5f, 0, 0, 0, 255);

	// Where the arm goes, the hand goes.
	arm.GetComponent<TransformComponent>().Translation = { 16.0f, 0.0f, 0.0f };
	const Image moved = RenderScene(scene, canvas, "SceneRenderer-HierarchyMoved");
	CHECK_PIXEL(moved, 16.0f, 16.0f, 0, 255, 0, 255);
	CHECK_PIXEL(moved, -16.0f, 16.0f, 0, 0, 0, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Only what is active and visible is drawn", "[scene][scenerenderer]")
{
	TestCanvas canvas;

	Scene scene;
	CreateCamera(scene);

	const Entity inactive = CreateSprite(scene, "Inactive", { -16.0f, 16.0f, 0.0f }, { 8.0f, 8.0f }, c_Red);
	inactive.SetActive(false);

	// Whatever an entity says itself, it is not active below one that is not.
	const Entity group = scene.CreateEntity("Group");
	const Entity member = CreateSprite(scene, "Member", { 16.0f, 16.0f, 0.0f }, { 8.0f, 8.0f }, c_Red);
	member.SetParent(group);
	group.SetActive(false);

	// A component that is not visible leaves out itself, not the rest of its entity.
	const Entity hiddenSprite = CreateSprite(scene, "Hidden sprite", { -16.0f, -16.0f, 0.0f }, { 8.0f, 8.0f }, c_Red);
	hiddenSprite.GetComponent<SpriteRendererComponent>().Visible = false;
	hiddenSprite.AddComponent<CircleRendererComponent>().Color = c_Green;

	const Entity hiddenShapes = scene.CreateEntity("Hidden circle and text");
	TransformComponent& transform = hiddenShapes.GetComponent<TransformComponent>();
	transform.Translation = { 16.0f, -16.0f, 0.0f };
	transform.Scale = { 8.0f, 8.0f };
	CircleRendererComponent& circle = hiddenShapes.AddComponent<CircleRendererComponent>();
	circle.Color = c_Red;
	circle.Visible = false;
	TextComponent& text = hiddenShapes.AddComponent<TextComponent>();
	text.TextString = "####";
	text.Color = c_Red;
	text.Visible = false;

	// Nor what is below it.
	const Entity child = CreateSprite(scene, "Child", { 0.0f, 0.0f, 0.0f }, { 0.5f, 0.5f }, c_Green);
	child.SetParent(hiddenShapes, false);

	const Image image = RenderScene(scene, canvas, "SceneRenderer-Active");
	CHECK_PIXEL(image, -16.0f, 16.0f, 0, 0, 0, 255);
	CHECK_PIXEL(image, 16.0f, 16.0f, 0, 0, 0, 255);
	CHECK_PIXEL(image, -16.0f, -16.0f, 0, 255, 0, 255);
	CHECK_PIXEL(image, -19.5f, -19.5f, 0, 0, 0, 255);
	CHECK_PIXEL(image, 16.0f, -16.0f, 0, 255, 0, 255);
	CHECK_PIXEL(image, 13.0f, -16.0f, 0, 0, 0, 255);
	CHECK_PIXEL(image, 24.0f, -13.0f, 0, 0, 0, 255);

	// What becomes active again is drawn again.
	inactive.SetActive(true);
	group.SetActive(true);
	const Image activated = RenderScene(scene, canvas, "SceneRenderer-Activated");
	CHECK_PIXEL(activated, -16.0f, 16.0f, 255, 0, 0, 255);
	CHECK_PIXEL(activated, 16.0f, 16.0f, 255, 0, 0, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "What comes later in the hierarchy of a scene is drawn on top", "[scene][scenerenderer]")
{
	TestCanvas canvas;

	Scene scene;
	CreateCamera(scene);

	// Two at the same place, one after the other.
	CreateSprite(scene, "First", { -16.0f, 16.0f, 0.0f }, { 8.0f, 8.0f }, c_Red);
	const Entity second = CreateSprite(scene, "Second", { -16.0f, 16.0f, 0.0f }, { 8.0f, 8.0f }, c_Green);

	// A child comes after its parent and before what follows the parent, whenever it was
	// made.
	const Entity parent = CreateSprite(scene, "Parent", { 16.0f, 16.0f, 0.0f }, { 8.0f, 8.0f }, c_Red);
	CreateSprite(scene, "After the parent", { 16.0f, 16.0f, 0.0f }, { 2.0f, 2.0f }, c_Blue);
	const Entity child = CreateSprite(scene, "Child", { 0.0f, 0.0f, 0.0f }, { 0.5f, 0.5f }, c_Green);
	child.SetParent(parent, false);

	// What is nearer to the viewer is on top, wherever it comes.
	CreateSprite(scene, "Near", { -16.0f, -16.0f, 1.0f }, { 8.0f, 8.0f }, c_Red);
	CreateSprite(scene, "Far", { -16.0f, -16.0f, -1.0f }, { 8.0f, 8.0f }, c_Green);

	// The order in the layer comes before that, and the layer before the order.
	const Entity ordered = CreateSprite(scene, "Ordered", { 16.0f, -16.0f, -5.0f }, { 8.0f, 8.0f }, c_Red);
	ordered.GetComponent<SpriteRendererComponent>().OrderInLayer = 1;
	CreateSprite(scene, "Nearer", { 16.0f, -16.0f, 5.0f }, { 8.0f, 8.0f }, c_Green);
	const Entity layered = CreateSprite(scene, "Layered", { 16.0f, -16.0f, -5.0f }, { 4.0f, 4.0f }, c_Blue);
	SpriteRendererComponent& layeredSprite = layered.GetComponent<SpriteRendererComponent>();
	layeredSprite.SortingLayer = 1;
	layeredSprite.OrderInLayer = -100;

	// Of one entity, the circle is on top of the sprite.
	const Entity badge = CreateSprite(scene, "Badge", { 0.0f, 0.0f, 0.0f }, { 6.0f, 6.0f }, c_Red);
	badge.AddComponent<CircleRendererComponent>().Color = c_Green;

	SECTION("as they come")
	{
		const Image image = RenderScene(scene, canvas, "SceneRenderer-Order");
		CHECK_PIXEL(image, -16.0f, 16.0f, 0, 255, 0, 255);

		CHECK_PIXEL(image, 16.0f, 16.0f, 0, 0, 255, 255);
		CHECK_PIXEL(image, 14.5f, 16.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, 12.5f, 16.0f, 255, 0, 0, 255);

		CHECK_PIXEL(image, -16.0f, -16.0f, 255, 0, 0, 255);

		CHECK_PIXEL(image, 16.0f, -16.0f, 0, 0, 255, 255);
		CHECK_PIXEL(image, 13.0f, -16.0f, 255, 0, 0, 255);

		CHECK_PIXEL(image, 0.0f, 0.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, -2.5f, 2.5f, 255, 0, 0, 255);
	}

	SECTION("in the order their siblings are in")
	{
		second.SetSiblingIndex(0);

		const Image image = RenderScene(scene, canvas, "SceneRenderer-SiblingOrder");
		CHECK_PIXEL(image, -16.0f, 16.0f, 255, 0, 0, 255);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Circles and texts of a scene are drawn as Renderer2D draws them", "[scene][scenerenderer]")
{
	const ScopedAssetDirectory assets("SceneRenderer-CircleText");

	TestCanvas canvas;
	TestCanvas expectedCanvas;

	Scene scene;
	CreateCamera(scene);

	const Entity ring = scene.CreateEntity("Ring");
	TransformComponent& ringTransform = ring.GetComponent<TransformComponent>();
	ringTransform.Translation = { -12.0f, 14.0f, 0.0f };
	ringTransform.Rotation = 0.3f;
	ringTransform.Scale = { 30.0f, 20.0f };
	CircleRendererComponent& circle = ring.AddComponent<CircleRendererComponent>();
	circle.Color = { 1.0f, 0.5f, 0.0f, 0.75f };
	circle.Thickness = 0.4f;
	circle.Fade = 0.1f;

	const Entity label = scene.CreateEntity("Label");
	TransformComponent& labelTransform = label.GetComponent<TransformComponent>();
	labelTransform.Translation = { -28.0f, -8.0f, 0.0f };
	labelTransform.Rotation = 0.1f;
	labelTransform.Scale = { 9.0f, 9.0f };
	TextComponent& text = label.AddComponent<TextComponent>();
	text.TextString = "Strata\nScene";
	text.Color = { 0.5f, 1.0f, 1.0f, 1.0f };
	text.Kerning = 0.05f;
	text.LineSpacing = 0.2f;
	text.Alignment = TextAlignment::Left;

	// In the font of the engine unless the text names another.
	SECTION("a text without a font")
	{
	}

	SECTION("a text whose font cannot be loaded")
	{
		ExpectErrors(1);
		text.FontAsset = "Fonts/Missing.ttf";
	}

	const Image image = RenderScene(scene, canvas, "SceneRenderer-CircleText");

	TextParams params;
	params.Color = text.Color;
	params.Kerning = text.Kerning;
	params.LineSpacing = text.LineSpacing;
	params.Alignment = text.Alignment;

	Renderer2D::BeginScene(expectedCanvas.GetFramebuffer(), expectedCanvas.GetViewProjection());
	Renderer2D::DrawCircle(ringTransform.GetTransform(), circle.Color, circle.Thickness, circle.Fade);
	Renderer2D::DrawString(text.TextString, Font::GetDefault(), labelTransform.GetTransform(), params);
	Renderer2D::EndScene();

	CheckSameImage(image, expectedCanvas.Capture("SceneRenderer-CircleText-Expected"));

	// Not two empty pictures.
	CHECK(CountPixelsOtherThan(image, { 0, 0, 0, 255 }) > 200);

	// A font that cannot be loaded is reported once, not at every frame.
	RenderScene(scene, canvas, "SceneRenderer-CircleText-Again");
}

TEST_CASE_METHOD(GraphicsFixture, "Sprites of a scene are drawn with their textures", "[scene][scenerenderer]")
{
	const ScopedAssetDirectory assets("SceneRenderer-Textures");

	// Red and green on top, blue and white below.
	Image quadrants(2, 2);
	quadrants.SetPixel(0, 0, { 255, 0, 0, 255 });
	quadrants.SetPixel(1, 0, { 0, 255, 0, 255 });
	quadrants.SetPixel(0, 1, { 0, 0, 255, 255 });
	quadrants.SetPixel(1, 1, { 255, 255, 255, 255 });
	assets.WriteImage("Textures/Quadrants.png", quadrants);
	assets.WriteFile("Textures/Quadrants.png.meta", R"({ "Filter": "Nearest" })");

	TestCanvas canvas;

	Scene scene;
	CreateCamera(scene);

	const Entity entity = CreateSprite(scene, "Sprite", { 0.0f, 0.0f, 0.0f }, { 32.0f, 32.0f }, c_White);
	SpriteRendererComponent& sprite = entity.GetComponent<SpriteRendererComponent>();
	sprite.Texture = "Textures/Quadrants.png";

	SECTION("over the whole sprite")
	{
		const Image image = RenderScene(scene, canvas, "SceneRenderer-Texture");
		CHECK_PIXEL(image, -8.0f, 8.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 8.0f, 8.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, -8.0f, -8.0f, 0, 0, 255, 255);
		CHECK_PIXEL(image, 8.0f, -8.0f, 255, 255, 255, 255);
		CHECK_PIXEL(image, 15.5f, 15.5f, 0, 255, 0, 255);
		CHECK_PIXEL(image, 16.5f, 16.5f, 0, 0, 0, 255);
	}

	SECTION("as large as their pixels per unit make them")
	{
		// Two pixels at an eighth of a pixel per unit are 16 units, times the scale of the
		// entity.
		sprite.PixelsPerUnit = 0.125f;
		entity.GetComponent<TransformComponent>().Scale = { 2.0f, 1.0f };

		const Image image = RenderScene(scene, canvas, "SceneRenderer-TextureSize");
		CHECK_PIXEL(image, -8.0f, 4.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 15.5f, 7.5f, 0, 255, 0, 255);
		CHECK_PIXEL(image, -15.5f, -7.5f, 0, 0, 255, 255);
		CHECK_PIXEL(image, 16.5f, 0.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, 0.0f, 8.5f, 0, 0, 0, 255);
	}

	SECTION("in part")
	{
		// The top right quarter of the texture, which is a quarter as large.
		sprite.UVMin = { 0.5f, 0.0f };
		sprite.UVMax = { 1.0f, 0.5f };
		sprite.PixelsPerUnit = 0.125f;
		entity.GetComponent<TransformComponent>().Scale = { 2.0f, 2.0f };

		const Image image = RenderScene(scene, canvas, "SceneRenderer-TexturePart");
		CHECK_PIXEL(image, 0.0f, 0.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, -7.5f, 7.5f, 0, 255, 0, 255);
		CHECK_PIXEL(image, 7.5f, -7.5f, 0, 255, 0, 255);
		CHECK_PIXEL(image, 8.5f, 0.0f, 0, 0, 0, 255);
	}

	SECTION("flipped and tinted")
	{
		sprite.FlipX = true;
		sprite.FlipY = true;
		sprite.Color = { 1.0f, 0.5f, 0.5f, 1.0f };

		const Image image = RenderScene(scene, canvas, "SceneRenderer-TextureFlipped");
		CHECK_PIXEL(image, -8.0f, 8.0f, 255, 128, 128, 255);
		CHECK_PIXEL(image, 8.0f, 8.0f, 0, 0, 128, 255);
		CHECK_PIXEL(image, -8.0f, -8.0f, 0, 128, 0, 255);
		CHECK_PIXEL(image, 8.0f, -8.0f, 255, 0, 0, 255);
	}

	SECTION("with their normal maps")
	{
		// A surface that faces to the right, lit from the right and then from the left.
		Image normals(1, 1);
		normals.SetPixel(0, 0, { 218, 128, 218, 255 });
		assets.WriteImage("Textures/FacingRight.png", normals);

		sprite.Texture.Reset();
		sprite.NormalMap = "Textures/FacingRight.png";
		scene.SetAmbientColor({ 0.0f, 0.0f, 0.0f });

		const Entity lamp = scene.CreateEntity("Lamp");
		Light2DComponent& light = lamp.AddComponent<Light2DComponent>();
		light.Radius = 200.0f;
		light.Height = 8.0f;

		lamp.GetComponent<TransformComponent>().Translation = { 40.0f, 0.0f, 0.0f };
		CHECK(PixelAt(RenderScene(scene, canvas, "SceneRenderer-NormalMapFacing"), 0.0f, 0.0f).r > 150);

		lamp.GetComponent<TransformComponent>().Translation = { -40.0f, 0.0f, 0.0f };
		CHECK(PixelAt(RenderScene(scene, canvas, "SceneRenderer-NormalMapAway"), 0.0f, 0.0f).r == 0);
	}

	SECTION("plain where the texture cannot be loaded")
	{
		// Reported once, not at every frame. The size does not come from a texture either.
		ExpectErrors(1);
		sprite.Texture = "Textures/Missing.png";
		sprite.Color = c_Green;
		sprite.PixelsPerUnit = 0.125f;

		for (int frame = 0; frame < 2; frame++)
		{
			const Image image = RenderScene(scene, canvas, "SceneRenderer-TextureMissing");
			CHECK_PIXEL(image, -15.5f, 15.5f, 0, 255, 0, 255);
			CHECK_PIXEL(image, 8.0f, -8.0f, 0, 255, 0, 255);
			CHECK_PIXEL(image, 16.5f, 0.0f, 0, 0, 0, 255);
		}
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Scenes are lit by the lights of their entities", "[scene][scenerenderer]")
{
	TestCanvas canvas;
	TestCanvas expectedCanvas;

	Scene scene;
	scene.SetAmbientColor({ 0.25f, 0.0f, 0.0f });
	CreateCamera(scene);
	const Entity ground = CreateSprite(scene, "Ground", { 0.0f, 0.0f, 0.0f }, { 64.0f, 64.0f }, c_White);

	const Entity lamp = scene.CreateEntity("Lamp");
	TransformComponent& lampTransform = lamp.GetComponent<TransformComponent>();
	lampTransform.Translation = { -8.0f, 4.0f, 0.0f };
	Light2DComponent& component = lamp.AddComponent<Light2DComponent>();
	component.Color = { 1.0f, 1.0f, 0.5f };
	component.Intensity = 0.75f;
	component.Radius = 24.0f;
	component.Falloff = 2.0f;
	component.Height = 6.0f;

	// The light the component stands for, which Renderer2D draws the ground in.
	Light light;
	light.Position = { -8.0f, 4.0f, 6.0f };
	light.Color = component.Color;
	light.Intensity = component.Intensity;
	light.Radius = component.Radius;
	light.Falloff = component.Falloff;

	SceneLighting lighting;
	lighting.AmbientColor = scene.GetAmbientColor();

	const auto renderExpected = [&](const std::string& name)
	{
		Renderer2D::BeginScene(expectedCanvas.GetFramebuffer(), expectedCanvas.GetViewProjection(), lighting);
		Renderer2D::DrawSprite(MakeTransform({ 0.0f, 0.0f, 0.0f }, { 64.0f, 64.0f }), SpriteParams());
		Renderer2D::EndScene();
		return expectedCanvas.Capture(name);
	};

	SECTION("a point light where its entity is")
	{
		lighting.Lights = { light };

		const Image image = RenderScene(scene, canvas, "SceneRenderer-PointLight");
		CheckSameImage(image, renderExpected("SceneRenderer-PointLight-Expected"));
		CHECK(PixelAt(image, -8.0f, 4.0f).g > 150);
	}

	SECTION("whose reach the scale of its entity does not change")
	{
		lampTransform.Scale = { 4.0f, 0.25f };
		lighting.Lights = { light };

		CheckSameImage(RenderScene(scene, canvas, "SceneRenderer-ScaledLight"), renderExpected("SceneRenderer-ScaledLight-Expected"));
	}

	SECTION("from entities beyond the clip distances of the camera")
	{
		lampTransform.Translation.z = 5000.0f;
		lighting.Lights = { light };

		CheckSameImage(RenderScene(scene, canvas, "SceneRenderer-LightBeyondClip"), renderExpected("SceneRenderer-LightBeyondClip-Expected"));
	}

	SECTION("where the hierarchy puts its entity")
	{
		const Entity rig = scene.CreateEntity("Rig");
		TransformComponent& rigTransform = rig.GetComponent<TransformComponent>();
		rigTransform.Translation = { 8.0f, -8.0f, 0.0f };
		rigTransform.Scale = { 2.0f, 2.0f };
		lamp.SetParent(rig, false);

		// The height is the light's own.
		light.Position = { -8.0f, 0.0f, 6.0f };
		lighting.Lights = { light };

		CheckSameImage(RenderScene(scene, canvas, "SceneRenderer-LightBelowRig"), renderExpected("SceneRenderer-LightBelowRig-Expected"));
	}

	SECTION("a spot light that points where its entity does")
	{
		component.Type = LightType::Spot;
		lampTransform.Rotation = glm::radians(90.0f);

		light.Type = LightType::Spot;
		light.Direction = { 0.0f, 1.0f, 0.0f };
		lighting.Lights = { light };

		const Image image = RenderScene(scene, canvas, "SceneRenderer-SpotLight");
		CheckSameImage(image, renderExpected("SceneRenderer-SpotLight-Expected"));

		// Above the lamp there is light, below it only the ambient light.
		CHECK(PixelAt(image, -8.0f, 12.0f).g > 50);
		CHECK_PIXEL(image, -8.0f, -4.0f, 64, 0, 0, 255);
	}

	SECTION("a spot light of an entity scaled to nothing points along the X axis")
	{
		component.Type = LightType::Spot;
		lampTransform.Rotation = glm::radians(90.0f);
		lampTransform.Scale = { 0.0f, 0.0f };

		light.Type = LightType::Spot;
		light.Direction = { 1.0f, 0.0f, 0.0f };
		lighting.Lights = { light };

		CheckSameImage(RenderScene(scene, canvas, "SceneRenderer-SpotLightUnscaled"), renderExpected("SceneRenderer-SpotLightUnscaled-Expected"));
	}

	SECTION("a directional light that travels where its entity points, at its elevation")
	{
		component.Type = LightType::Directional;
		component.Elevation = glm::radians(30.0f);
		lampTransform.Rotation = glm::radians(180.0f);

		light.Type = LightType::Directional;
		light.Direction = { -std::cos(component.Elevation), 0.0f, -std::sin(component.Elevation) };
		lighting.Lights = { light };

		const Image image = RenderScene(scene, canvas, "SceneRenderer-DirectionalLight");
		CheckSameImage(image, renderExpected("SceneRenderer-DirectionalLight-Expected"));

		// Flat sprites get half of it, the sine of the elevation, everywhere.
		CHECK_PIXEL(image, 0.0f, 0.0f, 159, 96, 48, 255);
		CHECK_PIXEL(image, 30.0f, -30.0f, 159, 96, 48, 255);
	}

	SECTION("no light from lights that are off or whose entities are not active")
	{
		SECTION("off")
		{
			component.Enabled = false;
		}

		SECTION("not active")
		{
			lamp.SetActive(false);
		}

		SECTION("below an entity that is not active")
		{
			const Entity rig = scene.CreateEntity("Rig");
			lamp.SetParent(rig);
			rig.SetActive(false);
		}

		CheckSameImage(RenderScene(scene, canvas, "SceneRenderer-NoLight"), CreateFilledImage({ 64, 0, 0, 255 }));
	}

	SECTION("no light on sprites that are not lit")
	{
		ground.GetComponent<SpriteRendererComponent>().Lit = false;

		CheckSameImage(RenderScene(scene, canvas, "SceneRenderer-Unlit"), CreateFilledImage({ 255, 255, 255, 255 }));
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Scenes can be drawn through a view of their own", "[scene][scenerenderer]")
{
	TestCanvas canvas;
	canvas.Clear(c_Blue);

	// Far beyond the clip distances of any camera there is.
	Scene scene;
	CreateSprite(scene, "Sprite", { 8.0f, 8.0f, 5000.0f }, { 8.0f, 8.0f }, c_Red);

	SECTION("without a camera")
	{
		REQUIRE(SceneRenderer::Render(scene, canvas.GetFramebuffer(), canvas.GetViewProjection()));
	}

	SECTION("with a camera, which is left as it is")
	{
		const Entity camera = CreateCamera(scene, c_Green);
		camera.GetComponent<TransformComponent>().Translation = { 100.0f, 0.0f, 0.0f };

		REQUIRE(SceneRenderer::Render(scene, canvas.GetFramebuffer(), canvas.GetViewProjection()));
		CHECK(camera.GetComponent<CameraComponent>().Camera.GetAspectRatio() == 16.0f / 9.0f);
	}

	// Over what the target held: nothing is cleared, and nothing is left out for its Z.
	const Image image = canvas.Capture("SceneRenderer-OwnView");
	CHECK_PIXEL(image, 8.0f, 8.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, -8.0f, -8.0f, 0, 0, 255, 255);
}

TEST_CASE_METHOD(GraphicsFixture, "Scenes are not drawn without a target", "[scene][scenerenderer]")
{
	Scene scene;
	const Entity camera = CreateCamera(scene);
	CreateSprite(scene, "Sprite", { 0.0f, 0.0f, 0.0f }, { 8.0f, 8.0f }, c_Red);

	ExpectErrors(2);
	CHECK_FALSE(SceneRenderer::Render(scene, nullptr));
	CHECK_FALSE(SceneRenderer::Render(scene, nullptr, glm::mat4(1.0f)));

	// The camera was not touched.
	CHECK(camera.GetComponent<CameraComponent>().Camera.GetAspectRatio() == 16.0f / 9.0f);
}

TEST_CASE_METHOD(GraphicsFixture, "Only what lies between the clip distances of the camera is drawn", "[scene][scenerenderer]")
{
	TestCanvas canvas;

	Scene scene;
	const Entity camera = CreateCamera(scene);
	camera.GetComponent<CameraComponent>().Camera.SetClip(-5.0f, 5.0f);

	// The distance of an entity is the Z of the camera minus its own.
	CreateSprite(scene, "Behind", { -16.0f, 16.0f, 4.0f }, { 8.0f, 8.0f }, c_Red);
	CreateSprite(scene, "Too far behind", { 16.0f, 16.0f, 6.0f }, { 8.0f, 8.0f }, c_Red);
	CreateSprite(scene, "Ahead", { -16.0f, -16.0f, -4.0f }, { 8.0f, 8.0f }, c_Green);
	CreateSprite(scene, "Too far ahead", { 16.0f, -16.0f, -6.0f }, { 8.0f, 8.0f }, c_Green);

	SECTION("from where the camera is")
	{
		const Image image = RenderScene(scene, canvas, "SceneRenderer-Clip");
		CHECK_PIXEL(image, -16.0f, 16.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 16.0f, 16.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, -16.0f, -16.0f, 0, 255, 0, 255);
		CHECK_PIXEL(image, 16.0f, -16.0f, 0, 0, 0, 255);
	}

	SECTION("which they move with")
	{
		camera.GetComponent<TransformComponent>().Translation.z = 10.0f;

		const Image image = RenderScene(scene, canvas, "SceneRenderer-ClipMoved");
		CHECK_PIXEL(image, -16.0f, 16.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, 16.0f, 16.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, -16.0f, -16.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, 16.0f, -16.0f, 0, 0, 0, 255);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Scenes are drawn whatever values their files hold", "[scene][scenerenderer]")
{
	// Values a file can hold, if not ones that make much sense. Nothing in it lights the
	// ground; the black spot light only shows that its odd angles break nothing, on the very
	// pixel it is on and behind it.
	const ScopedWarningCounter warnings;
	const Ref<Scene> scene = SceneSerializer::Deserialize(R"({
		"Lighting": { "AmbientColor": [-1, 0.5, 2] },
		"Entities": [
			{ "Name": "Camera", "Camera": { "OrthographicSize": 64, "BackgroundColor": [2, -1, 0.5, 1] } },
			{ "Name": "Ground", "Transform": { "Translation": [-16, 0, 0], "Scale": [32, 64] }, "SpriteRenderer": { "PixelsPerUnit": -16, "UVMin": [1, 1], "UVMax": [-3, 0], "Tiling": [0, 0] } },
			{ "Name": "No ring", "Transform": { "Scale": [16, 16] }, "CircleRenderer": { "Thickness": -2, "Fade": -1, "Color": [0, 0, 0, 1] } },
			{ "Name": "No ring either", "Transform": { "Scale": [16, 16] }, "CircleRenderer": { "Thickness": 0, "Fade": 1e30, "Color": [0, 0, 0, 1] } },
			{ "Name": "Flat", "Transform": { "Scale": [0, 0] }, "SpriteRenderer": { "Color": [0, 0, 0, 1] } },
			{ "Name": "Dark lamp", "Light2D": { "Intensity": -1, "Radius": 50 } },
			{ "Name": "Lamp without reach", "Light2D": { "Radius": -5, "Falloff": -2, "Height": -3 } },
			{ "Name": "Black spot", "Transform": { "Translation": [-15.5, -0.5, 0] }, "Light2D": { "Type": "Spot", "Color": [0, 0, 0], "Radius": 100, "Falloff": 0, "Height": 0, "InnerAngle": 10, "OuterAngle": -10 } },
			{ "Name": "Sun below", "Light2D": { "Type": "Directional", "Intensity": 1e30, "Elevation": -1.5 } }
		]
	})", "Odd.stscene");
	REQUIRE(scene);
	CHECK(warnings.GetWarningCount() == 0);

	TestCanvas canvas;
	const Image image = RenderScene(*scene, canvas, "SceneRenderer-OddValues");

	// On the left the ground in the ambient light alone, on the right the background.
	// Colors have no less than nothing and no more than all of each channel.
	Image expected = CreateFilledImage({ 255, 0, 128, 255 });
	for (uint32_t y = 0; y < expected.GetHeight(); y++)
	{
		for (uint32_t x = 0; x < expected.GetWidth() / 2; x++)
			expected.SetPixel(x, y, { 0, 128, 255, 255 });
	}

	CheckSameImage(image, expected);
}

TEST_CASE("The view of a camera undoes where it is and how it is turned, not its scale", "[scene][scenerenderer]")
{
	CHECK_MATRIX(SceneRenderer::GetViewMatrix(glm::mat4(1.0f)), glm::mat4(1.0f));

	TransformComponent camera;
	camera.Translation = { 3.0f, -4.0f, 5.0f };
	camera.Rotation = glm::radians(30.0f);
	camera.Scale = { 2.0f, 0.5f };

	// What the camera stands below, scaled and turned and moved as well.
	TransformComponent rig;
	rig.Translation = { -7.0f, 1.0f, 0.5f };
	rig.Rotation = glm::radians(-50.0f);
	rig.Scale = { 3.0f, 3.0f };

	const glm::mat4 transforms[] = { camera.GetTransform(), rig.GetTransform() * camera.GetTransform() };
	for (const glm::mat4& transform : transforms)
	{
		const glm::mat4 view = SceneRenderer::GetViewMatrix(transform);

		// Where the camera is, is the middle of the view, and a unit along its X axis is a
		// unit to the right, however it is scaled. What is above the camera stays above it.
		const glm::vec3 position = glm::vec3(transform[3]);
		const glm::vec3 right = glm::normalize(glm::vec3(transform[0]));
		const glm::vec3 up = { -right.y, right.x, 0.0f };

		INFO("Camera at " << position.x << ", " << position.y << ", " << position.z);
		CHECK(IsAt(view * glm::vec4(position, 1.0f), { 0.0f, 0.0f, 0.0f }));
		CHECK(IsAt(view * glm::vec4(position + right, 1.0f), { 1.0f, 0.0f, 0.0f }));
		CHECK(IsAt(view * glm::vec4(position + up, 1.0f), { 0.0f, 1.0f, 0.0f }));
		CHECK(IsAt(view * glm::vec4(position + glm::vec3(0.0f, 0.0f, 2.0f), 1.0f), { 0.0f, 0.0f, 2.0f }));
	}
}
