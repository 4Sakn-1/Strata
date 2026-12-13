#include "Editor/EditorTestUtils.h"
#include "GraphicsTestUtils.h"
#include "TestUtils.h"

#include <Editor/EditorCamera.h>
#include <Editor/EditorScene.h>
#include <Editor/TransformGizmo.h>
#include <Editor/ViewportPanel.h>

#include <Strata/Core/Application.h>
#include <Strata/Events/MouseEvent.h>
#include <Strata/ImGui/ImGuiItemRecorder.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Prefab.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <imgui.h>

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

#include <cmath>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

	// Creates a project whose game starts with a scene that @p fill fills, with the files
	// that @p addFiles writes into its asset directory, and opens it.
	void OpenScene(EditorFixture& fixture, const std::string& directory, const std::function<void(Scene&)>& fill, const std::function<void(const std::filesystem::path&)>& addFiles = {})
	{
		const Ref<Project> project = CreateTestProject(directory, "View Game");
		Scene scene;
		fill(scene);
		REQUIRE(SceneSerializer::Save(scene, project->GetAssetDirectory() / "Scenes" / "View.stscene"));
		project->GetSpecification().StartScene = "Scenes/View.stscene";
		REQUIRE(project->Save());
		if (addFiles)
			addFiles(project->GetAssetDirectory());

		// The panel appears with the scene, is laid out in the frame after, and draws the
		// scene at its size in the frame after that, when its camera takes on that size.
		REQUIRE(fixture.GetEditor().OpenProject(project->GetProjectFile()));
		fixture.RunFrames(3);
		const ViewportPanel& viewport = fixture.GetEditor().GetViewport();
		REQUIRE(viewport.GetFramebuffer());
		REQUIRE(glm::vec2(viewport.GetCamera().GetViewportSize()) == glm::floor(viewport.GetViewMax() - viewport.GetViewMin()));
	}

	// A sprite in a color of its own that light does not change, @p size units large.
	Entity CreateSprite(Scene& scene, const std::string& name, const glm::vec2& position, const glm::vec2& size, const glm::vec4& color)
	{
		const Entity entity = scene.CreateEntity(name);
		TransformComponent& transform = entity.GetComponent<TransformComponent>();
		transform.Translation = { position, 0.0f };
		transform.Scale = size;
		SpriteRendererComponent& sprite = entity.AddComponent<SpriteRendererComponent>();
		sprite.Color = color;
		sprite.Lit = false;
		return entity;
	}

	ViewportPanel& GetViewport(EditorFixture& fixture)
	{
		return fixture.GetEditor().GetViewport();
	}

	// What the view shows, which the panel draws at the start of the next frame.
	Image CaptureView(EditorFixture& fixture, const std::string& name)
	{
		fixture.RunFrames();
		const Ref<Framebuffer>& framebuffer = GetViewport(fixture).GetFramebuffer();
		REQUIRE(framebuffer);
		Image image = framebuffer->ReadPixels();
		REQUIRE(image.IsValid());
		CHECK(image.SavePNG(GetOutputDirectory() / "images" / (name + ".png")));
		return image;
	}

	// The pixel of the view that holds the point @p point of the view.
	glm::ivec4 PixelAt(const Image& image, const glm::vec2& point)
	{
		const glm::vec2 pixel = glm::floor(point);
		REQUIRE(pixel.x >= 0.0f);
		REQUIRE(pixel.y >= 0.0f);
		REQUIRE(pixel.x < (float)image.GetWidth());
		REQUIRE(pixel.y < (float)image.GetHeight());
		return glm::ivec4(image.GetPixel((uint32_t)pixel.x, (uint32_t)pixel.y));
	}

	// Whether a line one pixel wide that runs through @p point has the color @p color: one of
	// the pixels across it, from the one before the point to the one after, has it.
	bool LineHasColor(const Image& image, const glm::vec2& point, const glm::vec2& across, const glm::ivec4& color)
	{
		for (const float offset : { -1.0f, 0.0f, 1.0f })
		{
			if (ColorsMatch(PixelAt(image, point + across * offset), color))
				return true;
		}
		return false;
	}

	// A color with straight alpha over the background of the view, as the renderer blends
	// them into the 8 bits a channel of the view.
	glm::ivec4 OverBackground(const glm::vec4& color)
	{
		const glm::vec3 background = glm::round(glm::vec3(ViewportPanel::BackgroundColor) * 255.0f) / 255.0f;
		const glm::vec3 mixed = glm::vec3(color) * color.a + background * (1.0f - color.a);
		return glm::ivec4(glm::round(mixed * 255.0f), 255.0f);
	}

	// Where the user interface shows a point of the world, on the whole pixel that ImGui takes
	// the mouse to be on.
	glm::vec2 ToScreen(EditorFixture& fixture, const glm::vec2& world)
	{
		const ViewportPanel& viewport = GetViewport(fixture);
		return glm::floor(viewport.GetViewMin() + viewport.GetCamera().WorldToViewport(world));
	}

	// The point of the view under a point of the user interface.
	glm::vec2 ToView(EditorFixture& fixture, const glm::vec2& screen)
	{
		return screen - GetViewport(fixture).GetViewMin();
	}

	// A color as ImGui draws it, in 8 bits a channel.
	glm::ivec4 ToImGuiColor(const glm::vec4& color)
	{
		return glm::ivec4(glm::clamp(color, 0.0f, 1.0f) * 255.0f + 0.5f);
	}

	// The transform of the entity of the scene that is named @p name.
	TransformComponent GetTransform(EditorFixture& fixture, std::string_view name)
	{
		return fixture.FindEntity(name).GetComponent<TransformComponent>();
	}

	// The angle in the world, counter-clockwise, from @p from to @p to around @p center, all
	// three points of the user interface.
	float GetWorldAngle(const glm::vec2& center, const glm::vec2& from, const glm::vec2& to)
	{
		const glm::vec2 a(from.x - center.x, center.y - from.y);
		const glm::vec2 b(to.x - center.x, center.y - to.y);
		return std::atan2(a.x * b.y - a.y * b.x, glm::dot(a, b));
	}

}

