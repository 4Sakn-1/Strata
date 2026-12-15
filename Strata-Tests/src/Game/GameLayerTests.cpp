#include "Game/GameTestUtils.h"
#include "GraphicsTestUtils.h"
#include "Scripting/ScriptTestUtils.h"

#include <Strata/Core/Application.h>
#include <Strata/Core/Input.h>
#include <Strata/Events/KeyEvent.h>
#include <Strata/Game/Game.h>
#include <Strata/Game/GameLayer.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>
#include <Strata/Scripting/ScriptEngine.h>
#include <Strata/Utils/PlatformUtils.h>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Lines = std::vector<std::string>;

	constexpr std::string_view c_Script = R"(
		import strata
		from strata import Script

		class Countdown(Script):
			def __init__(self):
				self.frames = 3

			def on_update(self, timestep):
				self.frames -= 1
				print(f"{self.frames} left")
				if self.frames == 0:
					strata.quit(6)

			def on_destroy(self):
				print("destroy")

		class QuitAtOnce(Script):
			def on_create(self):
				strata.quit(8)

		class Hider(Script):
			def on_create(self):
				strata.set_cursor_mode(strata.CursorMode.HIDDEN)
				self.frames = 0

			def on_update(self, timestep):
				self.frames += 1
				if self.frames == 2:
					strata.set_cursor_mode(strata.CursorMode.LOCKED)

		class Filler(Script):
			def on_update(self, timestep):
				strata.set_fullscreen(True)
	)";

	// An application without a window, a GPU and sound, which ends after at most 100 frames
	// of a sixty-fourth of a second.
	ApplicationSpecification GetSpecification()
	{
		ApplicationSpecification specification;
		specification.Name = "GameLayerTests";
		specification.Headless = true;
		specification.EnableGraphics = false;
		specification.FixedTimestep = 1.0f / 64.0f;
		specification.MaxFrames = 100;
		return specification;
	}

	// The scene "Scenes/Main.stscene" of @p assets, with an entity of the class @p className.
	Ref<Scene> LoadScene(const ScopedAssetDirectory& assets, std::string_view className)
	{
		WriteScript(assets, "Scripts/Game.py", c_Script);
		assets.WriteFile("Scenes/Main.stscene", SerializeScriptedScene("Player", "Scripts/Game.py", className));
		const Ref<Scene> scene = SceneSerializer::Load("Scenes/Main.stscene");
		REQUIRE(scene);
		return scene;
	}

}

