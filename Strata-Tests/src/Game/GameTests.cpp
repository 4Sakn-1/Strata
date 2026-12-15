#include "Game/GameTestUtils.h"
#include "GraphicsTestUtils.h"
#include "Scripting/ScriptTestUtils.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetSource.h>
#include <Strata/Audio/SceneAudio.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Log.h>
#include <Strata/Game/Game.h>
#include <Strata/Physics/PhysicsWorld2D.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Lines = std::vector<std::string>;

	// Steps of a sixty-fourth of a second, which floats hold exactly.
	constexpr float c_Step = 1.0f / 64.0f;

	// Every entity says what happens to it, and some do more in their first update or as they
	// go.
	constexpr std::string_view c_Script = R"(
		import strata
		from strata import Script

		class Recorder(Script):
			def on_create(self):
				print(f"{self.entity.name} create")

			def on_update(self, timestep):
				print(f"{self.entity.name} update")

			def on_destroy(self):
				print(f"{self.entity.name} destroy")

		class Changer(Recorder):
			def on_update(self, timestep):
				super().on_update(timestep)
				print(f"{self.entity.name} loads {strata.load_scene('Scenes/Second.stscene')}")

		class ChangerThatQuits(Changer):
			def on_destroy(self):
				super().on_destroy()
				strata.quit(4)

		class ChangerThatChangesAgain(Changer):
			def on_destroy(self):
				super().on_destroy()
				strata.load_scene("Scenes/Third.stscene")

		class Quitter(Recorder):
			def on_update(self, timestep):
				super().on_update(timestep)
				strata.load_scene("Scenes/Second.stscene")
				strata.quit(5)

		class QuitterThenChanger(Recorder):
			def on_update(self, timestep):
				super().on_update(timestep)
				strata.quit()
				print(f"{self.entity.name} loads {strata.load_scene('Scenes/Second.stscene')}")

		class Leaver(Recorder):
			def on_destroy(self):
				super().on_destroy()
				print(f"{self.entity.name} loads {strata.load_scene('Scenes/Second.stscene')}")
	)";

	// Assets with the script above and the scenes "First", "Second" and "Third". The entity of
	// the first scene has the class @p firstClass, the others only say what happens to them.
	void WriteScenes(const ScopedAssetDirectory& assets, std::string_view firstClass)
	{
		WriteScript(assets, "Scripts/Game.py", c_Script);
		assets.WriteFile("Scenes/First.stscene", SerializeScriptedScene("First", "Scripts/Game.py", firstClass));
		assets.WriteFile("Scenes/Second.stscene", SerializeScriptedScene("Second", "Scripts/Game.py", "Recorder"));
		assets.WriteFile("Scenes/Third.stscene", SerializeScriptedScene("Third", "Scripts/Game.py", "Recorder"));
	}

	// What scripts print while a game starts with the scene "First".
	Lines Start(Game& game)
	{
		const Ref<Scene> scene = SceneSerializer::Load("Scenes/First.stscene");
		REQUIRE(scene);

		const ScopedLogCapture log;
		REQUIRE(game.Start(scene));
		return log.GetClientTexts(LogLevel::Info);
	}

	// What scripts print while a game moves on by a frame.
	Lines Update(Game& game)
	{
		const ScopedLogCapture log;
		game.OnUpdate(c_Step);
		return log.GetClientTexts(LogLevel::Info);
	}

	// What scripts print while a game stops.
	Lines Stop(Game& game)
	{
		const ScopedLogCapture log;
		game.Stop();
		return log.GetClientTexts(LogLevel::Info);
	}

	// The name of the one entity of the scene of a game.
	std::string GetSceneName(const Game& game)
	{
		REQUIRE(game.GetScene());
		const std::vector<Entity> entities = game.GetScene()->GetEntitiesInOrder();
		REQUIRE(entities.size() == 1);
		return entities[0].GetName();
	}

	// A scene whose camera sees 64 units from top to bottom, around the origin, on a blue
	// background, with a red square 16 units wide in the middle.
	Ref<Scene> CreateCameraScene()
	{
		const Ref<Scene> scene = CreateRef<Scene>();
		CameraComponent& camera = scene->CreateEntity("Camera").AddComponent<CameraComponent>();
		camera.Camera.SetOrthographicSize(64.0f);
		camera.BackgroundColor = { 0.0f, 0.0f, 1.0f, 1.0f };

		const Entity square = scene->CreateEntity("Square");
		square.GetComponent<TransformComponent>().Scale = { 16.0f, 16.0f };
		square.AddComponent<SpriteRendererComponent>().Color = { 1.0f, 0.0f, 0.0f, 1.0f };
		return scene;
	}

}

