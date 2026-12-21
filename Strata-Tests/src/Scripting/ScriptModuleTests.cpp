#include "ScriptTestUtils.h"
#include "Game/GameTestUtils.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetPack.h>
#include <Strata/Asset/AssetSource.h>
#include <Strata/Core/EmbeddedResources.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Game/Game.h>
#include <Strata/Project/Project.h>
#include <Strata/Utils/Json.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>
#include <Strata/Scripting/SceneScripts.h>
#include <Strata/Scripting/ScriptEngine.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Lines = std::vector<std::string>;

}

TEST_CASE("Scripts write into the log at every level", "[scripting][module]")
{
	const ScopedScriptEngine engine;
	const ScopedLogCapture log;

	CHECK(RunPython(R"py(
		from strata import Log
		from strata_tests import check_raises
		import strata

		Log.trace("a trace")
		Log.info("an info ✓")
		Log.warn("a warning")
		Log.error("an error")
		Log.critical("a critical message")
		Log.info(42)
		Log.info("two\nlines")

		check_raises(ValueError, "5 is no log level", strata._log, 5, "nothing")
		check_raises(TypeError, None, Log)
	)py"));

	std::vector<std::pair<LogLevel, std::string>> messages;
	for (const LogMessage& message : log.GetClientMessages())
		messages.emplace_back(message.Level, message.Message);

	const std::vector<std::pair<LogLevel, std::string>> expected = {
		{ LogLevel::Trace, "a trace" },
		{ LogLevel::Info, "an info ✓" },
		{ LogLevel::Warn, "a warning" },
		{ LogLevel::Error, "an error" },
		{ LogLevel::Critical, "a critical message" },
		{ LogLevel::Info, "42" },
		{ LogLevel::Info, "two\nlines" }
	};
	CHECK(messages == expected);
}

TEST_CASE("Exported games leave out what scripts log as traces", "[scripting][module]")
{
	// Exported games log from info up (see LogSpecification); the test runner logs everything.
	const ScopedScriptEngine engine;
	const ScopedLogCapture log;

	Log::SetLevel(LogLevel::Info);
	const PythonResult result = RunPython(R"py(
		from strata import Log

		Log.trace("left out")
		Log.info("kept")
	)py");
	Log::SetLevel(LogLevel::Trace);

	CHECK(result);
	CHECK(log.GetClientTexts(LogLevel::Trace).empty());
	CHECK(log.GetClientTexts(LogLevel::Info) == Lines{ "kept" });
}

TEST_CASE("Scripts end the game they are part of", "[scripting][module]")
{
	const ScopedScriptEngine engine;

	SECTION("with the exit code they give last")
	{
		Game game;
		REQUIRE(game.Start(CreateRef<Scene>()));
		CHECK(RunPython("import strata\nstrata.quit(3)\nstrata.quit(255)"));
		CHECK(game.HasEnded());
		CHECK(game.GetExitCode() == 255);
	}

	SECTION("with success")
	{
		Game game;
		REQUIRE(game.Start(CreateRef<Scene>()));
		CHECK(RunPython("import strata\nstrata.quit()"));
		CHECK(game.HasEnded());
		CHECK(game.GetExitCode() == 0);
	}

	SECTION("but not without a game")
	{
		CHECK(RunPython(R"py(
			import strata
			from strata_tests import check_raises

			check_raises(RuntimeError, "there is no game to quit", strata.quit)
		)py"));
	}

	SECTION("with whole numbers from 0 to 255 alone")
	{
		Game game;
		REQUIRE(game.Start(CreateRef<Scene>()));
		CHECK(RunPython(R"py(
			import strata
			from strata_tests import check_raises

			check_raises(TypeError, None, strata.quit, "now")
			check_raises(TypeError, None, strata.quit, 1.5)
			check_raises(ValueError, "exit_code has to be from 0 to 255, not 256", strata.quit, 256)
			check_raises(ValueError, "exit_code has to be from 0 to 255, not -1", strata.quit, -1)
		)py"));
		CHECK_FALSE(game.HasEnded());
	}
}

TEST_CASE("Scripts have the game hide and lock the cursor", "[scripting][module][game]")
{
	const ScopedScriptEngine engine;

	SECTION("as long as the game runs")
	{
		Game game;
		REQUIRE(game.Start(CreateRef<Scene>()));
		CHECK(RunPython(R"py(
			import strata
			from strata import CursorMode

			assert strata.cursor_mode() is CursorMode.NORMAL
			strata.set_cursor_mode(CursorMode.LOCKED)
			assert strata.cursor_mode() is CursorMode.LOCKED
		)py"));
		CHECK(game.GetCursorMode() == CursorMode::Locked);
		CHECK(RunPython("import strata\nstrata.set_cursor_mode(strata.CursorMode.HIDDEN)"));
		CHECK(game.GetCursorMode() == CursorMode::Hidden);
	}

	SECTION("with the modes of CursorMode alone")
	{
		Game game;
		REQUIRE(game.Start(CreateRef<Scene>()));
		CHECK(RunPython(R"py(
			import strata
			from strata_tests import check_raises

			check_raises(TypeError, None, strata.set_cursor_mode, 2)
			check_raises(TypeError, None, strata.set_cursor_mode, "LOCKED")
			check_raises(TypeError, None, strata.set_cursor_mode, None)
		)py"));
		CHECK(game.GetCursorMode() == CursorMode::Normal);
	}

	SECTION("but not without a game")
	{
		CHECK(RunPython(R"py(
			import strata
			from strata_tests import check_raises

			check_raises(RuntimeError, "there is no game to set the cursor of", strata.set_cursor_mode, strata.CursorMode.HIDDEN)
			check_raises(RuntimeError, "there is no game to have a cursor", strata.cursor_mode)
		)py"));
	}
}

TEST_CASE("Scripts have the game fill the screen", "[scripting][module][game]")
{
	const ScopedScriptEngine engine;

	SECTION("as long as the game runs")
	{
		Game game;
		REQUIRE(game.Start(CreateRef<Scene>()));
		CHECK(RunPython(R"py(
			import strata

			assert strata.is_fullscreen() is False
			strata.set_fullscreen(True)
			assert strata.is_fullscreen() is True
		)py"));
		CHECK(game.IsFullscreen());
		CHECK(RunPython("import strata\nstrata.set_fullscreen(on=False)"));
		CHECK_FALSE(game.IsFullscreen());
	}

	SECTION("with True and False alone")
	{
		Game game;
		REQUIRE(game.Start(CreateRef<Scene>()));
		CHECK(RunPython(R"py(
			import strata
			from strata_tests import check_raises

			check_raises(TypeError, None, strata.set_fullscreen, 1)
			check_raises(TypeError, None, strata.set_fullscreen, None)
			check_raises(TypeError, None, strata.set_fullscreen, "yes")
		)py"));
		CHECK_FALSE(game.IsFullscreen());
	}

	SECTION("but not without a game")
	{
		CHECK(RunPython(R"py(
			import strata
			from strata_tests import check_raises

			check_raises(RuntimeError, "there is no game to fill the screen with", strata.set_fullscreen, True)
			check_raises(RuntimeError, "there is no game to fill the screen with", strata.is_fullscreen)
		)py"));
	}
}

TEST_CASE("Scripts keep the files of their players in the data directory of the game", "[scripting][module][game]")
{
	const ScopedScriptEngine engine;
	REQUIRE_FALSE(FileSystem::GetUserDataDirectory().empty());

	SECTION("named after the project")
	{
		const Ref<Project> project = Project::Create(CreateCleanDirectory("ScriptModule-DataDirectory"), "Saving Game");
		REQUIRE(project);
		const ScopedActiveProject active(project);
		Game game;
		REQUIRE(game.Start(CreateRef<Scene>()));

		// The directory is only named, not made: a test does not write into the data of its user.
		const std::filesystem::path expected = Game::GetDataDirectory("Saving Game");
		REQUIRE_FALSE(expected.empty());
		const bool existed = FileSystem::Exists(expected);
		// A string of JSON is one of Python as well.
		const std::string literal = Json(FileSystem::ToString(expected)).dump();
		CHECK(RunPython("import strata\nassert strata.data_directory() == " + literal + ", strata.data_directory()"));
		CHECK(FileSystem::Exists(expected) == existed);
	}

	SECTION("and have none without a project")
	{
		Game game;
		REQUIRE(game.Start(CreateRef<Scene>()));
		CHECK(RunPython("import strata\nassert strata.data_directory() is None"));
	}

	SECTION("but not without a game")
	{
		CHECK(RunPython(R"py(
			import strata
			from strata_tests import check_raises

			check_raises(RuntimeError, "there is no game to keep files for", strata.data_directory)
		)py"));
	}
}

TEST_CASE("Scripts keep values from one scene to the next in the data of the game", "[scripting][module][game]")
{
	const ScopedAssetDirectory assets("ScriptModule-GameData");
	WriteScript(assets, "Scripts/Keep.py", R"py(
		import strata
		from strata import Script

		class Keep(Script):
			def on_create(self):
				data = strata.game_data()
				assert data is strata.game_data()
				data["visits"] = data.get("visits", 0) + 1
				print(f"visits {data['visits']}")
	)py");
	assets.WriteFile("Scenes/Keep.stscene", SerializeScriptedScene("Keeper", "Scripts/Keep.py", "Keep"));
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	const auto play = [](const std::function<void()>& action)
	{
		const ScopedLogCapture log;
		action();
		return log.GetClientTexts(LogLevel::Info);
	};

	// The modules of the game are imported anew for the next scene, and the data stays.
	Game game;
	CHECK(play([&] { REQUIRE(game.Start(SceneSerializer::Load("Scenes/Keep.stscene"))); }) == std::vector<std::string>{ "visits 1" });
	REQUIRE(game.LoadScene("Scenes/Keep.stscene"));
	CHECK(play([&] { game.OnUpdate(Timestep(1.0f / 64.0f)); }) == std::vector<std::string>{ "visits 2" });
	game.Stop();

	// A game that starts again starts with none.
	CHECK(play([&] { REQUIRE(game.Start(SceneSerializer::Load("Scenes/Keep.stscene"))); }) == std::vector<std::string>{ "visits 1" });
	game.Stop();

	CHECK(RunPython(R"py(
		import strata
		from strata_tests import check_raises

		check_raises(RuntimeError, "there is no game to keep data for", strata.game_data)
	)py"));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts change the scene of the game they are part of", "[scripting][module]")
{
	const ScopedAssetDirectory assets("ScriptModule-LoadScene");
	Scene next;
	next.CreateEntity("Next");
	assets.WriteFile("Scenes/Next.stscene", SceneSerializer::Serialize(next));
	const ScopedScriptEngine engine;

	SECTION("to scenes that can be loaded, named by asset paths")
	{
		Game game;
		REQUIRE(game.Start(CreateRef<Scene>()));
		const ScopedErrorCounter errors;
		CHECK(RunPython(R"py(
			import strata

			assert strata.load_scene("scenes/./NEXT.stscene") is True
		)py"));
		CHECK(errors.GetErrorCount() == 0);

		game.OnUpdate(1.0f / 64.0f);
		REQUIRE(game.GetScene());
		CHECK(game.GetScene()->FindEntityByName("Next"));
	}

	SECTION("but not to scenes that cannot be loaded")
	{
		Game game;
		REQUIRE(game.Start(CreateRef<Scene>()));
		const Ref<Scene> scene = game.GetScene();
		const ScopedErrorCounter errors;
		CHECK(RunPython(R"py(
			import strata

			assert strata.load_scene("Scenes/Missing.stscene") is False
		)py"));
		CHECK(errors.GetErrorCount() == 1);

		game.OnUpdate(1.0f / 64.0f);
		CHECK(game.GetScene() == scene);
	}

	SECTION("nor to what are not asset paths")
	{
		Game game;
		REQUIRE(game.Start(CreateRef<Scene>()));
		CHECK(RunPython(R"py(
			import strata
			from strata_tests import check_raises

			check_raises(ValueError, "'../Next.stscene' is not an asset path", strata.load_scene, "../Next.stscene")
			check_raises(ValueError, "'' is not an asset path", strata.load_scene, "")
			check_raises(TypeError, None, strata.load_scene, 3)
		)py"));
	}

	SECTION("but not without a game")
	{
		CHECK(RunPython(R"py(
			import strata
			from strata_tests import check_raises

			check_raises(RuntimeError, "there is no game to load a scene into", strata.load_scene, "Scenes/Next.stscene")
		)py"));
	}
}

TEST_CASE("Scripts read the files of the assets", "[scripting][module]")
{
	const ScopedAssetDirectory assets("ScriptModule-ReadAssets");
	assets.WriteFile("Data/Items.json", "{ \"sword\": { \"damage\": 7 } }");
	assets.WriteFile("Data/Empty.txt", "");
	assets.WriteFile("Data/Marked.txt", "\xEF\xBB\xBF" "caf\xC3\xA9\r\nline");
	assets.WriteFile("Data/Zero.txt", std::string_view("a\0b", 3));
	const uint8_t binary[] = { 0x89, 'P', 'N', 'G', 0x00, 0xFF, 0x00, 0x0A };
	assets.WriteFile("Data/Binary.bin", std::span<const uint8_t>(binary));
	std::vector<uint8_t> large(4 * 1024 * 1024 + 3);
	for (size_t i = 0; i < large.size(); i++)
		large[i] = (uint8_t)(i % 251);
	assets.WriteFile("Data/Large.bin", large);
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	CHECK(RunPython(R"py(
		import json
		import strata

		assert json.loads(strata.read_asset_text("Data/Items.json")) == {"sword": {"damage": 7}}
		assert strata.read_asset_text("data\\./ITEMS.json") == strata.read_asset_text("Data/Items.json")

		# The byte order mark is no part of the text, and line breaks stay as they are.
		assert strata.read_asset_text("Data/Marked.txt") == "café\r\nline"
		assert strata.read_asset_bytes("Data/Marked.txt") == b"\xef\xbb\xbfcaf\xc3\xa9\r\nline"
		assert strata.read_asset_text("Data/Zero.txt") == "a\0b"

		data = strata.read_asset_bytes("Data/Binary.bin")
		assert type(data) is bytes and data == b"\x89PNG\x00\xff\x00\n"
		assert strata.read_asset_text("Data/Empty.txt") == "" and strata.read_asset_bytes("Data/Empty.txt") == b""

		size = 4 * 1024 * 1024 + 3
		assert strata.read_asset_bytes("Data/Large.bin") == bytes(range(251)) * (size // 251) + bytes(range(size % 251))

		assert strata.asset_exists("Data/Items.json") is True
		assert strata.asset_exists("DATA\\items.JSON") is True
		assert strata.asset_exists("Data/Missing.json") is False
		assert strata.asset_exists("Data") is False
	)py"));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts read the files of the assets as they are now", "[scripting][module]")
{
	const ScopedAssetDirectory assets("ScriptModule-ReadAssetsNow");
	assets.WriteFile("Data/Settings.json", "{ \"speed\": 1 }");
	const std::filesystem::path data = assets.GetDirectory() / "Data";
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	CHECK(RunPython(R"py(
		import json
		import strata

		assert json.loads(strata.read_asset_text("Data/Settings.json")) == {"speed": 1}
		assert strata.asset_exists("Data/Later.json") is False
	)py"));

	// Written as another program writes them, without a word to the asset source.
	REQUIRE(FileSystem::WriteFileText(data / "Settings.json", "{ \"speed\": 2 }"));
	REQUIRE(FileSystem::WriteFileText(data / "Later.json", "[1, 2]"));
	CHECK(RunPython(R"py(
		import json
		import strata

		assert json.loads(strata.read_asset_text("Data/Settings.json")) == {"speed": 2}
		assert strata.asset_exists("data/later.json") is True
		assert json.loads(strata.read_asset_text("Data/Later.json")) == [1, 2]
		assert strata.read_asset_bytes("Data/Later.json") == b"[1, 2]"
	)py"));

	REQUIRE(FileSystem::WriteFileText(data / "Settings.json", "{ \"speed\": 3 }"));
	REQUIRE(FileSystem::Remove(data / "Later.json"));
	CHECK(RunPython(R"py(
		import json
		import strata
		from strata_tests import check_raises

		assert json.loads(strata.read_asset_text("Data/Settings.json")) == {"speed": 3}
		assert strata.asset_exists("Data/Later.json") is False
		check_raises(FileNotFoundError, "the asset 'Data/Later.json' does not exist", strata.read_asset_text, "Data/Later.json")
		check_raises(FileNotFoundError, "the asset 'Data/Later.json' does not exist", strata.read_asset_bytes, "Data/Later.json")
	)py"));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts read the files of an asset pack", "[scripting][module]")
{
	const ScopedAssetDirectory assets("ScriptModule-ReadAssetsPack");
	const std::string_view settings = "{ \"speed\": 4 }";
	const uint8_t binary[] = { 0x00, 0x01, 0x00, 0xFE };
	AssetPackWriter writer;
	REQUIRE(writer.AddData("Data/Settings.json", std::span<const uint8_t>((const uint8_t*)settings.data(), settings.size())));
	REQUIRE(writer.AddData("Data/Binary.bin", binary));
	REQUIRE(writer.AddData("Data/Empty.txt", {}));
	const std::filesystem::path packFile = CreateCleanDirectory("ScriptModule-ReadAssetsPack-Output") / "Game.stpack";
	REQUIRE(writer.Write(packFile));

	const Ref<AssetSource> pack = AssetSource::OpenPack(packFile);
	REQUIRE(pack);
	AssetManager::SetSource(pack);
	const ScopedScriptEngine engine;

	SECTION("as they are")
	{
		const ScopedErrorCounter errors;
		CHECK(RunPython(R"py(
			import json
			import strata
			from strata_tests import check_raises

			assert json.loads(strata.read_asset_text("data/SETTINGS.json")) == {"speed": 4}
			assert strata.read_asset_bytes("Data/Binary.bin") == b"\x00\x01\x00\xfe"
			assert strata.read_asset_text("Data/Empty.txt") == ""
			assert strata.asset_exists("Data\\Settings.json") is True
			assert strata.asset_exists("Data") is False

			check_raises(FileNotFoundError, "the asset 'Data/Missing.json' does not exist", strata.read_asset_text, "Data/Missing.json")
			assert strata.asset_exists("Data/Missing.json") is False
		)py"));
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("but not when the pack is damaged")
	{
		// The contents of the first file start right after the header of 40 bytes.
		std::optional<Buffer> bytes = FileSystem::ReadFileBinary(packFile);
		REQUIRE(bytes.has_value());
		bytes->Data()[40] ^= 0x80;
		const std::filesystem::path damagedFile = packFile.parent_path() / "Damaged.stpack";
		REQUIRE(FileSystem::WriteFileBinary(damagedFile, bytes->AsSpan()));
		const Ref<AssetSource> damaged = AssetSource::OpenPack(damagedFile);
		REQUIRE(damaged);
		AssetManager::SetSource(damaged);

		const ScopedErrorCounter errors;
		CHECK(RunPython(R"py(
			import strata
			from strata_tests import check_raises

			assert strata.asset_exists("Data/Settings.json") is True
			check_raises(OSError, "the asset 'Data/Settings.json' cannot be read", strata.read_asset_text, "Data/Settings.json")
			check_raises(OSError, "the asset 'Data/Settings.json' cannot be read", strata.read_asset_bytes, "Data/Settings.json")
		)py"));
		CHECK(errors.GetErrorCount() == 2);
	}
}

TEST_CASE("Scripts are told why the files of the assets cannot be read", "[scripting][module]")
{
	const ScopedAssetDirectory assets("ScriptModule-ReadAssetsFailures");
	assets.WriteFile("Data/Latin1.txt", "caf\xE9");
	assets.WriteFile("Data/Items.json", "{}");
	const ScopedScriptEngine engine;

	SECTION("what is not an asset path, nor the path of a file")
	{
		const ScopedErrorCounter errors;
		CHECK(RunPython(R"py(
			import strata
			from strata_tests import check_raises

			for function in (strata.read_asset_text, strata.read_asset_bytes, strata.asset_exists):
				check_raises(TypeError, None, function, 3)
				check_raises(TypeError, None, function, None)
				check_raises(ValueError, "'../Data/Items.json' is not an asset path", function, "../Data/Items.json")
				check_raises(ValueError, "'' is not an asset path", function, "")
				check_raises(ValueError, "'Data/a:b.json' is not an asset path", function, "Data/a:b.json")

			for function in (strata.read_asset_text, strata.read_asset_bytes):
				check_raises(FileNotFoundError, "the asset 'Data/Missing.json' does not exist", function, "Data/Missing.json")
				check_raises(FileNotFoundError, "the asset 'Data' does not exist", function, "Data")
		)py"));
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("text that is not UTF-8")
	{
		const ScopedErrorCounter errors;
		CHECK(RunPython(R"py(
			import strata
			from strata_tests import check_raises

			error = check_raises(ValueError, "the asset 'Data/Latin1.txt' is not UTF-8 text", strata.read_asset_text, "Data/Latin1.txt")
			assert isinstance(error.__cause__, UnicodeDecodeError) and error.__cause__.start == 3
			assert strata.read_asset_bytes("Data/Latin1.txt") == b"caf\xe9"
		)py"));
		CHECK(errors.GetErrorCount() == 0);
	}

#ifdef ST_PLATFORM_WINDOWS
	// Only Windows lets a program keep others from reading a file.
	SECTION("a file that cannot be read")
	{
		const HeldFile held(assets.GetDirectory() / "Data" / "Items.json", HeldFile::Sharing::Nothing);
		const ScopedErrorCounter errors;
		CHECK(RunPython(R"py(
			import strata
			from strata_tests import check_raises

			assert strata.asset_exists("Data/Items.json") is True
			check_raises(OSError, "the asset 'Data/Items.json' cannot be read", strata.read_asset_text, "Data/Items.json")
			check_raises(OSError, "the asset 'Data/Items.json' cannot be read", strata.read_asset_bytes, "Data/Items.json")
		)py"));
		CHECK(errors.GetErrorCount() == 2);
	}
#endif

	SECTION("no assets at all")
	{
		AssetManager::SetSource(nullptr);
		CHECK(RunPython(R"py(
			import strata
			from strata_tests import check_raises

			check_raises(FileNotFoundError, "the asset 'Data/Items.json' does not exist", strata.read_asset_text, "Data/Items.json")
			assert strata.asset_exists("Data/Items.json") is False
		)py"));
	}

	SECTION("on another thread")
	{
		CHECK(RunPython(R"py(
			import strata, threading

			messages = []
			def work():
				for function in (strata.read_asset_text, strata.read_asset_bytes, strata.asset_exists):
					try:
						function("Data/Items.json")
					except RuntimeError as error:
						messages.append(str(error))

			thread = threading.Thread(target=work)
			thread.start()
			thread.join()
			assert messages == ["strata is used on the thread of the script engine only"] * 3, messages
		)py"));
	}
}

TEST_CASE("Only scripts that the engine made have entities", "[scripting][module]")
{
	const ScopedScriptEngine engine;

	CHECK(RunPython(R"py(
		from strata import Script
		from strata_tests import check_raises

		message = "only scripts that the engine made have an entity: give an entity the script with Entity.add_script"
		check_raises(RuntimeError, message, getattr, Script(), "entity")
		check_raises(RuntimeError, message, getattr, Script(), "scene")
	)py"));
}

TEST_CASE("Scripts give entities scripts and take them away", "[scripting][module][scene]")
{
	const ScopedAssetDirectory assets("ScriptModule-AddScript");
	WriteScript(assets, "Scripts/Team.py", R"py(
		from strata import Script

		class Mover(Script):
			speed: float = 2.0

			def __init__(self):
				print(f"{self.entity.name} mover init {self.speed}")

			def on_create(self):
				print(f"{self.entity.name} mover create")

			def on_destroy(self):
				print(f"{self.entity.name} mover destroy")

		class Jumper(Script):
			def on_create(self):
				print(f"{self.entity.name} jumper create")

			def on_destroy(self):
				print(f"{self.entity.name} jumper destroy")

		class Broken(Script):
			def __init__(self):
				raise RuntimeError("not today")

		class Nested:
			class Inner(Script):
				pass
	)py");
	const ScopedScriptEngine engine;

	Scene scene;
	const Entity entity = scene.CreateEntity("E");
	const Entity other = scene.CreateEntity("Other");
	REQUIRE(scene.OnRuntimeStart());

	{
		const ScopedLogCapture log;
		CHECK(RunPython(R"py(
			import strata
			from Scripts.Team import Mover, Nested
			from strata_tests import check_raises

			scene, = strata.scenes()
			entity = scene.find_entity_by_name("E")
			assert entity.script is None

			mover = entity.add_script(Mover)
			assert isinstance(mover, Mover) and entity.script is mover
			assert mover.entity == entity and mover.scene == scene and mover.speed == 2.0

			class Local(strata.Script):
				pass

			other = scene.find_entity_by_name("Other")
			check_raises(TypeError, "a script is a class derived from strata.Script, not <class 'int'>", other.add_script, int)
			check_raises(TypeError, "a script is a class derived from strata.Script, not 'Scripts/Team.py'", other.add_script, "Scripts/Team.py")
			check_raises(TypeError, "a script is a class derived from strata.Script, not <class 'strata.Entity'>", other.add_script, strata.Entity)
			check_raises(ValueError, "the script Script is not defined in a script file of the game", other.add_script, strata.Script)
			check_raises(ValueError, "the script Local is not defined in a script file of the game", other.add_script, Local)
			check_raises(ValueError, "the script Inner is not defined at the top of its file", other.add_script, Nested.Inner)
			check_raises(ValueError, "the entity 'Other' has no script", other.remove_script)
			assert other.script is None
		)py"));
		CHECK(log.GetClientTexts(LogLevel::Info) == Lines{ "E mover init 2.0" });
	}

	const ScriptComponent* component = entity.TryGetComponent<ScriptComponent>();
	REQUIRE(component);
	CHECK(component->File == "Scripts/Team.py");
	CHECK(component->ClassName == "Mover");
	CHECK(component->Fields.empty());
	CHECK_FALSE(other.HasComponent<ScriptComponent>());

	// A script that comes in the middle of a frame hears of its creation in the next one.
	{
		const ScopedLogCapture log;
		scene.OnUpdateRuntime(1.0f / 60.0f);
		CHECK(log.GetClientTexts(LogLevel::Info) == Lines{ "E mover create" });
	}

	// The script that is replaced or removed hears of its end first.
	{
		const ScopedLogCapture log;
		CHECK(RunPython(R"py(
			import strata
			from Scripts.Team import Jumper

			entity = strata.scenes()[0].find_entity_by_name("E")
			jumper = entity.add_script(Jumper)
			assert entity.script is jumper
		)py"));
		scene.OnUpdateRuntime(1.0f / 60.0f);
		CHECK(RunPython(R"py(
			import strata

			entity = strata.scenes()[0].find_entity_by_name("E")
			entity.remove_script()
			assert entity.script is None
		)py"));
		CHECK(log.GetClientTexts(LogLevel::Info) == Lines{ "E mover destroy", "E jumper create", "E jumper destroy" });
	}
	CHECK_FALSE(entity.HasComponent<ScriptComponent>());

	// A script whose __init__ fails is no script at all.
	{
		const ScopedLogCapture log;
		CHECK(RunPython(R"py(
			import strata
			from Scripts.Team import Broken

			entity = strata.scenes()[0].find_entity_by_name("E")
			assert entity.add_script(Broken) is None and entity.script is None
		)py"));

		const Lines errors = log.GetTexts(LogLevel::Error);
		REQUIRE(errors.size() == 1);
		CHECK(errors[0].starts_with("The script Broken of the entity 'E' failed in __init__ and stops:\n"));
		CHECK(errors[0].ends_with("\nRuntimeError: not today"));
	}
	CHECK(scene.GetScripts()->HasFailed(entity));
	CHECK(entity.GetComponent<ScriptComponent>().ClassName == "Broken");
}

TEST_CASE("The stub of the module describes the module as it is", "[scripting][module]")
{
	// strata.pyi is all that editors and type checkers know of the module: it is built into
	// the engine, where they cannot look.
	const std::span<const uint8_t> stub = EmbeddedResources::Get("Scripting/strata.pyi");
	REQUIRE_FALSE(stub.empty());

	const ScopedScriptEngine engine;

	// The text goes over in hexadecimal digits, which need no escaping in Python.
	constexpr char digits[] = "0123456789abcdef";
	std::string code = "import strata_tests\nstrata_tests.stub = bytes.fromhex('";
	for (const uint8_t byte : stub)
	{
		code += digits[byte >> 4];
		code += digits[byte & 0xF];
	}
	code += "').decode('utf-8')";
	REQUIRE(RunPython(code));

	CHECK(RunPython(R"py(
		import ast
		import builtins
		import enum
		import inspect
		import re
		import types

		import strata
		import strata_tests

		stub = ast.parse(strata_tests.stub, "strata.pyi")
		problems = []

		# The methods that type checkers look up for operators and protocols: the stub has those
		# that the classes of the module define, and no others.
		PROTOCOLS = frozenset((
			"__init__", "__bool__", "__len__", "__getitem__", "__iter__", "__contains__", "__call__",
			"__add__", "__radd__", "__sub__", "__rsub__", "__mul__", "__rmul__", "__truediv__", "__rtruediv__",
			"__neg__", "__pos__", "__abs__", "__lt__", "__le__", "__gt__", "__ge__"))

		# The parts of vectors have setters only to say that vectors do not change.
		IMMUTABLE = (strata.Vec2, strata.Vec3, strata.Vec4)

		# The flag of classes that can be derived from.
		BASE_TYPE = 1 << 10


		def members(body):
			"""What a body of the stub defines, by name. Overloads and setters share a name."""
			found = {}
			for node in body:
				if isinstance(node, (ast.ClassDef, ast.FunctionDef)):
					names = [node.name]
				elif isinstance(node, ast.AnnAssign):
					names = [node.target.id]
				elif isinstance(node, ast.Assign):
					names = [target.id for target in node.targets]
				else:
					names = []
				for name in names:
					found.setdefault(name, []).append(node)
			return found


		def decorators(node):
			return [ast.unparse(decorator) for decorator in node.decorator_list]


		def clean(text):
			return inspect.cleandoc(text) or None if text else None


		def compare_docstrings(name, text, node):
			if clean(text) != ast.get_docstring(node):
				problems.append(f"{name} has the docstring {clean(text)!r} in the module and {ast.get_docstring(node)!r} in the stub")


		def compare_names(name, live, described):
			for missing in sorted(set(live) - set(described)):
				problems.append(f"{name}.{missing} is missing from the stub")
			for extra in sorted(set(described) - set(live)):
				problems.append(f"{name}.{extra} is in the stub but not in the module")


		def parameters(arguments, method):
			"""The parameters of a function as (name, whether it has a default) pairs, without self."""
			positional = arguments.posonlyargs + arguments.args
			defaults = [False] * (len(positional) - len(arguments.defaults)) + [True] * len(arguments.defaults)
			result = [(argument.arg, default) for argument, default in zip(positional, defaults)]
			if arguments.vararg:
				result.append(("*", False))
			result += [("*" + argument.arg, default is not None) for argument, default in zip(arguments.kwonlyargs, arguments.kw_defaults)]
			if arguments.kwarg:
				result.append(("**", False))
			return result[1:] if method else result


		def overloads(function, method):
			"""The overloads of a function of pybind11 as (parameters, docstring) pairs: its docstring
			starts with its signature, or with the numbered signatures of its overloads."""
			text = function.__doc__ or ""
			header = f"{function.__name__}(*args, **kwargs)\nOverloaded function.\n\n"
			entries = re.split(r"(?m)^\d+\. ", text.removeprefix(header))[1:] if text.startswith(header) else [text]
			result = []
			for entry in entries:
				signature, _, documentation = entry.partition("\n")
				definition = ast.parse(f"def {signature}: pass").body[0]
				result.append((parameters(definition.args, method), clean(documentation)))
			return result


		def check_function(name, function, nodes, kind):
			if not all(isinstance(node, ast.FunctionDef) for node in nodes):
				problems.append(f"{name} is a {kind} in the module but not in the stub")
				return
			if not isinstance(function, types.BuiltinFunctionType):
				problems.append(f"{name} is not a function of pybind11, which this test compares")
				return
			if any(("staticmethod" in decorators(node)) != (kind == "static method") for node in nodes):
				problems.append(f"{name} is a {kind} in the module but not in the stub")
			if len(nodes) > 1 and not all("overload" in decorators(node) for node in nodes):
				problems.append(f"{name} is declared {len(nodes)} times in the stub, not as overloads")

			live = overloads(function, kind == "method")
			described = [(parameters(node.args, kind == "method"), ast.get_docstring(node)) for node in nodes]
			if [entry[0] for entry in live] != [entry[0] for entry in described]:
				problems.append(f"{name} takes {[entry[0] for entry in live]} in the module and {[entry[0] for entry in described]} in the stub")
			for index, (entry, description) in enumerate(zip(live, described)):
				if entry[1] != description[1]:
					overload = f" (overload {index + 1})" if len(live) > 1 else ""
					problems.append(f"{name}{overload} has the docstring {entry[1]!r} in the module and {description[1]!r} in the stub")


		def check_property(name, owner, value, nodes):
			attribute = name.rpartition(".")[2]
			functions = [node for node in nodes if isinstance(node, ast.FunctionDef)]
			getters = [node for node in functions if decorators(node) == ["property"]]
			setters = [node for node in functions if decorators(node) == [f"{attribute}.setter"]]
			if len(getters) != 1 or len(getters) + len(setters) != len(nodes):
				problems.append(f"{name} is a property in the module but not in the stub")
				return

			settable = value.fset is not None and owner not in IMMUTABLE
			if settable != bool(setters):
				problems.append(f"{name} can{'' if settable else 'not'} be set in the module, but the stub says otherwise")
			compare_docstrings(name, value.__doc__, getters[0])


		def check_constant(name, value, nodes, annotation):
			node = nodes[0]
			if len(nodes) != 1 or not isinstance(node, ast.AnnAssign) or node.value is not None:
				problems.append(f"{name} is a constant in the module, which the stub declares with its type alone")
			elif ast.unparse(node.annotation) != annotation:
				problems.append(f"{name} is a {annotation} in the module and a {ast.unparse(node.annotation)} in the stub")


		def check_enumeration(name, kind, node):
			base = "enum.IntEnum" if issubclass(kind, enum.IntEnum) else "enum.Enum"
			if [ast.unparse(expression) for expression in node.bases] != [base]:
				problems.append(f"{name} is derived from {base} in the module but not in the stub")

			described = {}
			for statement in node.body[1 if ast.get_docstring(node) is not None else 0:]:
				if isinstance(statement, ast.Assign) and len(statement.targets) == 1:
					described[statement.targets[0].id] = ast.literal_eval(statement.value)
				else:
					problems.append(f"line {statement.lineno} of the stub is no member of {name}")

			live = {member.name: member.value for member in kind}
			compare_names(name, live, described)
			for member in sorted(live.keys() & described.keys()):
				if live[member] != described[member]:
					problems.append(f"{name}.{member} is {live[member]!r} in the module and {described[member]!r} in the stub")
			if live.keys() == described.keys() and list(live) != list(described):
				problems.append(f"{name} lists its members in another order in the stub")


		def check_member(name, owner, member, nodes):
			value = inspect.getattr_static(owner, member)
			if isinstance(value, property):
				check_property(name, owner, value, nodes)
			elif isinstance(value, staticmethod):
				check_function(name, getattr(owner, member), nodes, "static method")
			elif member.startswith("__") and member != "__init__":
				# pybind11 does not name the parameters of operators: that they are there is all
				# that is compared.
				pass
			elif callable(value):
				# pybind11 keeps methods in instance method wrappers, which its classes hand out as
				# they are.
				check_function(name, getattr(value, "__func__", value), nodes, "method")
			else:
				check_constant(name, value, nodes, f"ClassVar[{type(value).__name__}]")


		def defines(kind, member):
			"""Whether a class defines a member itself. Every class of pybind11 has the __init__ of a
			slot, which only raises TypeError for classes without constructors."""
			value = vars(kind)[member]
			return not (member == "__init__" and isinstance(value, types.WrapperDescriptorType))


		def check_class(name, kind, nodes):
			node = nodes[0]
			if len(nodes) != 1 or not isinstance(node, ast.ClassDef):
				problems.append(f"{name} is a class in the module but not in the stub")
				return

			compare_docstrings(name, kind.__doc__, node)
			if issubclass(kind, enum.Enum):
				check_enumeration(name, kind, node)
				return

			if node.bases:
				problems.append(f"{name} has base classes in the stub, which no class of the module has")
			final = not kind.__flags__ & BASE_TYPE
			if final != ("final" in decorators(node)):
				problems.append(f"{name} can{'not' if final else ''} be derived from in the module, but the stub says otherwise")

			described = members(node.body)
			live = [member for member in vars(kind) if (not member.startswith("_") or member in PROTOCOLS) and defines(kind, member)]
			compare_names(name, live, described)
			for member in sorted(set(live) & set(described)):
				check_member(f"{name}.{member}", kind, member, described[member])


		compare_docstrings("strata", strata.__doc__, stub)
		module = members(stub.body)
		live = [name for name in vars(strata) if not name.startswith("_")]
		compare_names("strata", live, [name for name in module if not name.startswith("_")])
		for name in sorted(set(live) & set(module)):
			value = getattr(strata, name)
			if isinstance(value, type):
				check_class(f"strata.{name}", value, module[name])
			elif callable(value):
				check_function(f"strata.{name}", value, module[name], "function")
			else:
				check_constant(f"strata.{name}", value, module[name], type(value).__name__)


		# Every name the stub uses has to be defined: by the stub, an import or Python.
		def check_names(node, known):
			if isinstance(node, ast.ClassDef):
				known = known | set(members(node.body))
			if isinstance(node, (ast.ClassDef, ast.FunctionDef)):
				known = known | {parameter.name for parameter in node.type_params}
			if isinstance(node, ast.Name) and isinstance(node.ctx, ast.Load) and node.id not in known:
				problems.append(f"line {node.lineno} of the stub names {node.id}, which is not defined")
			for child in ast.iter_child_nodes(node):
				check_names(child, known)

		known = set(dir(builtins)) | set(module)
		for node in stub.body:
			if isinstance(node, ast.Import):
				known.update(alias.asname or alias.name.partition(".")[0] for alias in node.names)
			elif isinstance(node, ast.ImportFrom):
				known.update(alias.asname or alias.name for alias in node.names)
		check_names(stub, known)

		assert not problems, "the stub does not describe the module as it is:\n" + "\n".join(problems)
	)py"));
}