TEST_CASE("Game layers play the game until it ends", "[game][gamelayer]")
{
	const ScopedAssetDirectory assets("GameLayer-Ends");
	const ScopedErrorCounter errors;
	const ScopedLogCapture log;
	{
		Application application(GetSpecification());
		REQUIRE(ScriptEngine::IsInitialized());

		GameLayer* layer = new GameLayer(LoadScene(assets, "Countdown"));
		application.PushLayer(layer);
		CHECK(layer->GetGame().IsRunning());
		CHECK(application.IsRunning());

		application.Run();
		CHECK(application.GetFrameCount() == 3);
		CHECK(application.GetExitCode() == 6);
		CHECK(layer->GetGame().HasEnded());

		// Without graphics the game is not drawn.
		CHECK(layer->GetFramebuffer() == nullptr);

		// The game stops with the layer, when the application goes.
		CHECK(layer->GetGame().IsRunning());
	}
	CHECK(log.GetClientTexts(LogLevel::Info) == Lines{ "2 left", "1 left", "0 left", "destroy" });
	CHECK(Game::GetRunning() == nullptr);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Game layers give the window the cursor of the game while it runs", "[game][gamelayer][window]")
{
	const ScopedAssetDirectory assets("GameLayer-Cursor");
	const ScopedErrorCounter errors;
	{
		ApplicationSpecification specification = GetSpecification();
		specification.Headless = false;
		specification.WindowVisible = false;
		specification.WindowWidth = 320;
		specification.WindowHeight = 200;
		Application application(specification);
		if (!application.HasWindow())
		{
			if (!PlatformUtils::GetEnvironment("STRATA_REQUIRE_DISPLAY").empty())
				FAIL("No display is available and STRATA_REQUIRE_DISPLAY is set");
			SKIP("No display is available");
		}
		Window& window = application.GetWindow();
		REQUIRE(window.GetCursorMode() == CursorMode::Normal);

		// The scripts that start with the game ask for the cursor before the first frame.
		GameLayer* layer = new GameLayer(LoadScene(assets, "Hider"));
		application.PushLayer(layer);
		CHECK(window.GetCursorMode() == CursorMode::Hidden);
		application.RunFrame(Timestep(1.0f / 64.0f));
		CHECK(window.GetCursorMode() == CursorMode::Hidden);
		application.RunFrame(Timestep(1.0f / 64.0f));
		CHECK(window.GetCursorMode() == CursorMode::Locked);

		// Without the game, the cursor is the normal one again.
		application.PopLayer(layer);
		delete layer;
		CHECK(window.GetCursorMode() == CursorMode::Normal);
	}
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Players switch the game to the screen and back with F11 or Alt+Enter", "[game][gamelayer]")
{
	const ScopedAssetDirectory assets("GameLayer-FullscreenKeys");
	const ScopedErrorCounter errors;
	Application application(GetSpecification());
	GameLayer* layer = new GameLayer(LoadScene(assets, "Hider"));
	application.PushLayer(layer);
	const Game& game = layer->GetGame();
	REQUIRE_FALSE(game.IsFullscreen());

	// The layer handles the presses that switch, and Input sees them all the same.
	const auto press = [&](KeyCode key, bool repeat = false)
	{
		KeyPressedEvent event(key, repeat);
		application.OnEvent(event);
		return event.Handled;
	};
	const auto release = [&](KeyCode key)
	{
		KeyReleasedEvent event(key);
		application.OnEvent(event);
	};
	CHECK(press(Key::F11));
	CHECK(game.IsFullscreen());
	CHECK(Input::IsKeyPressed(Key::F11));
	release(Key::F11);

	// The system repeats a key that is held, which switches nothing.
	CHECK_FALSE(press(Key::F11, true));
	CHECK(game.IsFullscreen());
	release(Key::F11);

	// Enter switches with Alt alone, either of them, and so does the Enter of the keypad.
	CHECK_FALSE(press(Key::Enter));
	CHECK(game.IsFullscreen());
	release(Key::Enter);
	press(Key::LeftAlt);
	CHECK(press(Key::Enter));
	CHECK_FALSE(game.IsFullscreen());
	release(Key::Enter);
	release(Key::LeftAlt);
	press(Key::RightAlt);
	CHECK(press(Key::KPEnter));
	CHECK(game.IsFullscreen());
	release(Key::KPEnter);
	release(Key::RightAlt);

	// Other keys go on to the layers below.
	CHECK_FALSE(press(Key::F10));
	release(Key::F10);
	CHECK(game.IsFullscreen());
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Game layers have the window fill the screen as the game asks", "[game][gamelayer][window]")
{
	// A window that fills the screen shows itself, hidden or not, and covers the screen of
	// whoever runs the tests: it is only tried where a display has to be, as on CI.
	if (PlatformUtils::GetEnvironment("STRATA_REQUIRE_DISPLAY").empty())
		SKIP("Windows fill the screen only where STRATA_REQUIRE_DISPLAY is set");

	const ScopedAssetDirectory assets("GameLayer-Fullscreen");
	const ScopedErrorCounter errors;
	{
		ApplicationSpecification specification = GetSpecification();
		specification.Headless = false;
		specification.WindowVisible = false;
		specification.WindowWidth = 320;
		specification.WindowHeight = 200;
		Application application(specification);
		REQUIRE(application.HasWindow());
		Window& window = application.GetWindow();

		// The game plays in a window until it has asked for the screen in its first update.
		GameLayer* layer = new GameLayer(LoadScene(assets, "Filler"));
		application.PushLayer(layer);
		CHECK_FALSE(window.IsFullscreen());
		application.RunFrame(Timestep(1.0f / 64.0f));
		CHECK(window.IsFullscreen());

		// F11 gives the game its window back at once. The game asks for the screen again in
		// every update, which the window follows.
		KeyPressedEvent press(Key::F11);
		application.OnEvent(press);
		CHECK_FALSE(window.IsFullscreen());
		KeyReleasedEvent release(Key::F11);
		application.OnEvent(release);
		application.RunFrame(Timestep(1.0f / 64.0f));
		CHECK(window.IsFullscreen());
		window.SetFullscreen(false);
	}
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Game layers close the application when their game ends before it starts", "[game][gamelayer]")
{
	const ScopedAssetDirectory assets("GameLayer-QuitAtOnce");
	const ScopedErrorCounter errors;

	Application application(GetSpecification());
	GameLayer* layer = new GameLayer(LoadScene(assets, "QuitAtOnce"));
	application.PushLayer(layer);
	CHECK_FALSE(application.IsRunning());
	CHECK(application.GetExitCode() == 8);
	CHECK_FALSE(layer->CouldNotStart());

	application.Run();
	CHECK(application.GetFrameCount() == 0);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Game layers close the application when the game cannot start", "[game][gamelayer]")
{
	REQUIRE(Project::GetActive() == nullptr);

	Application application(GetSpecification());
	const ScopedErrorCounter errors;
	GameLayer* layer = new GameLayer();
	application.PushLayer(layer);
	CHECK(errors.GetErrorCount() == 1);
	CHECK(layer->CouldNotStart());
	CHECK_FALSE(layer->GetGame().IsRunning());
	CHECK_FALSE(application.IsRunning());
	CHECK(application.GetExitCode() == 1);

	application.Run();
	CHECK(application.GetFrameCount() == 0);
}

TEST_CASE("Game layers play the start scene of the active project", "[game][gamelayer]")
{
	const Ref<Project> project = Project::Create(CreateCleanDirectory("GameLayer-StartScene"), "Countdown");
	REQUIRE(project);
	WriteProjectFile(*project, "Scripts/Game.py", Dedent(c_Script));
	WriteProjectFile(*project, "Scenes/Main.stscene", SerializeScriptedScene("Player", "Scripts/Game.py", "Countdown"));
	project->GetSpecification().StartScene = "Scenes/Main.stscene";
	project->GetAssetSource()->Refresh();

	const ScopedErrorCounter errors;
	Application application(GetSpecification());
	const ScopedActiveProject active(project);

	application.PushLayer(new GameLayer());
	application.Run();
	CHECK(application.GetExitCode() == 6);
	CHECK(application.GetFrameCount() == 3);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Game layers draw the game the size of the window", "[game][gamelayer][renderer]")
{
	ApplicationSpecification specification = GetHeadlessSpecification("GameLayerTests");
	specification.WindowWidth = 64;
	specification.WindowHeight = 32;
	specification.MaxFrames = 2;
	GraphicsFixture fixture(specification);
	Application& application = fixture.GetApplication();

	// The camera sees 32 units from top to bottom and, the window being twice as wide as it
	// is high, 64 from left to right: a unit is a pixel.
	const Ref<Scene> scene = CreateRef<Scene>();
	CameraComponent& camera = scene->CreateEntity("Camera").AddComponent<CameraComponent>();
	camera.Camera.SetOrthographicSize(32.0f);
	camera.BackgroundColor = { 0.0f, 0.0f, 1.0f, 1.0f };
	const Entity square = scene->CreateEntity("Square");
	square.GetComponent<TransformComponent>().Translation = { 16.0f, 0.0f, 0.0f };
	square.GetComponent<TransformComponent>().Scale = { 8.0f, 8.0f };
	square.AddComponent<SpriteRendererComponent>().Color = { 1.0f, 0.0f, 0.0f, 1.0f };

	GameLayer* layer = new GameLayer(scene);
	application.PushLayer(layer);
	application.Run();
	CHECK(application.GetFrameCount() == 2);
	CHECK(application.GetExitCode() == 0);

	const Ref<Framebuffer>& framebuffer = layer->GetFramebuffer();
	REQUIRE(framebuffer);
	CHECK(framebuffer->GetWidth() == 64);
	CHECK(framebuffer->GetHeight() == 32);

	const Image image = framebuffer->ReadPixels();
	REQUIRE(image.IsValid());
	image.SavePNG(GetOutputDirectory() / "images" / "GameLayer-Drawn.png");

	// The square covers the pixels from x 44 to 51 and from y 12 to 19.
	CHECK(image.GetPixel(48, 16) == glm::u8vec4(255, 0, 0, 255));
	CHECK(image.GetPixel(44, 12) == glm::u8vec4(255, 0, 0, 255));
	CHECK(image.GetPixel(51, 19) == glm::u8vec4(255, 0, 0, 255));
	CHECK(image.GetPixel(43, 16) == glm::u8vec4(0, 0, 255, 255));
	CHECK(image.GetPixel(52, 16) == glm::u8vec4(0, 0, 255, 255));
	CHECK(image.GetPixel(32, 16) == glm::u8vec4(0, 0, 255, 255));
	CHECK(image.GetPixel(0, 0) == glm::u8vec4(0, 0, 255, 255));
	CHECK(image.GetPixel(63, 31) == glm::u8vec4(0, 0, 255, 255));
}