TEST_CASE("The viewport shows the scene over a grid of world units", "[editor][viewport]")
{
	EditorFixture fixture;
	OpenScene(fixture, "Editor-Viewport-Scene", [](Scene& scene)
	{
		CreateSprite(scene, "Ship", { 0.0f, 0.0f }, { 2.0f, 2.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
	});
	const ViewportPanel& viewport = GetViewport(fixture);
	const EditorCamera& camera = viewport.GetCamera();
	const Image image = CaptureView(fixture, "Editor-Viewport-Scene");

	// As large as the panel shows it, with the origin of the world in the middle at first.
	CHECK(glm::vec2(image.GetWidth(), image.GetHeight()) == glm::floor(viewport.GetViewMax() - viewport.GetViewMin()));
	CHECK(glm::uvec2(image.GetWidth(), image.GetHeight()) == camera.GetViewportSize());
	CHECK(camera.GetPosition() == glm::vec2(0.0f));
	CHECK(camera.GetSize() == EditorCamera::DefaultSize);

	// Ten units high and between 120 and 1200 pixels, the view has its lines a unit apart,
	// the closest power of ten that keeps them 12 pixels apart.
	INFO("The view is " << image.GetWidth() << " by " << image.GetHeight() << " pixels");
	REQUIRE(image.GetHeight() >= 120);
	REQUIRE(image.GetHeight() < 1200);
	CHECK(viewport.GetGridSpacing() == 1.0f);

	// The scene over the grid, and the background between the lines of the grid.
	const glm::ivec4 background = OverBackground(glm::vec4(0.0f));
	CHECK(ColorsMatch(PixelAt(image, camera.WorldToViewport({ 0.5f, 0.5f })), { 255, 0, 0, 255 }));
	CHECK(ColorsMatch(PixelAt(image, camera.WorldToViewport({ 2.5f, 2.5f })), background));
	CHECK(ColorsMatch(PixelAt(image, camera.WorldToViewport({ -2.5f, -2.5f })), background));

	// The axes through the origin, and the other lines.
	const glm::vec2 right(1.0f, 0.0f);
	const glm::vec2 down(0.0f, 1.0f);
	CHECK(LineHasColor(image, camera.WorldToViewport({ 2.5f, 0.0f }), down, OverBackground(ViewportPanel::XAxisColor)));
	CHECK(LineHasColor(image, camera.WorldToViewport({ 0.0f, 2.5f }), right, OverBackground(ViewportPanel::YAxisColor)));
	CHECK(LineHasColor(image, camera.WorldToViewport({ 3.0f, 2.5f }), right, OverBackground(ViewportPanel::GridColor)));
	CHECK(LineHasColor(image, camera.WorldToViewport({ 2.5f, -3.0f }), down, OverBackground(ViewportPanel::GridColor)));
}

TEST_CASE("The grid of the viewport is a power of ten of world units, as the zoom allows", "[editor][viewport]")
{
	EditorFixture fixture;
	OpenScene(fixture, "Editor-Viewport-Grid", [](Scene&) {});
	ViewportPanel& viewport = GetViewport(fixture);
	EditorCamera& camera = viewport.GetCamera();

	for (const float size : { 0.05f, 1.0f, 10.0f, 300.0f, 5000.0f })
	{
		camera.SetSize(size);
		const float spacing = viewport.GetGridSpacing();
		INFO("The view is " << size << " units high and its grid " << spacing << " units");

		// A power of ten...
		const float exponent = std::round(std::log10(spacing));
		CHECK(spacing == std::pow(10.0f, exponent));
		// ...whose lines are far enough apart to be told apart, and the closest such.
		const float pixels = spacing / camera.GetUnitsPerPixel();
		CHECK(pixels >= 12.0f);
		CHECK(pixels < 120.0f);
	}
}

TEST_CASE("Clicks into the viewport select what is seen there", "[editor][viewport]")
{
	EditorFixture fixture;
	OpenScene(fixture, "Editor-Viewport-Click", [](Scene& scene)
	{
		CreateSprite(scene, "Back", { 0.0f, 0.0f }, { 2.0f, 2.0f }, { 0.0f, 0.0f, 1.0f, 1.0f });
		CreateSprite(scene, "Front", { 1.0f, 0.0f }, { 2.0f, 2.0f }, { 0.0f, 1.0f, 0.0f, 1.0f });
	});

	// What is drawn last is on top.
	fixture.Click(ToScreen(fixture, { 0.5f, 0.0f }));
	CHECK(fixture.GetSelectedName() == "Front");
	fixture.WaitPastDoubleClickTime();
	fixture.Click(ToScreen(fixture, { -0.5f, 0.0f }));
	CHECK(fixture.GetSelectedName() == "Back");

	// Other buttons select nothing.
	fixture.WaitPastDoubleClickTime();
	fixture.Click(ToScreen(fixture, { 1.5f, 0.0f }), Mouse::ButtonRight);
	CHECK(fixture.GetSelectedName() == "Back");

	// A click where nothing is seen selects nothing.
	fixture.WaitPastDoubleClickTime();
	fixture.Click(ToScreen(fixture, { 3.0f, 2.0f }));
	CHECK(fixture.GetSelectedName() == "nothing");

	// Selecting is no change of the scene.
	CHECK_FALSE(fixture.GetScene().CanUndo());
}

TEST_CASE("The wheel of the mouse zooms the viewport where the mouse is", "[editor][viewport]")
{
	EditorFixture fixture;
	OpenScene(fixture, "Editor-Viewport-Zoom", [](Scene&) {});
	const EditorCamera& camera = GetViewport(fixture).GetCamera();

	const glm::vec2 mouse = ToScreen(fixture, { 2.0f, 1.0f });
	fixture.MoveMouse(mouse);
	const glm::vec2 seen = camera.ViewportToWorld(ToView(fixture, mouse));

	// As the camera zooms about a point: what is under the mouse stays there.
	EditorCamera expected = camera;
	expected.Zoom(1.0f, ToView(fixture, mouse));
	fixture.Scroll(1.0f);
	CHECK(camera.GetSize() == expected.GetSize());
	CHECK_THAT(camera.GetSize(), WithinRel(EditorCamera::DefaultSize / EditorCamera::ZoomFactor, 1.0e-6f));
	CHECK(camera.GetPosition() == expected.GetPosition());
	CHECK_THAT(camera.ViewportToWorld(ToView(fixture, mouse)).x, WithinAbs(seen.x, 1.0e-5));
	CHECK_THAT(camera.ViewportToWorld(ToView(fixture, mouse)).y, WithinAbs(seen.y, 1.0e-5));

	expected.Zoom(-2.0f, ToView(fixture, mouse));
	fixture.Scroll(-2.0f);
	CHECK(camera.GetSize() == expected.GetSize());
	CHECK(camera.GetPosition() == expected.GetPosition());
	CHECK(camera.GetSize() > EditorCamera::DefaultSize);
}

TEST_CASE("Dragging with the right or the middle button of the mouse moves the view", "[editor][viewport]")
{
	EditorFixture fixture;
	OpenScene(fixture, "Editor-Viewport-Pan", [](Scene& scene)
	{
		CreateSprite(scene, "Ship", { 0.0f, 0.0f }, { 2.0f, 2.0f }, { 1.0f, 1.0f, 1.0f, 1.0f });
	});
	const EditorCamera& camera = GetViewport(fixture).GetCamera();

	// Whole pixels, in four moves of whole pixels, as ImGui takes the mouse to whole pixels.
	const glm::vec2 from = ToScreen(fixture, { 2.0f, 1.0f });
	const glm::vec2 to = from + glm::vec2(80.0f, -40.0f);
	const glm::vec2 step = (to - from) / 4.0f;

	for (const MouseCode button : { Mouse::ButtonRight, Mouse::ButtonMiddle })
	{
		INFO("The button is " << (int)button);
		EditorCamera expected = camera;
		for (int i = 0; i < 4; i++)
			expected.Pan(step);

		fixture.WaitPastDoubleClickTime();
		const glm::vec2 seen = camera.ViewportToWorld(ToView(fixture, from));
		fixture.Drag(from, to, button);
		CHECK(camera.GetPosition() == expected.GetPosition());
		// What was under the mouse moved along with it.
		CHECK_THAT(camera.ViewportToWorld(ToView(fixture, to)).x, WithinAbs(seen.x, 1.0e-5));
		CHECK_THAT(camera.ViewportToWorld(ToView(fixture, to)).y, WithinAbs(seen.y, 1.0e-5));
	}

	// The left button does not move the view.
	const glm::vec2 position = camera.GetPosition();
	fixture.WaitPastDoubleClickTime();
	fixture.Drag(from, to);
	CHECK(camera.GetPosition() == position);
	CHECK(camera.GetSize() == EditorCamera::DefaultSize);
}

TEST_CASE("The viewport frames the selected entity", "[editor][viewport]")
{
	EditorFixture fixture;
	OpenScene(fixture, "Editor-Viewport-Frame", [](Scene& scene)
	{
		// Half a turn and twice as wide as high, its bounds in the world are high.
		const Entity ship = CreateSprite(scene, "Ship", { 3.0f, 4.0f }, { 2.0f, 1.0f }, { 1.0f, 1.0f, 1.0f, 1.0f });
		ship.GetComponent<TransformComponent>().Rotation = glm::half_pi<float>();
		scene.CreateEntity("Marker").GetComponent<TransformComponent>().Translation = { 7.0f, -2.0f, 0.0f };
	});
	EditorScene& scene = fixture.GetScene();
	const EditorCamera& camera = GetViewport(fixture).GetCamera();

	// Nothing selected, nothing framed.
	fixture.PressKey(Key::F);
	CHECK(camera.GetPosition() == glm::vec2(0.0f));

	// With the key F, as the camera frames the bounds of the entity in the world. A float
	// does not hold the cosine of a quarter turn: it is off zero by less than 1e-7.
	scene.SelectEntity(fixture.FindEntity("Ship"));
	fixture.RunFrames();
	EditorCamera expected = camera;
	expected.Frame({ 2.5f, 3.0f }, { 3.5f, 5.0f });
	fixture.PressKey(Key::F);
	CHECK_THAT(camera.GetPosition().x, WithinAbs(3.0, 1.0e-5));
	CHECK_THAT(camera.GetPosition().y, WithinAbs(4.0, 1.0e-5));
	CHECK_THAT(camera.GetSize(), WithinAbs(expected.GetSize(), 1.0e-5));

	// An entity that draws nothing is only centered, from the menu.
	scene.SelectEntity(fixture.FindEntity("Marker"));
	fixture.RunFrames();
	const float size = camera.GetSize();
	fixture.ClickItem("Edit", "##MainMenuBar");
	fixture.ClickItem("Frame Selected", "Edit");
	fixture.RunFrames();
	CHECK(camera.GetPosition() == glm::vec2(7.0f, -2.0f));
	CHECK(camera.GetSize() == size);
}

TEST_CASE("The viewport outlines the selected entity and frames the cameras of the scene", "[editor][viewport]")
{
	EditorFixture fixture;
	OpenScene(fixture, "Editor-Viewport-Overlays", [](Scene& scene)
	{
		CreateSprite(scene, "Ship", { 0.0f, 0.0f }, { 2.0f, 2.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
		scene.CreateEntity("Marker").GetComponent<TransformComponent>().Translation = { -3.0f, 2.0f, 0.0f };
		const Entity camera = scene.CreateEntity("Camera");
		camera.GetComponent<TransformComponent>().Translation = { 40.0f, 0.0f, 0.0f };
		camera.AddComponent<CameraComponent>().Camera.SetOrthographicSize(3.0f);
	});
	EditorScene& scene = fixture.GetScene();
	EditorCamera& camera = GetViewport(fixture).GetCamera();
	const glm::ivec4 selection = OverBackground(ViewportPanel::SelectionColor);

	// Outlines are drawn inside the bounds, two pixels wide: the pixel one in from the top
	// edge of the sprite is part of it.
	const glm::vec2 edge = camera.WorldToViewport({ 0.5f, 1.0f }) + glm::vec2(0.0f, 1.0f);
	CHECK_FALSE(ColorsMatch(PixelAt(CaptureView(fixture, "Editor-Viewport-Unselected"), edge), selection));

	scene.SelectEntity(fixture.FindEntity("Ship"));
	CHECK(ColorsMatch(PixelAt(CaptureView(fixture, "Editor-Viewport-Selected"), edge), selection));

	// An entity that draws nothing has a mark twelve pixels wide around its position.
	scene.SelectEntity(fixture.FindEntity("Marker"));
	const glm::vec2 mark = camera.WorldToViewport({ -3.0f, 2.0f }) + glm::vec2(5.0f, 0.0f);
	CHECK(ColorsMatch(PixelAt(CaptureView(fixture, "Editor-Viewport-Mark"), mark), selection));

	// Cameras show what they see of the window of the game: 3 units high, as wide as the
	// window of the project is for that, with lines one pixel wide inside that frame. Its
	// edges are between the lines of the grid, a unit apart, which would show through.
	scene.SelectEntity(Entity());
	camera.SetPosition({ 40.0f, 0.0f });
	REQUIRE(GetViewport(fixture).GetGridSpacing() == 1.0f);
	const ProjectSpecification& settings = fixture.GetEditor().GetProject()->GetSpecification();
	const float halfWidth = 1.5f * (float)settings.WindowWidth / (float)settings.WindowHeight;
	const Image image = CaptureView(fixture, "Editor-Viewport-Camera");
	const glm::ivec4 frame = OverBackground(ViewportPanel::CameraColor);
	const glm::vec2 top = camera.WorldToViewport({ 40.5f, 1.5f }) + glm::vec2(0.0f, 0.5f);
	const glm::vec2 side = camera.WorldToViewport({ 40.0f + halfWidth, 0.5f }) - glm::vec2(0.5f, 0.0f);
	CHECK(LineHasColor(image, top, { 0.0f, 1.0f }, frame));
	CHECK(LineHasColor(image, side, { 1.0f, 0.0f }, frame));
	CHECK_FALSE(LineHasColor(image, camera.WorldToViewport({ 40.5f, 0.5f }), { 0.0f, 1.0f }, frame));
}

TEST_CASE("The handles in the viewport move, turn and scale the selected entity", "[editor][viewport][gizmo]")
{
	EditorFixture fixture;
	OpenScene(fixture, "Editor-Viewport-Handles", [](Scene& scene)
	{
		CreateSprite(scene, "Ship", { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 0.0f, 0.0f, 1.0f });
	});
	EditorScene& scene = fixture.GetScene();
	scene.SelectEntity(fixture.FindEntity("Ship"));
	fixture.RunFrames();

	ViewportPanel& viewport = GetViewport(fixture);
	const EditorCamera& camera = viewport.GetCamera();
	TransformGizmo& gizmo = viewport.GetGizmo();
	const float unitsPerPixel = camera.GetUnitsPerPixel();

	// Whole pixels, as ImGui takes the mouse to whole pixels: the middle of the handles, and
	// the middle of the arrow or the axis of X.
	const glm::vec2 origin = ToScreen(fixture, { 0.0f, 0.0f });
	const glm::vec2 grip = origin + glm::vec2(std::floor(gizmo.GetSize() / 2.0f), 0.0f);

	SECTION("The arrows move it, a step a drag")
	{
		// Along X only: 60 pixels to the right, and 20 down.
		CHECK(gizmo.GetMode() == TransformGizmo::Mode::Move);
		fixture.Drag(grip, grip + glm::vec2(60.0f, 20.0f));
		CHECK_THAT(GetTransform(fixture, "Ship").Translation.x, WithinAbs(60.0f * unitsPerPixel, 1.0e-5));
		CHECK(GetTransform(fixture, "Ship").Translation.y == 0.0f);
		CHECK(fixture.GetSelectedName() == "Ship");
		CHECK_FALSE(scene.IsChanging());
		CHECK(scene.GetUndoName() == "Move Ship");

		scene.Undo();
		CHECK(glm::vec3(GetTransform(fixture, "Ship").Translation) == glm::vec3(0.0f));
		CHECK_FALSE(scene.CanUndo());
	}

	SECTION("With Ctrl, onto the lines of the grid")
	{
		fixture.Drag(origin, origin + glm::vec2(41.0f, -23.0f), Mouse::ButtonLeft, 4, KeyModifiers::Command);
		const float spacing = viewport.GetGridSpacing();
		const glm::vec2 expected = glm::round(glm::vec2(41.0f, 23.0f) * unitsPerPixel / spacing) * spacing;
		CHECK_THAT(GetTransform(fixture, "Ship").Translation.x, WithinAbs(expected.x, 1.0e-6));
		CHECK_THAT(GetTransform(fixture, "Ship").Translation.y, WithinAbs(expected.y, 1.0e-6));
	}

	SECTION("The ring turns it")
	{
		fixture.PressKey(Key::E);
		REQUIRE(gizmo.GetMode() == TransformGizmo::Mode::Rotate);
		const float radius = std::round(gizmo.GetSize() * 0.875f);
		const glm::vec2 from = origin + glm::vec2(radius, 0.0f);
		const glm::vec2 to = origin + glm::vec2(0.0f, -radius);
		fixture.Drag(from, to);

		// As far as the mouse went around the entity, where the view shows it.
		const glm::vec2 center = viewport.GetViewMin() + camera.WorldToViewport({ 0.0f, 0.0f });
		CHECK_THAT(GetTransform(fixture, "Ship").Rotation, WithinAbs(GetWorldAngle(center, from, to), 1.0e-5));
		CHECK_THAT(GetTransform(fixture, "Ship").Rotation, WithinAbs(glm::half_pi<float>(), 0.03));
		CHECK(scene.GetUndoName() == "Rotate Ship");
	}

	SECTION("The axes scale it")
	{
		fixture.PressKey(Key::R);
		REQUIRE(gizmo.GetMode() == TransformGizmo::Mode::Scale);
		fixture.Drag(grip, grip + glm::vec2(39.0f, 0.0f));
		CHECK_THAT(GetTransform(fixture, "Ship").Scale.x, WithinAbs(0.5f * (1.0f + 39.0f / gizmo.GetSize()), 1.0e-6));
		CHECK(GetTransform(fixture, "Ship").Scale.y == 0.5f);
		CHECK(scene.GetUndoName() == "Scale Ship");
	}

	SECTION("The tools come from the buttons and the keys, and without handles, clicks select")
	{
		fixture.PressKey(Key::E);
		CHECK(gizmo.GetMode() == TransformGizmo::Mode::Rotate);
		fixture.PressKey(Key::R);
		CHECK(gizmo.GetMode() == TransformGizmo::Mode::Scale);
		fixture.PressKey(Key::Q);
		CHECK(gizmo.GetMode() == TransformGizmo::Mode::Select);
		fixture.PressKey(Key::W);
		CHECK(gizmo.GetMode() == TransformGizmo::Mode::Move);
		fixture.ClickItem("Rotate", ViewportPanel::Title);
		CHECK(gizmo.GetMode() == TransformGizmo::Mode::Rotate);
		fixture.WaitPastDoubleClickTime();
		fixture.ClickItem("Select", ViewportPanel::Title);
		CHECK(gizmo.GetMode() == TransformGizmo::Mode::Select);

		// Next to the ship, where the arrow of X was, nothing is seen.
		fixture.WaitPastDoubleClickTime();
		fixture.Drag(grip, grip + glm::vec2(60.0f, 20.0f));
		CHECK(fixture.GetSelectedName() == "nothing");
		CHECK(glm::vec3(GetTransform(fixture, "Ship").Translation) == glm::vec3(0.0f));
		CHECK_FALSE(scene.CanUndo());
	}
}

TEST_CASE("A drag of the handles ends when the viewport is no longer shown", "[editor][viewport][gizmo]")
{
	// The panel by itself, in a window of its own that the test shows and hides. Nothing
	// draws the scene, so that the camera keeps the size it begins with.
	InterfaceFixture fixture;
	EditorScene scene;
	scene.CreateEntity("Ship");
	ViewportPanel viewport;
	bool open = true;
	fixture.GetApplication().PushLayer(new InterfaceLayer([&]
	{
		ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
		ImGui::SetNextWindowSize(ImVec2(800.0f, 600.0f));
		viewport.OnImGuiRender(scene, fixture.GetImGuiLayer(), open);
	}));
	fixture.RunFrames(2);

	const glm::vec2 origin = glm::floor(viewport.GetViewMin() + viewport.GetCamera().WorldToViewport({ 0.0f, 0.0f }));
	const glm::vec2 grip = origin + glm::vec2(std::floor(viewport.GetGizmo().GetSize() / 2.0f), 0.0f);
	REQUIRE(glm::all(glm::lessThan(grip + glm::vec2(30.0f, 0.0f), viewport.GetViewMax())));

	fixture.MoveMouse(grip);
	MouseButtonPressedEvent press(Mouse::ButtonLeft);
	fixture.GetApplication().OnEvent(press);
	fixture.RunFrames();
	fixture.MoveMouse(grip + glm::vec2(30.0f, 0.0f));
	REQUIRE(viewport.GetGizmo().IsDragging());
	REQUIRE(scene.IsChanging());
	const float moved = scene.GetSelectedEntity().GetComponent<TransformComponent>().Translation.x;
	CHECK(moved > 0.0f);

	// Closed, the view lets go of the entity where it was, in a step of its own.
	open = false;
	fixture.RunFrames();
	CHECK_FALSE(viewport.GetGizmo().IsDragging());
	CHECK_FALSE(scene.IsChanging());
	CHECK(scene.GetUndoName() == "Move Ship");

	// Letting go of the button later changes nothing more.
	open = true;
	fixture.MoveMouse(grip + glm::vec2(60.0f, 0.0f));
	MouseButtonReleasedEvent release(Mouse::ButtonLeft);
	fixture.GetApplication().OnEvent(release);
	fixture.RunFrames(2);
	CHECK(scene.GetSelectedEntity().GetComponent<TransformComponent>().Translation.x == moved);
	scene.Undo();
	CHECK(scene.GetUndoName() == "Create Ship");
}

TEST_CASE("A drag of the handles ends with the scene that it began in", "[editor][viewport][gizmo]")
{
	EditorFixture fixture;
	OpenScene(fixture, "Editor-Viewport-HandlesReopen", [](Scene& scene)
	{
		CreateSprite(scene, "Ship", { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 0.0f, 0.0f, 1.0f });
	});
	fixture.GetScene().SelectEntity(fixture.FindEntity("Ship"));
	fixture.RunFrames();

	const ViewportPanel& viewport = GetViewport(fixture);
	const glm::vec2 grip = ToScreen(fixture, { 0.0f, 0.0f }) + glm::vec2(std::floor(viewport.GetGizmo().GetSize() / 2.0f), 0.0f);
	fixture.MoveMouse(grip);
	MouseButtonPressedEvent press(Mouse::ButtonLeft);
	fixture.GetApplication().OnEvent(press);
	fixture.RunFrames();
	fixture.MoveMouse(grip + glm::vec2(30.0f, 0.0f));
	REQUIRE(viewport.GetGizmo().IsDragging());

	// A tool opens the scene again, with the same entities, while the button is held.
	REQUIRE(fixture.GetEditor().OpenScene("Scenes/View.stscene"));
	CHECK_FALSE(viewport.GetGizmo().IsDragging());
	fixture.MoveMouse(grip + glm::vec2(60.0f, 0.0f));
	MouseButtonReleasedEvent release(Mouse::ButtonLeft);
	fixture.GetApplication().OnEvent(release);
	fixture.RunFrames();

	CHECK(glm::vec3(GetTransform(fixture, "Ship").Translation) == glm::vec3(0.0f));
	CHECK_FALSE(fixture.GetScene().CanUndo());
	CHECK_FALSE(fixture.GetScene().HasUnsavedChanges());
}

TEST_CASE("The handles are drawn over the viewport and light up under the mouse", "[editor][viewport][gizmo]")
{
	EditorFixture fixture;
	OpenScene(fixture, "Editor-Viewport-HandleColors", [](Scene& scene)
	{
		CreateSprite(scene, "Ship", { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 0.0f, 0.0f, 1.0f });
	});
	fixture.GetScene().SelectEntity(fixture.FindEntity("Ship"));
	fixture.RunFrames();

	const TransformGizmo& gizmo = GetViewport(fixture).GetGizmo();
	const glm::vec2 origin = ToScreen(fixture, { 0.0f, 0.0f });
	const float half = std::floor(gizmo.GetSize() / 2.0f);
	const glm::vec2 right = origin + glm::vec2(half, 0.0f);
	const glm::vec2 up = origin + glm::vec2(0.0f, -half);
	const glm::vec2 across(0.0f, 1.0f);
	const glm::vec2 along(1.0f, 0.0f);
	INFO("The handles are " << gizmo.GetSize() << " pixels large around (" << origin.x << ", " << origin.y << ")");

	// The arrows, and the square in the middle over the ship.
	Image image = fixture.Capture("Editor-Viewport-Handles");
	CHECK(LineHasColor(image, right, across, ToImGuiColor(TransformGizmo::XColor)));
	CHECK(LineHasColor(image, up, along, ToImGuiColor(TransformGizmo::YColor)));
	CHECK(ColorsMatch(PixelAt(image, origin), ToImGuiColor(TransformGizmo::XYColor)));

	// The arrow under the mouse.
	fixture.MoveMouse(right);
	fixture.RunFrames();
	image = fixture.Capture("Editor-Viewport-HandlesHovered");
	CHECK(LineHasColor(image, right, across, ToImGuiColor(TransformGizmo::HighlightColor)));
	CHECK(LineHasColor(image, up, along, ToImGuiColor(TransformGizmo::YColor)));

	// The ring, and in the mode Select, none: the ship, under the square, shows.
	fixture.PressKey(Key::E);
	const float radius = std::round(gizmo.GetSize() * 0.875f);
	image = fixture.Capture("Editor-Viewport-Ring");
	CHECK(LineHasColor(image, origin + glm::vec2(0.0f, radius), across, ToImGuiColor(TransformGizmo::RingColor)));
	fixture.PressKey(Key::Q);
	image = fixture.Capture("Editor-Viewport-NoHandles");
	CHECK_FALSE(LineHasColor(image, right, across, ToImGuiColor(TransformGizmo::XColor)));
	CHECK(ColorsMatch(PixelAt(image, origin), { 255, 0, 0, 255 }));
}

TEST_CASE("Textures and prefabs dropped on the viewport are put where they are dropped", "[editor][viewport]")
{
	EditorFixture fixture;
	OpenScene(fixture, "Editor-Viewport-Drop", [](Scene&) {}, [](const std::filesystem::path& assets)
	{
		REQUIRE(Image(40, 20).SavePNG(assets / "Textures" / "Box.png"));
		Scene source;
		const Entity satellite = source.CreateEntity("Satellite");
		satellite.GetComponent<TransformComponent>().Translation = { 5.0f, 5.0f, 0.5f };
		source.CreateEntity("Antenna").SetParent(satellite, false);
		const Ref<Prefab> prefab = Prefab::Create(satellite);
		REQUIRE(prefab);
		REQUIRE(prefab->Save(assets / "Prefabs" / "Satellite.stprefab"));
	});
	fixture.PushAssetWindow({ "Textures/Box.png", "Prefabs/Satellite.stprefab", "Sounds/Beep.wav" });
	EditorScene& scene = fixture.GetScene();
	const EditorCamera& camera = GetViewport(fixture).GetCamera();

	// Where the mouse lets go, in the world.
	const glm::vec2 target = ToScreen(fixture, { 2.0f, 1.0f });
	const glm::vec2 position = camera.ViewportToWorld(ToView(fixture, target));

	SECTION("A texture becomes a sprite of its shape")
	{
		fixture.Drag(fixture.GetItem("Textures/Box.png", "Assets").GetVisibleCenter(), target);
		fixture.RunFrames();
		const Entity box = fixture.FindEntity("Box");
		CHECK(glm::vec2(box.GetComponent<TransformComponent>().Translation) == position);
		const SpriteRendererComponent& sprite = box.GetComponent<SpriteRendererComponent>();
		CHECK(sprite.Texture.GetPath() == "Textures/Box.png");
		CHECK(sprite.GetSize() == glm::vec2(1.0f, 0.5f));
		CHECK(fixture.GetSelectedName() == "Box");
		CHECK(scene.GetUndoName() == "Create Box");
	}

	SECTION("A prefab is put there")
	{
		fixture.Drag(fixture.GetItem("Prefabs/Satellite.stprefab", "Assets").GetVisibleCenter(), target);
		fixture.RunFrames();
		const Entity satellite = fixture.FindEntity("Satellite");
		CHECK(glm::vec3(satellite.GetComponent<TransformComponent>().Translation) == glm::vec3(position, 0.5f));
		CHECK(satellite.GetChildren().size() == 1);
		CHECK(fixture.GetSelectedName() == "Satellite");
		CHECK(scene.GetUndoName() == "Instantiate Satellite");
	}

	SECTION("Other files are not taken")
	{
		fixture.Drag(fixture.GetItem("Sounds/Beep.wav", "Assets").GetVisibleCenter(), target);
		fixture.RunFrames();
		CHECK_FALSE(scene.CanUndo());
	}
}