TEST_CASE("Games play the start scene of the active project", "[game]")
{
	const Ref<Project> project = Project::Create(CreateCleanDirectory("Game-StartScene"), "Start Scene");
	REQUIRE(project);
	WriteProjectFile(*project, "Scripts/Game.py", Dedent(c_Script));
	WriteProjectFile(*project, "Scenes/Main.stscene", SerializeScriptedScene("Main", "Scripts/Game.py", "Recorder"));
	project->GetSpecification().StartScene = "Scenes/Main.stscene";
	project->GetSpecification().Physics.Gravity = { 0.0f, -2.0f };
	project->GetAssetSource()->Refresh();

	const ScopedActiveProject active(project);
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Game game;
	CHECK_FALSE(game.IsRunning());
	CHECK(game.GetScene() == nullptr);
	CHECK(Game::GetRunning() == nullptr);

	{
		const ScopedLogCapture log;
		REQUIRE(game.Start());
		CHECK(log.GetClientTexts(LogLevel::Info) == Lines{ "Main create" });
	}
	CHECK(game.IsRunning());
	CHECK(Game::GetRunning() == &game);
	CHECK_FALSE(game.HasEnded());
	REQUIRE(game.GetScene());
	CHECK(game.GetScene()->IsRunning());
	CHECK(GetSceneName(game) == "Main");

	// The scene runs with the physics settings of the project.
	REQUIRE(game.GetScene()->GetPhysicsWorld());
	CHECK(game.GetScene()->GetPhysicsWorld()->GetGravity() == glm::vec2(0.0f, -2.0f));

	CHECK(Update(game) == Lines{ "Main update" });
	CHECK(Update(game) == Lines{ "Main update" });

	const Ref<Scene> scene = game.GetScene();
	CHECK(Stop(game) == Lines{ "Main destroy" });
	CHECK_FALSE(game.IsRunning());
	CHECK_FALSE(scene->IsRunning());
	CHECK(game.GetScene() == nullptr);
	CHECK(Game::GetRunning() == nullptr);

	// Stopping a game that does not run does nothing.
	CHECK(Stop(game).empty());

	// A game starts again with a new copy of its scene, and stops when it goes.
	{
		const ScopedLogCapture log;
		{
			Game again;
			REQUIRE(again.Start());
			CHECK(again.GetScene() != scene);
			CHECK(Game::GetRunning() == &again);
		}
		CHECK(log.GetClientTexts(LogLevel::Info) == Lines{ "Main create", "Main destroy" });
		CHECK(Game::GetRunning() == nullptr);
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Games keep the physics settings that their project had when they started", "[game][scripting]")
{
	const Ref<Project> project = Project::Create(CreateCleanDirectory("Game-Physics"), "Physics");
	REQUIRE(project);
	WriteProjectFile(*project, "Scripts/Game.py", Dedent(c_Script));
	WriteProjectFile(*project, "Scenes/First.stscene", SerializeScriptedScene("First", "Scripts/Game.py", "Changer"));
	WriteProjectFile(*project, "Scenes/Second.stscene", SerializeScriptedScene("Second", "Scripts/Game.py", "Recorder"));
	project->GetSpecification().StartScene = "Scenes/First.stscene";
	project->GetSpecification().Physics.Gravity = { 0.0f, -2.0f };
	project->GetAssetSource()->Refresh();

	const ScopedActiveProject active(project);
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	// The settings change while the game plays, as the editor changes them, and the scene
	// that the game changes to runs with those it started with.
	Game game;
	REQUIRE(game.Start());
	project->GetSpecification().Physics.Gravity = { 0.0f, -5.0f };
	Update(game);
	CHECK(GetSceneName(game) == "Second");
	REQUIRE(game.GetScene()->GetPhysicsWorld());
	CHECK(game.GetScene()->GetPhysicsWorld()->GetGravity() == glm::vec2(0.0f, -2.0f));
	Stop(game);

	// The next start takes them on.
	REQUIRE(game.Start());
	REQUIRE(game.GetScene()->GetPhysicsWorld());
	CHECK(game.GetScene()->GetPhysicsWorld()->GetGravity() == glm::vec2(0.0f, -5.0f));
	Stop(game);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Games do not start without a scene they can play", "[game]")
{
	Game game;

	SECTION("without a project")
	{
		REQUIRE(Project::GetActive() == nullptr);

		const ScopedErrorCounter errors;
		CHECK_FALSE(game.Start());
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("with a project that names no start scene, or a scene that cannot be loaded")
	{
		const Ref<Project> project = Project::Create(CreateCleanDirectory("Game-NoStartScene"), "No Start Scene");
		REQUIRE(project);
		WriteProjectFile(*project, "Scenes/Broken.stscene", "{ \"Version\": 1, \"Entities\": ");
		project->GetAssetSource()->Refresh();
		const ScopedActiveProject active(project);

		const std::string startScene = GENERATE(as<std::string>(), "", "Scenes/Missing.stscene", "Scenes/Broken.stscene");
		INFO("The start scene is '" << startScene << "'");
		project->GetSpecification().StartScene = startScene;

		const ScopedErrorCounter errors;
		CHECK_FALSE(game.Start());
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("with a scene that cannot start")
	{
		Scene other;
		std::vector<Scope<PhysicsWorld2D>> worlds;
		for (uint32_t index = 0; index < PhysicsWorld2D::MaxWorlds; index++)
		{
			worlds.push_back(PhysicsWorld2D::Create(other));
			REQUIRE(worlds.back());
		}

		const Ref<Scene> scene = CreateRef<Scene>();
		const ScopedErrorCounter errors;
		CHECK_FALSE(game.Start(scene));
		CHECK(errors.GetErrorCount() == 1);
		CHECK_FALSE(scene->IsRunning());
	}

	CHECK_FALSE(game.IsRunning());
	CHECK(game.GetScene() == nullptr);
	CHECK(Game::GetRunning() == nullptr);
}

TEST_CASE("Games change their scene at the end of the update", "[game][scripting]")
{
	const ScopedAssetDirectory assets("Game-ChangeScene");
	WriteScenes(assets, "Changer");
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Game game;
	CHECK(Start(game) == Lines{ "First create" });
	const Ref<Scene> first = game.GetScene();

	// The first scene finishes its update, then stops, and the second one starts and has its
	// first update before the frame is drawn.
	CHECK(Update(game) == Lines{ "First update", "First loads True", "First destroy", "Second create", "Second update" });
	CHECK(GetSceneName(game) == "Second");
	CHECK(game.GetScene()->IsRunning());
	CHECK_FALSE(first->IsRunning());
	CHECK_FALSE(game.HasEnded());

	CHECK(Update(game) == Lines{ "Second update" });
	CHECK(Stop(game) == Lines{ "Second destroy" });
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Paused games stand still, and move on a step at a time", "[game][scripting]")
{
	const ScopedAssetDirectory assets("Game-Pause");
	WriteScenes(assets, "Changer");
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Game game;
	CHECK(Start(game) == Lines{ "First create" });
	CHECK_FALSE(game.IsPaused());

	game.SetPaused(true);
	CHECK(game.IsPaused());
	REQUIRE(game.GetScene()->GetAudio());
	CHECK(game.GetScene()->GetAudio()->IsHeld());
	CHECK(Update(game).empty());

	// A step is an update, scene changes included, and the game stays paused.
	{
		const ScopedLogCapture log;
		game.Step(c_Step);
		CHECK(log.GetClientTexts(LogLevel::Info) == Lines{ "First update", "First loads True", "First destroy", "Second create", "Second update" });
	}
	CHECK(game.IsPaused());
	CHECK(GetSceneName(game) == "Second");
	REQUIRE(game.GetScene()->GetAudio());
	CHECK(game.GetScene()->GetAudio()->IsHeld());
	CHECK(Update(game).empty());

	game.SetPaused(false);
	CHECK_FALSE(game.GetScene()->GetAudio()->IsHeld());
	CHECK(Update(game) == Lines{ "Second update" });
	CHECK(errors.GetErrorCount() == 0);

	SECTION("Only a paused game takes steps")
	{
		const ScopedErrorCounter misuse;
		CHECK_THROWS_AS(game.Step(c_Step), AssertionException);
		CHECK(misuse.GetErrorCount() == 1);
	}

	SECTION("A game starts again unpaused")
	{
		game.SetPaused(true);
		CHECK(Stop(game) == Lines{ "Second destroy" });
		CHECK_FALSE(game.IsPaused());
		CHECK(Start(game) == Lines{ "First create" });
		CHECK_FALSE(game.IsPaused());
	}

	SECTION("Only a game that runs is paused and stepped")
	{
		game.Stop();
		const ScopedErrorCounter misuse;
		CHECK_THROWS_AS(game.SetPaused(true), AssertionException);
		CHECK_THROWS_AS(game.Step(c_Step), AssertionException);
		CHECK(misuse.GetErrorCount() == 2);
	}
}

TEST_CASE("Held games stand still, paused or not, until they are let go", "[game][scripting]")
{
	const ScopedAssetDirectory assets("Game-Held");
	WriteScenes(assets, "Changer");
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Game game;
	CHECK(Start(game) == Lines{ "First create" });
	CHECK_FALSE(game.IsHeld());

	game.SetHeld(true);
	CHECK(game.IsHeld());
	CHECK_FALSE(game.IsPaused());
	REQUIRE(game.GetScene()->GetAudio());
	CHECK(game.GetScene()->GetAudio()->IsHeld());
	CHECK(Update(game).empty());

	// A paused game that is held takes no steps either, and its sounds stay held when only
	// one of the two ends.
	game.SetPaused(true);
	{
		const ScopedLogCapture log;
		game.Step(c_Step);
		CHECK(log.GetClientTexts(LogLevel::Info).empty());
	}
	game.SetPaused(false);
	CHECK(game.GetScene()->GetAudio()->IsHeld());
	game.SetPaused(true);
	game.SetHeld(false);
	CHECK(game.GetScene()->GetAudio()->IsHeld());
	game.SetPaused(false);
	CHECK_FALSE(game.GetScene()->GetAudio()->IsHeld());

	// Let go, the game moves on, and the scene that it changes to is held in its turn.
	CHECK(Update(game) == Lines{ "First update", "First loads True", "First destroy", "Second create", "Second update" });
	game.SetHeld(true);
	CHECK(game.GetScene()->GetAudio()->IsHeld());
	CHECK(Update(game).empty());
	game.SetHeld(false);
	CHECK_FALSE(game.GetScene()->GetAudio()->IsHeld());
	CHECK(Update(game) == Lines{ "Second update" });
	CHECK(errors.GetErrorCount() == 0);

	SECTION("A game starts again let go")
	{
		game.SetHeld(true);
		CHECK(Stop(game) == Lines{ "Second destroy" });
		CHECK_FALSE(game.IsHeld());
		CHECK(Start(game) == Lines{ "First create" });
		CHECK_FALSE(game.IsHeld());
		CHECK_FALSE(game.GetScene()->GetAudio()->IsHeld());
	}

	SECTION("Only a game that runs is held")
	{
		game.Stop();
		const ScopedErrorCounter misuse;
		CHECK_THROWS_AS(game.SetHeld(true), AssertionException);
		CHECK(misuse.GetErrorCount() == 1);
	}
}

TEST_CASE("Games change their scene once an update at most, and update every scene before it is drawn", "[game][scripting]")
{
	// Both scenes ask for the second one in every update.
	const ScopedAssetDirectory assets("Game-ChangeEveryUpdate");
	WriteScenes(assets, "Changer");
	assets.WriteFile("Scenes/Second.stscene", SerializeScriptedScene("Second", "Scripts/Game.py", "Changer"));
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Game game;
	CHECK(Start(game) == Lines{ "First create" });
	CHECK(Update(game) == Lines{ "First update", "First loads True", "First destroy", "Second create", "Second update", "Second loads True" });

	// What the new scene asked for in its first update happens at the end of the next one.
	const Ref<Scene> second = game.GetScene();
	CHECK(Update(game) == Lines{ "Second update", "Second loads True", "Second destroy", "Second create", "Second update", "Second loads True" });
	CHECK(game.GetScene() != second);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Games change to the scene they were asked for last", "[game]")
{
	const ScopedAssetDirectory assets("Game-LastScene");
	WriteScenes(assets, "Recorder");
	const ScopedScriptEngine engine;

	Game game;
	CHECK(Start(game) == Lines{ "First create" });

	// The scene changes at the end of the next update, to the scene that was asked for last.
	CHECK(game.LoadScene("Scenes/Second.stscene"));
	CHECK(game.LoadScene("Scenes/Third.stscene"));
	CHECK(GetSceneName(game) == "First");
	CHECK(Update(game) == Lines{ "First update", "First destroy", "Third create", "Third update" });
	CHECK(GetSceneName(game) == "Third");

	// A scene that cannot be loaded changes nothing, not even an earlier request.
	{
		const ScopedErrorCounter errors;
		CHECK_FALSE(game.LoadScene("Scenes/Missing.stscene"));
		CHECK(errors.GetErrorCount() == 1);
	}
	CHECK(Update(game) == Lines{ "Third update" });

	CHECK(game.LoadScene("Scenes/Second.stscene"));
	{
		const ScopedErrorCounter errors;
		CHECK_FALSE(game.LoadScene("Scenes/Missing.stscene"));
		CHECK(errors.GetErrorCount() == 1);
	}
	CHECK(Update(game) == Lines{ "Third update", "Third destroy", "Second create", "Second update" });

	const ScopedErrorCounter errors;
	CHECK(Stop(game) == Lines{ "Second destroy" });
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("What scripts ask for while the scene changes happens at the end of the next update", "[game][scripting]")
{
	const ScopedAssetDirectory assets("Game-ChangeAgain");
	WriteScenes(assets, "ChangerThatChangesAgain");
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Game game;
	CHECK(Start(game) == Lines{ "First create" });
	CHECK(Update(game) == Lines{ "First update", "First loads True", "First destroy", "Second create", "Second update" });
	CHECK(Update(game) == Lines{ "Second update", "Second destroy", "Third create", "Third update" });
	CHECK(Update(game) == Lines{ "Third update" });
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Games end when they quit", "[game][scripting]")
{
	const ScopedAssetDirectory assets("Game-Quit");
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	SECTION("with the change of scene they had asked for left undone")
	{
		WriteScenes(assets, "Quitter");

		Game game;
		CHECK(Start(game) == Lines{ "First create" });
		CHECK(Update(game) == Lines{ "First update" });
		CHECK(game.HasEnded());
		CHECK(game.GetExitCode() == 5);

		// The game runs on, without updates, until it is stopped.
		CHECK(game.IsRunning());
		CHECK(GetSceneName(game) == "First");
		CHECK(game.GetScene()->IsRunning());
		CHECK(Update(game).empty());
		CHECK(Stop(game) == Lines{ "First destroy" });
	}

	SECTION("and change their scene no more")
	{
		WriteScenes(assets, "QuitterThenChanger");

		Game game;
		CHECK(Start(game) == Lines{ "First create" });
		CHECK(Update(game) == Lines{ "First update", "First loads True" });
		CHECK(game.HasEnded());
		CHECK(game.GetExitCode() == 0);
		CHECK(GetSceneName(game) == "First");

		CHECK(game.LoadScene("Scenes/Third.stscene"));
		CHECK(Update(game).empty());
		CHECK(GetSceneName(game) == "First");
	}

	SECTION("with the exit code they were given last")
	{
		WriteScenes(assets, "Recorder");

		Game game;
		CHECK(Start(game) == Lines{ "First create" });
		game.Quit(2);
		game.Quit(3);
		CHECK(game.HasEnded());
		CHECK(game.GetExitCode() == 3);
	}

	SECTION("while their scene changes, with the scene they had")
	{
		WriteScenes(assets, "ChangerThatQuits");

		Game game;
		CHECK(Start(game) == Lines{ "First create" });
		const Ref<Scene> first = game.GetScene();
		CHECK(Update(game) == Lines{ "First update", "First loads True", "First destroy" });
		CHECK(game.HasEnded());
		CHECK(game.GetExitCode() == 4);
		CHECK(game.GetScene() == first);
		CHECK_FALSE(first->IsRunning());

		// The scene has stopped already.
		CHECK(Stop(game).empty());
		CHECK_FALSE(game.IsRunning());
	}

	CHECK(errors.GetErrorCount() == 0);
	CHECK(Game::GetRunning() == nullptr);
}

TEST_CASE("Players are told the errors that kept a game from starting", "[game]")
{
	const ScopedErrorCounter errors;
	const std::filesystem::path log = FileSystem::ToPath("Logs/Ünïcode.log");

	SECTION("with nothing but where the log is when nothing was logged")
	{
		const uint64_t before = Log::GetMessageCount();
		ST_CORE_WARN("A warning is no reason.");
		CHECK(Game::GetStartFailureMessage("Rocks & Co", before, log) == "Rocks & Co cannot start.\n\nThe log says more: " + FileSystem::ToString(log));
		CHECK(Game::GetStartFailureMessage("Rocks & Co", before, {}) == "Rocks & Co cannot start.");
	}

	SECTION("with the errors and critical messages logged since")
	{
		ST_CORE_ERROR("An error from before.");
		const uint64_t before = Log::GetMessageCount();
		ST_CORE_ERROR("The start scene is missing.");
		ST_CORE_INFO("Information is no reason.");
		ST_CRITICAL("No window.");
		CHECK(Game::GetStartFailureMessage("Game", before, log) == "Game cannot start.\n\nThe start scene is missing.\nNo window.\n\nThe log says more: " + FileSystem::ToString(log));
		CHECK(errors.GetErrorCount() == 3);
	}

	SECTION("with the first of many errors, and how many more there were")
	{
		const uint64_t before = Log::GetMessageCount();
		for (int i = 1; i <= 5; i++)
			ST_CORE_ERROR("Error {0}.", i);
		static_assert(Game::MaxReportedStartErrors == 3);
		CHECK(Game::GetStartFailureMessage("Game", before, {}) == "Game cannot start.\n\nError 1.\nError 2.\nError 3.\n...and 2 more.");
		CHECK(errors.GetErrorCount() == 5);
	}
}

TEST_CASE("Games start with the normal cursor, and keep the one they ask for until they stop", "[game]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Game game;
	CHECK(game.GetCursorMode() == CursorMode::Normal);
	REQUIRE(game.Start(CreateRef<Scene>()));
	CHECK(game.GetCursorMode() == CursorMode::Normal);
	game.SetCursorMode(CursorMode::Locked);
	CHECK(game.GetCursorMode() == CursorMode::Locked);
	game.OnUpdate(Timestep(1.0f / 64.0f));
	CHECK(game.GetCursorMode() == CursorMode::Locked);
	game.SetCursorMode(CursorMode::Hidden);
	CHECK(game.GetCursorMode() == CursorMode::Hidden);
	game.Stop();

	// A game that starts again starts with the normal cursor.
	REQUIRE(game.Start(CreateRef<Scene>()));
	CHECK(game.GetCursorMode() == CursorMode::Normal);
	game.Stop();
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Games fill the screen as their project says when they start, and as they ask afterwards", "[game]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	// Without a project, a game plays in a window.
	Game game;
	CHECK_FALSE(game.IsFullscreen());
	REQUIRE(game.Start(CreateRef<Scene>()));
	CHECK_FALSE(game.IsFullscreen());
	game.SetFullscreen(true);
	CHECK(game.IsFullscreen());
	game.OnUpdate(Timestep(1.0f / 64.0f));
	CHECK(game.IsFullscreen());
	game.Stop();

	// A game that starts again goes by its project, as its window does when it opens.
	const Ref<Project> project = Project::Create(CreateCleanDirectory("Game-Fullscreen"), "Fullscreen");
	REQUIRE(project);
	project->GetSpecification().Fullscreen = true;
	{
		const ScopedActiveProject active(project);
		REQUIRE(game.Start(CreateRef<Scene>()));
		CHECK(game.IsFullscreen());
		game.SetFullscreen(false);
		CHECK_FALSE(game.IsFullscreen());
		game.Stop();
	}
	REQUIRE(game.Start(CreateRef<Scene>()));
	CHECK_FALSE(game.IsFullscreen());
	game.Stop();
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Games find the scenes and scripts that other programs wrote when a scene starts", "[game][scripting]")
{
	const ScopedAssetDirectory assets("Game-NewFiles");
	assets.WriteFile("Scenes/Early.stscene", SerializeScriptedScene("Early", "Scripts/Late.py", "Late"));
	const Ref<Scene> early = SceneSerializer::Load("Scenes/Early.stscene");
	REQUIRE(early);
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	// Another program writes files into the asset directory, which the source does not know.
	const auto writeUnseen = [&](const std::string& path, std::string_view text)
	{
		REQUIRE(FileSystem::WriteFileText(assets.GetDirectory() / FileSystem::ToPath(path), text));
		REQUIRE_FALSE(AssetManager::GetSource()->Exists(path));
	};
	writeUnseen("Scripts/Late.py", Dedent(R"(
		import strata
		from strata import Script

		class Late(Script):
			def on_create(self):
				print(f"{self.entity.name} create")

			def on_update(self, timestep):
				if self.entity.name == "Early":
					print(f"{self.entity.name} loads {strata.load_scene('Scenes/Later.stscene')}")
	)"));

	// The scene was loaded before the script came, and the game finds the script.
	Game game;
	CHECK(Lines{ "Early create" } == [&]
	{
		const ScopedLogCapture log;
		REQUIRE(game.Start(early));
		return log.GetClientTexts(LogLevel::Info);
	}());

	// A scene that comes while the game plays is found when the game is asked for it.
	writeUnseen("Scenes/Later.stscene", SerializeScriptedScene("Later", "Scripts/Late.py", "Late"));
	CHECK(Update(game) == Lines{ "Early loads True", "Later create" });
	CHECK(GetSceneName(game) == "Later");
	game.Stop();
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scenes that games are asked for as they stop are not started", "[game][scripting]")
{
	const ScopedAssetDirectory assets("Game-LeaveScene");
	WriteScenes(assets, "Leaver");
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Game game;
	CHECK(Start(game) == Lines{ "First create" });
	CHECK(Stop(game) == Lines{ "First destroy", "First loads True" });
	CHECK_FALSE(game.IsRunning());

	// The request is gone with the game that it was made to.
	CHECK(Start(game) == Lines{ "First create" });
	CHECK(Update(game) == Lines{ "First update" });
	CHECK(GetSceneName(game) == "First");
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Only one game runs at a time", "[game]")
{
	Game game;

	// What only a game that runs can do.
	CHECK_THROWS_AS(game.OnUpdate(c_Step), AssertionException);
	CHECK_THROWS_AS(game.LoadScene("Scenes/Main.stscene"), AssertionException);
	CHECK_THROWS_AS(game.Quit(), AssertionException);
	CHECK_THROWS_AS(game.Render(nullptr), AssertionException);

	// A game starts with a scene that does not run yet.
	CHECK_THROWS_AS(game.Start(nullptr), AssertionException);
	const Ref<Scene> running = CreateRef<Scene>();
	REQUIRE(running->OnRuntimeStart());
	CHECK_THROWS_AS(game.Start(running), AssertionException);
	CHECK_FALSE(game.IsRunning());

	REQUIRE(game.Start(CreateRef<Scene>()));
	CHECK_THROWS_AS(game.Start(CreateRef<Scene>()), AssertionException);
	CHECK_THROWS_AS(game.Start(), AssertionException);

	Game other;
	CHECK_THROWS_AS(other.Start(CreateRef<Scene>()), AssertionException);
	CHECK_THROWS_AS(other.Start(), AssertionException);
	CHECK_FALSE(other.IsRunning());
	CHECK(Game::GetRunning() == &game);

	game.Stop();
	REQUIRE(other.Start(CreateRef<Scene>()));
	CHECK(Game::GetRunning() == &other);
}

TEST_CASE("Games are drawn as the primary camera of their scene sees them", "[game][renderer]")
{
	GraphicsFixture fixture;
	TestCanvas canvas;
	canvas.Clear({ 1.0f, 1.0f, 1.0f, 1.0f });

	Game game;

	SECTION("with a camera")
	{
		REQUIRE(game.Start(CreateCameraScene()));
		REQUIRE(game.Render(canvas.GetFramebuffer()));

		const Image image = canvas.Capture("Game-Camera");
		CHECK_PIXEL(image, 0.0f, 0.0f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 7.5f, -7.5f, 255, 0, 0, 255);
		CHECK_PIXEL(image, 8.5f, 0.0f, 0, 0, 255, 255);
		CHECK_PIXEL(image, -31.5f, 31.5f, 0, 0, 255, 255);
	}

	SECTION("in black without one")
	{
		const Ref<Scene> scene = CreateCameraScene();
		scene->FindEntityByName("Camera").RemoveComponent<CameraComponent>();
		REQUIRE(game.Start(scene));
		REQUIRE(game.Render(canvas.GetFramebuffer()));

		const Image image = canvas.Capture("Game-NoCamera");
		CHECK_PIXEL(image, 0.0f, 0.0f, 0, 0, 0, 255);
		CHECK_PIXEL(image, -31.5f, 31.5f, 0, 0, 0, 255);
		CHECK_PIXEL(image, 31.5f, -31.5f, 0, 0, 0, 255);
	}

	SECTION("but not without something to draw into")
	{
		REQUIRE(game.Start(CreateRef<Scene>()));
		fixture.ExpectErrors(1);
		CHECK_FALSE(game.Render(nullptr));
	}
}

TEST_CASE("Games keep the files of their players in a directory named after them", "[game]")
{
	const std::filesystem::path userData = FileSystem::GetUserDataDirectory();
	REQUIRE_FALSE(userData.empty());

	CHECK(Game::GetDataDirectory("Space Game") == userData / FileSystem::ToPath("Space Game"));
	CHECK(Game::GetDataDirectory("Café's Quest") == userData / FileSystem::ToPath("Café's Quest"));

	// Names that cannot be those of directories have none.
	for (const std::string_view name : { "", "Saves/Game", "..", "NUL", "Game.", "Game?" })
	{
		INFO("The name is '" << name << "'");
		CHECK(Game::GetDataDirectory(name).empty());
	}
}
