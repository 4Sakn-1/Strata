#include "Editor/Automation/AutomationTestUtils.h"
#include "Editor/EditorTestUtils.h"
#include "Game/GameTestUtils.h"
#include "GraphicsTestUtils.h"
#include "TestUtils.h"

#include <Editor/Automation/EditorAutomation.h>
#include <Editor/Automation/ImageTools.h>
#include <Editor/EditorCamera.h>
#include <Editor/EditorLayer.h>
#include <Editor/EditorScene.h>
#include <Editor/ImportSettings.h>
#include <Editor/ViewportPanel.h>

#include <Strata/Asset/AssetManager.h>
#include <Strata/Core/Application.h>
#include <Strata/Core/Buffer.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/ImGui/ImGuiLayer.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Renderer/Texture.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <system_error>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	constexpr glm::ivec4 c_Red = { 255, 0, 0, 255 };
	constexpr glm::ivec4 c_Green = { 0, 255, 0, 255 };
	constexpr glm::ivec4 c_Blue = { 0, 0, 255, 255 };
	constexpr glm::ivec4 c_White = { 255, 255, 255, 255 };
	constexpr glm::ivec4 c_Magenta = { 255, 0, 255, 255 };

	// What render_scene gave back: the text that describes the image, and the image.
	struct Rendering
	{
		Json Description;
		Image Picture;
	};

	Rendering Render(AutomationFixture& fixture, const Json& arguments)
	{
		const ToolResult result = fixture.Call("render_scene", arguments);
		INFO("The tool gave back " << result.Result.dump());
		REQUIRE_FALSE(result.IsError);
		REQUIRE(result.Texts.size() == 1);
		REQUIRE(result.Images.size() == 1);
		CHECK(result.Images[0].MimeType == "image/png");

		Rendering rendering{ ParseJson(result.Texts[0]), Image::Decode(result.Images[0].Bytes, "render_scene") };
		REQUIRE(rendering.Picture);
		CHECK(rendering.Picture.GetWidth() == rendering.Description.at("width"));
		CHECK(rendering.Picture.GetHeight() == rendering.Description.at("height"));
		return rendering;
	}

	// Checks the pixel (@p x, @p y) of @p image, counted from its top-left corner.
	void CheckPixel(const Image& image, uint32_t x, uint32_t y, const glm::ivec4& expected)
	{
		const glm::ivec4 actual(image.GetPixel(x, y));
		INFO("The pixel (" << x << ", " << y << ") is " << ToString(actual) << ", not " << ToString(expected));
		CHECK(ColorsMatch(actual, expected));
	}

	Entity CreateSquare(Scene& scene, const std::string& name, const glm::vec3& position, const glm::vec4& color)
	{
		const Entity entity = scene.CreateEntity(name);
		TransformComponent& transform = entity.GetComponent<TransformComponent>();
		transform.Translation = position;
		transform.Scale = { 2.0f, 2.0f };
		entity.AddComponent<SpriteRendererComponent>().Color = color;
		return entity;
	}

	void SetWindowSize(AutomationFixture& fixture, uint32_t width, uint32_t height)
	{
		ProjectSpecification settings = fixture.GetEditor().GetProject()->GetSpecification();
		settings.WindowWidth = width;
		settings.WindowHeight = height;
		REQUIRE(fixture.GetEditor().SetProjectSettings(settings));
	}

	Image ReadImageFile(const Project& project, const std::string& path)
	{
		const std::optional<Buffer> bytes = FileSystem::ReadFileBinary(project.GetAssetDirectory() / FileSystem::ToPath(path));
		REQUIRE(bytes);
		Image image = Image::Decode(std::span<const uint8_t>(bytes->Data(), (size_t)bytes->Size()), path);
		REQUIRE(image);
		return image;
	}

	void WriteImage(const Project& project, const std::string& path)
	{
		const Buffer encoded = Image(2, 2).EncodePNG();
		REQUIRE(FileSystem::WriteFileBinary(project.GetAssetDirectory() / FileSystem::ToPath(path), std::span<const uint8_t>(encoded.Data(), (size_t)encoded.Size())));
	}

	// Puts a directory where the import settings of @p path would be written, which keeps
	// them from being written.
	void BlockImportSettings(const Project& project, const std::string& path)
	{
		std::error_code error;
		REQUIRE(std::filesystem::create_directories(project.GetAssetDirectory() / FileSystem::ToPath(path + ".meta"), error));
	}

}

TEST_CASE("Agents see the scene through its camera", "[editor][automation][image]")
{
	const Ref<Project> project = CreateTestProject("Automation-Render-Camera");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	Scene& scene = *fixture.GetScene().GetScene();

	// The camera shows 10 units of height, and 20 of width in an image twice as wide as it is
	// high: a unit is 3.2 pixels, and the image shows x from -10 to 10 and y from -5 to 5.
	const Entity camera = scene.GetPrimaryCameraEntity();
	REQUIRE(camera);
	camera.GetComponent<CameraComponent>().BackgroundColor = { 0.0f, 0.0f, 1.0f, 1.0f };
	CreateSquare(scene, "Middle", { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
	CreateSquare(scene, "Up Right", { 6.0f, 3.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 1.0f });
	// Farther from the camera than it sees.
	CreateSquare(scene, "Far", { -6.0f, 0.0f, 5000.0f }, { 1.0f, 1.0f, 1.0f, 1.0f });

	Rendering rendering = Render(fixture, ParseJson(R"json({ "width": 64, "height": 32 })json"));
	Json expected = ParseJson(R"json({ "width": 64, "height": 32, "view": { "center": [0, 0], "width": 20, "height": 10, "rotation": 0, "camera": null } })json");
	expected["view"]["camera"] = JsonUtils::FromUUID(camera.GetUUID());
	CHECK(rendering.Description == expected);
	CheckPixel(rendering.Picture, 32, 16, c_Red);
	CheckPixel(rendering.Picture, 51, 6, c_Green);
	CheckPixel(rendering.Picture, 12, 16, c_Blue);
	CheckPixel(rendering.Picture, 1, 30, c_Blue);

	// Where the camera is, turned as it is.
	TransformComponent& transform = camera.GetComponent<TransformComponent>();
	transform.Translation = { 6.0f, 3.0f, 0.0f };
	transform.Rotation = 0.25f;
	rendering = Render(fixture, ParseJson(R"json({ "width": 64, "height": 32 })json"));
	const Json& view = rendering.Description.at("view");
	CHECK(view.at("center") == ParseJson("[6, 3]"));
	CHECK_THAT(view.at("rotation").get<double>(), Catch::Matchers::WithinAbs(0.25, 1e-6));
	CheckPixel(rendering.Picture, 32, 16, c_Green);
	CheckPixel(rendering.Picture, 1, 1, c_Blue);

	// Its scale is no part of what it sees, and an axis scaled to nothing leaves the other to
	// say how it is turned.
	transform.Scale = { 0.0f, 3.0f };
	rendering = Render(fixture, ParseJson(R"json({ "width": 64, "height": 32 })json"));
	CHECK(rendering.Description.at("view").at("height") == 10);
	CHECK_THAT(rendering.Description.at("view").at("rotation").get<double>(), Catch::Matchers::WithinAbs(0.25, 1e-6));
	CheckPixel(rendering.Picture, 32, 16, c_Green);
	CheckPixel(rendering.Picture, 1, 1, c_Blue);
	transform.Scale = { 1.0f, 1.0f };

	// Of the shape of the window of the game unless the arguments say otherwise, and never
	// larger than an image can be.
	SetWindowSize(fixture, 160, 90);
	rendering = Render(fixture, Json::object());
	CHECK(rendering.Picture.GetWidth() == 160);
	CHECK(rendering.Picture.GetHeight() == 90);
	CHECK(Render(fixture, ParseJson(R"json({ "width": 80 })json")).Picture.GetHeight() == 45);
	CHECK(Render(fixture, ParseJson(R"json({ "height": 30 })json")).Picture.GetWidth() == 53);
	SetWindowSize(fixture, 8000, 1000);
	rendering = Render(fixture, Json::object());
	CHECK(rendering.Picture.GetWidth() == ImageTools::MaxImageSize);
	CHECK(rendering.Picture.GetHeight() == 256);
	CHECK(Render(fixture, ParseJson(R"json({ "width": 100 })json")).Picture.GetHeight() == 13);
	static_assert(ImageTools::MaxImageSize == 2048);

	// Seeing changes nothing.
	CHECK_FALSE(fixture.GetScene().CanUndo());
	CHECK_FALSE(fixture.GetScene().HasUnsavedChanges());
}

TEST_CASE("Agents see any part of the world", "[editor][automation][image]")
{
	const Ref<Project> project = CreateTestProject("Automation-Render-View");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	Scene& scene = *fixture.GetScene().GetScene();

	// Whatever its Z, and with no camera at all.
	scene.DestroyEntity(scene.GetPrimaryCameraEntity());
	CreateSquare(scene, "Far", { -6.0f, 0.0f, 5000.0f }, { 1.0f, 1.0f, 1.0f, 1.0f });

	// 4 units in 40 pixels: x from -8 to -4 and y from -2 to 2.
	Rendering rendering = Render(fixture, ParseJson(R"json({ "width": 40, "height": 40, "view": { "center": [-6, 0], "height": 4 }, "background": [1, 0, 1] })json"));
	CHECK(rendering.Description == ParseJson(R"json({ "width": 40, "height": 40, "view": { "center": [-6, 0], "width": 4, "height": 4, "rotation": 0, "camera": null } })json"));
	CheckPixel(rendering.Picture, 20, 20, c_White);
	CheckPixel(rendering.Picture, 1, 1, c_Magenta);
	CheckPixel(rendering.Picture, 38, 38, c_Magenta);

	// On the background of the view of the editor without one of its own.
	rendering = Render(fixture, ParseJson(R"json({ "width": 40, "height": 20, "view": { "center": [0, 0], "height": 2 } })json"));
	CHECK(rendering.Description.at("view").at("width") == 4);
	const glm::ivec4 background = glm::ivec4(glm::round(glm::vec4(glm::vec3(ViewportPanel::BackgroundColor), 1.0f) * 255.0f));
	CheckPixel(rendering.Picture, 20, 10, background);
}

TEST_CASE("Agents are told why the scene cannot be seen", "[editor][automation][image]")
{
	const Ref<Project> project = CreateTestProject("Automation-Render-Refused");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	Scene& scene = *fixture.GetScene().GetScene();
	const std::string noCamera = "The scene has no camera to be seen through: give one of its active entities a Camera that is Primary, or give 'view'.";

	// Cameras that are not primary, or not active, are not seen through.
	const Entity camera = scene.GetPrimaryCameraEntity();
	camera.GetComponent<CameraComponent>().Primary = false;
	CHECK(fixture.CallForError("render_scene") == noCamera);
	camera.GetComponent<CameraComponent>().Primary = true;
	camera.SetActive(false);
	CHECK(fixture.CallForError("render_scene") == noCamera);
	camera.SetActive(true);

	CHECK(fixture.CallForError("render_scene", ParseJson(R"json({ "background": [0, 0, 0] })json")) == "'background' is for a 'view': through the camera, the scene is drawn on the background of the camera.");
	// The heights that the view of the editor can have.
	CHECK(fixture.CallForError("render_scene", ParseJson(R"json({ "view": { "center": [0, 0], "height": 0 } })json")) == "The arguments do not fit the tool 'render_scene': 'view.height' has to be at least 0.01.");
	CHECK(fixture.CallForError("render_scene", ParseJson(R"json({ "view": { "center": [0, 0], "height": -2 } })json")) == "The arguments do not fit the tool 'render_scene': 'view.height' has to be at least 0.01.");
	CHECK(fixture.CallForError("render_scene", ParseJson(R"json({ "view": { "center": [0, 0], "height": 100001 } })json")) == "The arguments do not fit the tool 'render_scene': 'view.height' can be at most 100000.");
	CHECK(fixture.CallForError("render_scene", ParseJson(R"json({ "view": { "center": [0, 0], "height": 1e39 } })json")) == "The arguments do not fit the tool 'render_scene': 'view.height' can be at most 100000.");
	static_assert(EditorCamera::MinSize == 0.01f && EditorCamera::MaxSize == 100000.0f);
	CHECK(fixture.CallForError("render_scene", ParseJson(R"json({ "view": { "center": [1e39, 0], "height": 2 } })json")) == "'view.center' holds a number that is too large.");
	CHECK(fixture.CallForError("render_scene", ParseJson(R"json({ "view": { "center": [0, 0] } })json")) == "The arguments do not fit the tool 'render_scene': 'view.height' is missing.");
	CHECK(fixture.CallForError("render_scene", ParseJson(R"json({ "view": { "center": [0, 0], "height": 2 }, "background": [2, 0, 0] })json")) == "The arguments do not fit the tool 'render_scene': 'background[0]' can be at most 1.");
	CHECK(fixture.CallForError("render_scene", ParseJson(R"json({ "width": 0 })json")) == "The arguments do not fit the tool 'render_scene': 'width' has to be at least 1.");
	CHECK(fixture.CallForError("render_scene", ParseJson(R"json({ "height": 2049 })json")) == "The arguments do not fit the tool 'render_scene': 'height' can be at most 2048.");
}

TEST_CASE("An editor without graphics makes no images", "[editor][automation][image]")
{
	const Ref<Project> project = CreateTestProject("Automation-Render-No-Graphics");

	ApplicationSpecification specification;
	specification.Name = "ImageToolsTests";
	specification.Headless = true;
	specification.EnableGraphics = false;
	specification.EnableScripting = false;
	specification.FixedTimestep = 1.0f / 60.0f;

	const ScopedErrorCounter errors;
	{
		Application application(specification);
		ImGuiLayer* imGuiLayer = new ImGuiLayer();
		application.PushOverlay(imGuiLayer);
		EditorLayer* editor = new EditorLayer(*imGuiLayer, EditorSpecification{ project->GetProjectFile() });
		application.PushLayer(editor);
		application.RunFrame();
		REQUIRE(editor->GetProject());

		EditorAutomation automation(*editor);
		AgentSession session(automation);
		CHECK(session.CallForError("render_scene") == "The editor has no graphics device to draw with, and so makes no images.");

		// Images are still made without one.
		CHECK(session.CallForJson("create_image", ParseJson(R"json({ "path": "Textures/Red.png", "fill": "#FF0000", "width": 2, "height": 1 })json")).at("width") == 2);
		CheckPixel(ReadImageFile(*project, "Textures/Red.png"), 1, 0, c_Red);
	}
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Agents draw images for sprites", "[editor][automation][image]")
{
	const Ref<Project> project = CreateTestProject("Automation-Create-Image");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });

	// Pixel art: a character for every pixel, rows from the top.
	Json created = fixture.CallForJson("create_image", ParseJson(R"json({
		"path": "Textures/Ship.png",
		"rows": [ "#.", ".#", "#+" ],
		"palette": { "#": "#FF0000", ".": "#00000000", "+": "#00ff0080" }
	})json"));
	CHECK(created == ParseJson(R"json({ "path": "Textures/Ship.png", "width": 2, "height": 3, "filter": null, "wrap": "Clamp" })json"));
	Image image = ReadImageFile(*project, "Textures/Ship.png");
	CHECK(image.GetWidth() == 2);
	CHECK(image.GetHeight() == 3);
	CheckPixel(image, 0, 0, c_Red);
	CheckPixel(image, 1, 0, { 0, 0, 0, 0 });
	CheckPixel(image, 0, 1, { 0, 0, 0, 0 });
	CheckPixel(image, 1, 1, c_Red);
	CheckPixel(image, 0, 2, c_Red);
	CheckPixel(image, 1, 2, { 0, 255, 0, 128 });

	// Sprites draw it at once.
	const Ref<Texture2D> texture = AssetManager::Get<Texture2D>("Textures/Ship.png");
	REQUIRE(texture);
	CHECK(texture->GetWidth() == 2);
	CHECK(texture->GetHeight() == 3);

	// One color all over, with import settings, in place of the file that was there.
	created = fixture.CallForJson("create_image", ParseJson(R"json({ "path": "Textures/Ship.png", "fill": "#0000FF", "width": 3, "height": 2, "filter": "Nearest", "wrap": "Repeat" })json"));
	CHECK(created == ParseJson(R"json({ "path": "Textures/Ship.png", "width": 3, "height": 2, "filter": "Nearest", "wrap": "Repeat" })json"));
	image = ReadImageFile(*project, "Textures/Ship.png");
	CHECK(image.GetWidth() == 3);
	CheckPixel(image, 2, 1, c_Blue);
	CHECK(ImportSettings::ReadTexture("Textures/Ship.png") == ImportSettings::Texture{ TextureFilter::Nearest, TextureWrap::Repeat });
	const Ref<Texture2D> replaced = AssetManager::Get<Texture2D>("Textures/Ship.png");
	REQUIRE(replaced);
	CHECK(replaced->GetWidth() == 3);

	// The settings that the file had stay without new ones.
	created = fixture.CallForJson("create_image", ParseJson(R"json({ "path": "Textures/Ship.png", "fill": "#0000ff", "width": 1, "height": 1 })json"));
	CHECK(created.at("filter") == "Nearest");
	CHECK(created.at("wrap") == "Repeat");

	CHECK(fixture.GetScene().GetScene()->GetEntityCount() == 1);
}

TEST_CASE("Agents are told what is wrong with the images they draw", "[editor][automation][image]")
{
	const Ref<Project> project = CreateTestProject("Automation-Create-Image-Refused");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	const auto refuse = [&](const char* arguments)
	{
		return fixture.CallForError("create_image", ParseJson(arguments));
	};

	const std::string either = "Give the pixels either as 'rows' with a 'palette', or as one 'fill' color with a 'width' and a 'height'.";
	CHECK(refuse(R"json({ "path": "Textures/A.png" })json") == either);
	CHECK(refuse(R"json({ "path": "Textures/A.png", "fill": "#FFFFFF", "rows": [ "#" ], "palette": { "#": "#FFFFFF" } })json") == either);
	CHECK(refuse(R"json({ "path": "Textures/A.jpg", "fill": "#FFFFFF", "width": 1, "height": 1 })json") == "'path' is 'Textures/A.jpg', which is not the path of a PNG file: its name has to end in .png.");

	CHECK(refuse(R"json({ "path": "Textures/A.png", "fill": "#FFFFFF", "width": 1 })json") == "'fill' takes a 'width' and a 'height', and no 'palette'.");
	CHECK(refuse(R"json({ "path": "Textures/A.png", "fill": "#FFFFFF", "width": 1, "height": 1, "palette": {} })json") == "'fill' takes a 'width' and a 'height', and no 'palette'.");
	CHECK(refuse(R"json({ "path": "Textures/A.png", "fill": "white", "width": 1, "height": 1 })json") == "'fill' is 'white', which is no color: colors are written '#RRGGBB', or '#RRGGBBAA' with alpha.");
	CHECK(refuse(R"json({ "path": "Textures/A.png", "fill": "#FFFFFG", "width": 1, "height": 1 })json") == "'fill' is '#FFFFFG', which is no color: colors are written '#RRGGBB', or '#RRGGBBAA' with alpha.");

	CHECK(refuse(R"json({ "path": "Textures/A.png", "rows": [ "#" ] })json") == "'rows' takes a 'palette', and no 'width' or 'height': the rows say how large the image is.");
	CHECK(refuse(R"json({ "path": "Textures/A.png", "rows": [ "#" ], "palette": { "#": "#FFFFFF" }, "height": 1 })json") == "'rows' takes a 'palette', and no 'width' or 'height': the rows say how large the image is.");
	CHECK(refuse(R"json({ "path": "Textures/A.png", "rows": [ "#" ], "palette": { "##": "#FFFFFF" } })json") == "'palette' names '##', which is not one printable ASCII character.");
	CHECK(refuse(R"json({ "path": "Textures/A.png", "rows": [ "#" ], "palette": { "é": "#FFFFFF" } })json") == "'palette' names 'é', which is not one printable ASCII character.");
	CHECK(refuse(R"json({ "path": "Textures/A.png", "rows": [ "#" ], "palette": { "#": "#FFF" } })json") == "'palette.#' is '#FFF', which is no color: colors are written '#RRGGBB', or '#RRGGBBAA' with alpha.");
	CHECK(refuse(R"json({ "path": "Textures/A.png", "rows": [ "##", "#" ], "palette": { "#": "#FFFFFF" } })json") == "'rows[1]' has 1 character, but 'rows[0]' has 2 characters: all rows are equally long.");
	CHECK(refuse(R"json({ "path": "Textures/A.png", "rows": [ "#", "##" ], "palette": { "#": "#FFFFFF" } })json") == "'rows[1]' has 2 characters, but 'rows[0]' has 1 character: all rows are equally long.");
	CHECK(refuse(R"json({ "path": "Textures/A.png", "rows": [ "#.#" ], "palette": { "#": "#FFFFFF" } })json") == "'rows[0]' holds '.' at 1, which 'palette' has no color for.");
	CHECK(refuse(R"json({ "path": "Textures/A.png", "rows": [ "##", "#é" ], "palette": { "#": "#FFFFFF" } })json") == "'rows[1]' holds a character that is no printable ASCII at 1, which 'palette' has no color for.");
	CHECK(refuse(R"json({ "path": "Textures/A.png", "rows": [ "#", "" ], "palette": { "#": "#FFFFFF" } })json") == "The arguments do not fit the tool 'create_image': 'rows[1]' cannot be empty.");
	CHECK(refuse(R"json({ "path": "Textures/A.png", "fill": "#FFFFFF", "width": 2049, "height": 1 })json") == "The arguments do not fit the tool 'create_image': 'width' can be at most 2048.");
	CHECK(refuse(R"json({ "path": "Textures/A.png", "fill": "#FFFFFF", "width": 1, "height": 1, "filter": "Bilinear" })json") == "The arguments do not fit the tool 'create_image': 'filter' has to be one of Nearest, Linear.");

	// Nothing was written so far.
	CHECK_FALSE(FileSystem::Exists(project->GetAssetDirectory() / "Textures"));

	fixture.ExpectErrors(1);
	CHECK(refuse(R"json({ "path": "../A.png", "fill": "#FFFFFF", "width": 1, "height": 1 })json") == "The image could not be written to '../A.png'.");

	// The image is replaced when only its import settings could not be written.
	fixture.CallForJson("create_image", ParseJson(R"json({ "path": "Textures/B.png", "fill": "#000000", "width": 1, "height": 1 })json"));
	BlockImportSettings(*project, "Textures/B.png");
	fixture.ExpectErrors(1);
	CHECK(refuse(R"json({ "path": "Textures/B.png", "fill": "#FFFFFF", "width": 1, "height": 1, "wrap": "Repeat" })json") == "The image was written to 'Textures/B.png', but its import settings could not be.");
	CheckPixel(ReadImageFile(*project, "Textures/B.png"), 0, 0, c_White);
}

TEST_CASE("Agents change how textures are sampled", "[editor][automation][image]")
{
	const Ref<Project> project = CreateTestProject("Automation-Texture-Settings");
	WriteImage(*project, "Textures/Ship.png");
	WriteProjectFile(*project, "Scripts/Ship.py", "import strata\n");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });

	Json settings = fixture.CallForJson("set_texture_settings", ParseJson(R"json({ "path": "textures/SHIP.png", "filter": "Nearest" })json"));
	CHECK(settings == ParseJson(R"json({ "path": "Textures/Ship.png", "filter": "Nearest", "wrap": "Clamp" })json"));
	CHECK(ImportSettings::ReadTexture("Textures/Ship.png") == ImportSettings::Texture{ TextureFilter::Nearest, TextureWrap::Clamp });

	// What is not given stays.
	settings = fixture.CallForJson("set_texture_settings", ParseJson(R"json({ "path": "Textures/Ship.png", "wrap": "Repeat" })json"));
	CHECK(settings == ParseJson(R"json({ "path": "Textures/Ship.png", "filter": "Nearest", "wrap": "Repeat" })json"));
	settings = fixture.CallForJson("set_texture_settings", ParseJson(R"json({ "path": "Textures/Ship.png", "filter": null })json"));
	CHECK(settings == ParseJson(R"json({ "path": "Textures/Ship.png", "filter": null, "wrap": "Repeat" })json"));
	CHECK(ImportSettings::ReadTexture("Textures/Ship.png") == ImportSettings::Texture{ std::nullopt, TextureWrap::Repeat });

	// Files that other programs wrote are found.
	WriteImage(*project, "Textures/Later.png");
	CHECK(fixture.CallForJson("set_texture_settings", ParseJson(R"json({ "path": "Textures/Later.png", "filter": "Linear" })json")).at("filter") == "Linear");
	CHECK(ImportSettings::ReadTexture("Textures/Later.png").Filter == TextureFilter::Linear);

	// And so are the settings that they wrote, which are kept where the call leaves them alone.
	const std::filesystem::path laterSettings = project->GetAssetDirectory() / "Textures" / "Later.png.meta";
	REQUIRE(FileSystem::WriteFileText(laterSettings, R"({ "Version": 1, "Wrap": "Repeat" })"));
	CHECK(fixture.CallForJson("set_texture_settings", ParseJson(R"json({ "path": "Textures/Later.png", "filter": "Nearest" })json")) == ParseJson(R"json({ "path": "Textures/Later.png", "filter": "Nearest", "wrap": "Repeat" })json"));

	// Settings that cannot be read are said to be so once, and stay as they are.
	REQUIRE(FileSystem::WriteFileText(laterSettings, "{ broken"));
	fixture.ExpectErrors(1);
	CHECK(fixture.CallForError("set_texture_settings", ParseJson(R"json({ "path": "Textures/Later.png", "filter": "Linear" })json")) == "The import settings of 'Textures/Later.png' could not be written.");
	CHECK(FileSystem::ReadFileText(laterSettings) == "{ broken");

	CHECK(fixture.CallForError("set_texture_settings", ParseJson(R"json({ "path": "Scripts/Ship.py", "filter": "Nearest" })json")) == "'path' is 'Scripts/Ship.py', which is not an image file that textures are read from.");
	CHECK(fixture.CallForError("set_texture_settings", ParseJson(R"json({ "path": "Textures/Missing.png", "filter": "Nearest" })json")) == "There is no file 'Textures/Missing.png' in the assets.");
	CHECK(fixture.CallForError("set_texture_settings", ParseJson(R"json({ "path": "Textures/Ship.png", "filter": "Bilinear" })json")) == "The arguments do not fit the tool 'set_texture_settings': 'filter' has to be one of Nearest, Linear, null.");

	// A call that changes nothing changes no file either.
	const std::filesystem::path shipSettings = project->GetAssetDirectory() / "Textures" / "Ship.png.meta";
	const std::optional<std::string> before = FileSystem::ReadFileText(shipSettings);
	REQUIRE(before);
	CHECK(fixture.CallForError("set_texture_settings", ParseJson(R"json({ "path": "Textures/Ship.png" })json")) == "Give 'filter', 'wrap' or both: they are what the call changes.");
	CHECK(FileSystem::ReadFileText(shipSettings) == before);

	WriteImage(*project, "Textures/Blocked.png");
	BlockImportSettings(*project, "Textures/Blocked.png");
	fixture.ExpectErrors(1);
	CHECK(fixture.CallForError("set_texture_settings", ParseJson(R"json({ "path": "Textures/Blocked.png", "wrap": "Repeat" })json")) == "The import settings of 'Textures/Blocked.png' could not be written.");
}
