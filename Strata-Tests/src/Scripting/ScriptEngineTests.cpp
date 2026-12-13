#include "ScriptTestUtils.h"

#include <Strata/Core/Base.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scripting/ScriptEngine.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	bool Contains(std::string_view text, std::string_view part)
	{
		return text.find(part) != std::string_view::npos;
	}

	std::vector<std::string> GetNames(const std::vector<ScriptField>& fields)
	{
		std::vector<std::string> names;
		for (const ScriptField& field : fields)
			names.push_back(field.Name);

		return names;
	}

	void CheckField(const ScriptField& field, std::string_view name, const ScriptFieldValue& value)
	{
		INFO("Field " << name);
		CHECK(field.Name == name);
		CHECK(field.Type == GetScriptFieldType(value));
		CHECK(field.Default == value);
	}

	// Asks for the fields of a class that cannot be used, and checks the error that says so.
	void CheckUnusableClass(std::string_view file, std::string_view className, std::string_view error)
	{
		INFO("Class " << className << " of " << file);
		const ScopedLogCapture log;
		const ScopedWarningCounter warnings;
		CHECK_FALSE(ScriptEngine::GetFields(file, className).has_value());

		const std::vector<std::string> errors = log.GetTexts(LogLevel::Error);
		REQUIRE(errors.size() == 1);
		CHECK(errors[0].starts_with(error));
		CHECK(warnings.GetWarningCount() == 0);
	}

}

TEST_CASE("The script engine starts, stops and starts again", "[scripting][engine]")
{
	const ScopedErrorCounter errors;
	REQUIRE_FALSE(ScriptEngine::IsInitialized());

	for (int run = 0; run < 3; run++)
	{
		INFO("Run " << run);
		REQUIRE(ScriptEngine::Init());
		CHECK(ScriptEngine::IsInitialized());
		CHECK(ScriptEngine::GetPythonVersion().starts_with("3.14."));

		// Nothing is left of the last run.
		CHECK(RunPython(R"(
			import strata, sys
			assert not hasattr(sys, "left_behind")
			sys.left_behind = True
			assert strata.Vec2(1, 2) + strata.Vec2(3, 4) == strata.Vec2(4, 6)
		)"));

		ScriptEngine::Shutdown();
		CHECK_FALSE(ScriptEngine::IsInitialized());
	}

	// Stopping it while it does not run does nothing.
	ScriptEngine::Shutdown();
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("The script engine does not start without a Python runtime", "[scripting][engine]")
{
	ScriptEngineSpecification specification;
	specification.RuntimeDirectory = CreateCleanDirectory("ScriptEngine-NoRuntime");

	{
		const ScopedLogCapture log;
		CHECK_FALSE(ScriptEngine::Init(specification));
		CHECK_FALSE(ScriptEngine::IsInitialized());

		const std::vector<std::string> errors = log.GetTexts(LogLevel::Error);
		REQUIRE(errors.size() == 1);
		CHECK(errors[0].starts_with("Scripts cannot run: there is no Python runtime in '"));
	}

	// It starts with the runtime next to the executable afterwards.
	const ScopedScriptEngine engine;
	CHECK(RunPython("assert True"));
}

TEST_CASE("Starting the script engine while it runs is a mistake", "[scripting][engine]")
{
	const ScopedScriptEngine engine;
	CHECK_THROWS_AS(ScriptEngine::Init(), AssertionException);
	CHECK(ScriptEngine::IsInitialized());
	CHECK(RunPython("assert True"));
}

TEST_CASE("Python code runs while the script engine runs, on its thread", "[scripting][engine]")
{
	CHECK_THROWS_AS(ScriptEngine::Execute("pass"), AssertionException);
	CHECK_THROWS_AS(ScriptEngine::GetFields("Scripts/Player.py", "Player"), AssertionException);
	CHECK_THROWS_AS(ScriptEngine::ReloadScripts(), AssertionException);

	const ScopedScriptEngine engine;
	int mistakes = 0;
	std::thread thread([&mistakes]()
	{
		const auto attempt = [&mistakes](const std::function<void()>& function)
		{
			try
			{
				function();
			}
			catch (const AssertionException&)
			{
				mistakes++;
			}
		};

		attempt([]() { ScriptEngine::Execute("pass"); });
		attempt([]() { ScriptEngine::GetFields("Scripts/Player.py", "Player"); });
		attempt([]() { ScriptEngine::ReloadScripts(); });
		attempt([]() { ScriptEngine::Shutdown(); });
	});
	thread.join();

	CHECK(mistakes == 4);
	CHECK(ScriptEngine::IsInitialized());
	CHECK(RunPython("assert True"));
}

TEST_CASE("Python runs isolated from the environment of the process", "[scripting][engine]")
{
	// A module Python would find through the environment if it looked there.
	const std::filesystem::path planted = CreateCleanDirectory("ScriptEngine-Planted");
	REQUIRE(FileSystem::WriteFileText(planted / "planted.py", "PLANTED = True\n"));
	const ScopedEnvironmentValue path("PYTHONPATH", FileSystem::ToString(planted));
	const ScopedEnvironmentValue warnings("PYTHONWARNINGS", "error");

	const ScopedScriptEngine engine;
	const ScopedLogCapture log;
	CHECK(RunPython(R"(
		import os, sys
		assert sys.flags.isolated == 1
		assert sys.flags.ignore_environment == 1
		assert sys.flags.no_user_site == 1
		assert sys.flags.no_site == 1
		assert "site" not in sys.modules
		assert sys.warnoptions == []
		assert sys.dont_write_bytecode

		# Modules come from the standard library of the runtime and its extension modules
		# alone: not from the working directory, nor from that of the executable, whatever
		# the working directory is.
		version = f"python{sys.version_info.major}.{sys.version_info.minor}"
		expected = ["Lib", "DLLs"] if sys.platform == "win32" else [f"lib/{version}", f"lib/{version}/lib-dynload"]
		assert [os.path.relpath(entry, sys.prefix).replace(os.sep, "/") for entry in sys.path] == expected, sys.path
		print(sys.prefix)

		# Text is UTF-8 everywhere.
		assert sys.flags.utf8_mode == 1
		assert sys.getfilesystemencoding() == "utf-8"

		try:
			import planted
		except ModuleNotFoundError:
			pass
		else:
			raise AssertionError("a module was found through PYTHONPATH")
	)"));

	// The runtime is the one next to the executable.
	const std::vector<std::string> printed = log.GetClientTexts(LogLevel::Info);
	REQUIRE(printed.size() == 1);
	CHECK(std::filesystem::equivalent(FileSystem::ToPath(printed[0]), FileSystem::GetExecutableDirectory() / "python"));
}

TEST_CASE("Scripts have the standard library that games use, and not the rest", "[scripting][engine]")
{
	const ScopedScriptEngine engine;
	CHECK(RunPython(R"py(
		import importlib.util

		# What games use, among it modules that bring libraries of their own.
		import bz2, ctypes, decimal, hashlib, json, lzma, random, sqlite3, ssl, unicodedata, zlib, zoneinfo

		# Tests, user interfaces, terminals, packaging and databases of dbm are left out.
		left_out = ("test", "_testcapi", "_testinternalcapi", "tkinter", "_tkinter", "idlelib", "turtle", "turtledemo",
			"_curses", "_curses_panel", "_xxtestfuzz", "readline", "ensurepip", "venv", "pydoc_data", "_dbm", "_gdbm")
		for name in left_out:
			assert importlib.util.find_spec(name) is None, name

		# Also where Python has them compiled into itself, as on Linux and macOS.
		import sys
		assert not set(left_out) & set(sys.builtin_module_names), set(left_out) & set(sys.builtin_module_names)
		assert "strata" in sys.builtin_module_names

		# The package of tests that Python freezes into itself is left out as files.
		spec = importlib.util.find_spec("__phello__")
		assert spec is None or spec.origin == "frozen", spec
	)py"));
}

TEST_CASE("What Python code prints goes into the log", "[scripting][engine]")
{
	const ScopedScriptEngine engine;
	const ScopedLogCapture log;
	CHECK(RunPython(R"(
		import sys, warnings
		print("Hello,", "world")
		print("two\nlines")
		print("one line, ", end="")
		sys.stdout.write("written in parts\n")
		print("Grüße ✓")
		print("error output", file=sys.stderr)
		warnings.warn("careful")
		print("unfinished", end="")
	)"));

	CHECK(log.GetClientTexts(LogLevel::Info) == std::vector<std::string>{ "Hello, world", "two", "lines", "one line, written in parts", "Grüße ✓", "unfinished" });
	CHECK(log.GetClientTexts(LogLevel::Error) == std::vector<std::string>{ "error output" });
	CHECK(log.GetClientTexts(LogLevel::Warn) == std::vector<std::string>{ "<test>:8: UserWarning: careful\n  warnings.warn(\"careful\")" });
}

TEST_CASE("Python code that fails is reported once, with its traceback", "[scripting][engine]")
{
	const ScopedScriptEngine engine;

	SECTION("an exception")
	{
		const ScopedLogCapture log;
		CHECK_FALSE(RunPython(R"(
			def fail():
				raise ValueError("boom")

			fail()
		)"));

		const std::vector<std::string> errors = log.GetTexts(LogLevel::Error);
		REQUIRE(errors.size() == 1);
		CHECK(errors[0].starts_with("<test> failed:\nTraceback (most recent call last):\n"));
		CHECK(Contains(errors[0], "File \"<test>\", line 2, in fail\n    raise ValueError(\"boom\")\n"));
		CHECK(errors[0].ends_with("\nValueError: boom"));
	}

	SECTION("a syntax error")
	{
		const ScopedLogCapture log;
		CHECK_FALSE(RunPython("value = (1,"));

		const std::vector<std::string> errors = log.GetTexts(LogLevel::Error);
		REQUIRE(errors.size() == 1);
		CHECK(errors[0].starts_with("<test> failed:\n"));
		CHECK(Contains(errors[0], "SyntaxError"));
	}

	SECTION("an exception that cannot be printed")
	{
		const ScopedLogCapture log;
		CHECK_FALSE(RunPython(R"(
			class Unprintable(Exception):
				def __str__(self):
					raise RuntimeError("no text")

			raise Unprintable()
		)"));

		const std::vector<std::string> errors = log.GetTexts(LogLevel::Error);
		REQUIRE(errors.size() == 1);
		CHECK(errors[0].starts_with("<test> failed:\n"));
		CHECK(Contains(errors[0], "Unprintable"));
	}

	// The engine runs on.
	CHECK(RunPython("assert 1 + 1 == 2"));
}

TEST_CASE("Scripts cannot read from the console", "[scripting][engine]")
{
	const ScopedScriptEngine engine;
	CHECK(RunPython(R"(
		import sys
		assert sys.stdin is None
		try:
			input()
		except RuntimeError:
			pass
		else:
			raise AssertionError("input() read something")
	)"));
}

TEST_CASE("Only the thread of the script engine uses strata", "[scripting][engine]")
{
	const ScopedScriptEngine engine;
	const ScopedLogCapture log;
	CHECK(RunPython(R"py(
		import strata, threading

		messages = []
		def work():
			try:
				strata.scenes()
			except RuntimeError as error:
				messages.append(str(error))

			# What does not touch the engine works on any thread.
			messages.append(repr(strata.Vec2(1, 2.5)))
			strata.Log.info("from a thread")

		thread = threading.Thread(target=work)
		thread.start()
		thread.join()
		assert messages == ["strata is used on the thread of the script engine only", "Vec2(1, 2.5)"], messages
	)py"));
	CHECK(log.GetClientTexts(LogLevel::Info) == std::vector<std::string>{ "from a thread" });
}

TEST_CASE("Scripts import the Python files of the game", "[scripting][engine]")
{
	const ScopedAssetDirectory assets("ScriptEngine-Imports");
	WriteScript(assets, "Scripts/Helpers.py", R"(
		VALUE = 42
	)");
	WriteScript(assets, "Scripts/Enemies/__init__.py", R"(
		KIND = "enemy"
	)");
	WriteScript(assets, "Scripts/Enemies/Bat.py", R"(
		from . import KIND
		from ..Helpers import VALUE
		NAME = f"a bat, an {KIND} worth {VALUE}"
	)");
	WriteScript(assets, "Game.py", R"(
		import Scripts.Helpers
		TOTAL = Scripts.Helpers.VALUE + 1
	)");
	assets.WriteFile("Scripts/Notes.txt", "Not a module");

	const ScopedScriptEngine engine;
	CHECK(RunPython(R"(
		import Game, Scripts, Scripts.Enemies.Bat
		assert Game.TOTAL == 43
		assert Scripts.Enemies.Bat.NAME == "a bat, an enemy worth 42"
		assert Scripts.Enemies.Bat.__file__ == "Scripts/Enemies/Bat.py"
		assert Scripts.Enemies.__file__ == "Scripts/Enemies/__init__.py"

		# A directory without an __init__.py is a package without a file.
		assert Scripts.__path__ == [] and not hasattr(Scripts, "__file__")

		try:
			import Scripts.Notes
		except ModuleNotFoundError:
			pass
		else:
			raise AssertionError("a text file was imported")
	)"));
}

TEST_CASE("Modules of the game are named exactly as their files are", "[scripting][engine]")
{
	const ScopedAssetDirectory assets("ScriptEngine-ModuleCase");
	WriteScript(assets, "Scripts/Player.py", R"(
		NAME = "player"
	)");

	const ScopedScriptEngine engine;
	CHECK(RunPython(R"(
		import importlib
		for name in ("scripts.Player", "Scripts.player", "SCRIPTS.PLAYER"):
			try:
				importlib.import_module(name)
			except ModuleNotFoundError:
				pass
			else:
				raise AssertionError(f"{name} was imported")

		import Scripts.Player
		assert Scripts.Player.NAME == "player"
	)"));
}

TEST_CASE("The standard library comes before the files of the game", "[scripting][engine]")
{
	const ScopedAssetDirectory assets("ScriptEngine-StandardLibrary");
	WriteScript(assets, "json.py", R"(
		PLANTED = True
	)");

	const ScopedScriptEngine engine;
	CHECK(RunPython(R"(
		import json
		assert hasattr(json, "dumps") and not hasattr(json, "PLANTED")
	)"));
}

TEST_CASE("Modules of the game are imported anew on request and when scenes start", "[scripting][engine]")
{
	const ScopedAssetDirectory assets("ScriptEngine-Reload");
	WriteScript(assets, "Scripts/Config.py", "VALUE = 1\n");

	const ScopedScriptEngine engine;
	CHECK(RunPython("import Scripts.Config\nassert Scripts.Config.VALUE == 1"));

	WriteScript(assets, "Scripts/Config.py", "VALUE = 2\n");
	CHECK(RunPython("import Scripts.Config\nassert Scripts.Config.VALUE == 1"));
	CHECK(ScriptEngine::ReloadScripts());
	CHECK(RunPython("import Scripts.Config\nassert Scripts.Config.VALUE == 2"));

	// A scene that starts while no other one runs imports them anew as well. While scenes run,
	// the modules stay what they are.
	WriteScript(assets, "Scripts/Config.py", "VALUE = 3\n");
	Scene first;
	REQUIRE(first.OnRuntimeStart());
	CHECK(RunPython("import Scripts.Config\nassert Scripts.Config.VALUE == 3"));
	CHECK_FALSE(ScriptEngine::ReloadScripts());

	WriteScript(assets, "Scripts/Config.py", "VALUE = 4\n");
	Scene second;
	REQUIRE(second.OnRuntimeStart());
	CHECK(RunPython("import Scripts.Config\nassert Scripts.Config.VALUE == 3"));

	first.OnRuntimeStop();
	CHECK_FALSE(ScriptEngine::ReloadScripts());
	second.OnRuntimeStop();
	CHECK(ScriptEngine::ReloadScripts());
	CHECK(RunPython("import Scripts.Config\nassert Scripts.Config.VALUE == 4"));
}

TEST_CASE("Script fields are read from the annotations of a class", "[scripting][engine]")
{
	const ScopedAssetDirectory assets("ScriptEngine-Fields");
	WriteScript(assets, "Scripts/Player.py", R"(
		from strata import Entity, Script, Vec2, Vec3, Vec4

		class Base(Script):
			health: int = 3
			name: str = "base"

		class Player(Base):
			speed: float = 2.5
			jumps: bool = True
			spawn: Vec2 = Vec2(1, 2)
			tint: Vec3 = (0.5, 0.25, 0.125)
			glow: Vec4 = Vec4(1, 0.5, 0.25, 0)
			target: Entity | None = None
			friend: Entity = None
			whole: float = 4
			lives: int
			name: str = "player"

			# Not fields.
			_hidden: int = 5
			count = 3
			items: list = []
			entity: int = 7
			huge: int = 2 ** 64
			flag: int = True
			ratio: float = "half"
	)");
	WriteScript(assets, "Scripts/Deferred.py", R"(
		from __future__ import annotations
		from strata import Entity, Script, Vec2

		class Deferred(Script):
			speed: float = 1.5
			where: Vec2 = Vec2(0, 1)
			other: Entity | None = None
			unknown: Missing = 3
	)");
	WriteScript(assets, "Scripts/Lazy.py", R"(
		from strata import Script

		class Lazy(Script):
			later: NotDefinedYet = 1
			speed: float = 2
	)");

	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	SECTION("of a class and its base classes")
	{
		const ScopedLogCapture log;
		const std::optional<std::vector<ScriptField>> fields = ScriptEngine::GetFields("Scripts/Player.py", "Player");
		REQUIRE(fields.has_value());
		REQUIRE(GetNames(*fields) == std::vector<std::string>{ "health", "name", "speed", "jumps", "spawn", "tint", "glow", "target", "friend", "whole", "lives" });
		CheckField(fields->at(0), "health", int64_t(3));
		CheckField(fields->at(1), "name", std::string("player"));
		CheckField(fields->at(2), "speed", 2.5);
		CheckField(fields->at(3), "jumps", true);
		CheckField(fields->at(4), "spawn", glm::vec2(1.0f, 2.0f));
		CheckField(fields->at(5), "tint", glm::vec3(0.5f, 0.25f, 0.125f));
		CheckField(fields->at(6), "glow", glm::vec4(1.0f, 0.5f, 0.25f, 0.0f));
		CheckField(fields->at(7), "target", UUID::Null());
		CheckField(fields->at(8), "friend", UUID::Null());
		CheckField(fields->at(9), "whole", 4.0);
		CheckField(fields->at(10), "lives", int64_t(0));

		CHECK(log.GetTexts(LogLevel::Warn) == std::vector<std::string>{
			"Player.huge of the script file 'Scripts/Player.py' is annotated as Int, but its value 18446744073709551616 is not one: it is no field",
			"Player.flag of the script file 'Scripts/Player.py' is annotated as Int, but its value True is not one: it is no field",
			"Player.ratio of the script file 'Scripts/Player.py' is annotated as Float, but its value 'half' is not one: it is no field"
		});

		// The base class on its own.
		const std::optional<std::vector<ScriptField>> baseFields = ScriptEngine::GetFields("scripts/player.PY", "Base");
		REQUIRE(baseFields.has_value());
		REQUIRE(GetNames(*baseFields) == std::vector<std::string>{ "health", "name" });
		CheckField(baseFields->at(0), "health", int64_t(3));
		CheckField(baseFields->at(1), "name", std::string("base"));
	}

	SECTION("of a module that keeps its annotations as text")
	{
		const ScopedWarningCounter warnings;
		const std::optional<std::vector<ScriptField>> fields = ScriptEngine::GetFields("Scripts/Deferred.py", "Deferred");
		REQUIRE(fields.has_value());
		REQUIRE(GetNames(*fields) == std::vector<std::string>{ "speed", "where", "other" });
		CheckField(fields->at(0), "speed", 1.5);
		CheckField(fields->at(1), "where", glm::vec2(0.0f, 1.0f));
		CheckField(fields->at(2), "other", UUID::Null());
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("of a class whose annotations name what does not exist")
	{
		const ScopedWarningCounter warnings;
		const std::optional<std::vector<ScriptField>> fields = ScriptEngine::GetFields("Scripts/Lazy.py", "Lazy");
		REQUIRE(fields.has_value());
		REQUIRE(GetNames(*fields) == std::vector<std::string>{ "speed" });
		CheckField(fields->at(0), "speed", 2.0);
		CHECK(warnings.GetWarningCount() == 0);
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Script classes that cannot be used are reported", "[scripting][engine]")
{
	const ScopedScriptEngine engine;
	CheckUnusableClass("Scripts/Player.py", "Player", "The script 'Scripts/Player.py' cannot be loaded: no project is open");

	const ScopedAssetDirectory assets("ScriptEngine-UnusableClasses");
	WriteScript(assets, "Scripts/Broken.py", R"(
		def broken(:
			pass
	)");
	WriteScript(assets, "Scripts/Raises.py", R"(
		raise RuntimeError("not today")
	)");
	WriteScript(assets, "Scripts/Plain.py", R"(
		class Plain:
			pass

		number = 5
	)");
	WriteScript(assets, "Scripts/my-script.py", "");
	WriteScript(assets, "Scripts/class.py", "");
	WriteScript(assets, "json.py", "");
	assets.WriteFile("Scripts/Notes.txt", "");

	CheckUnusableClass("Scripts/Missing.py", "Missing", "The script file 'Scripts/Missing.py' does not exist");
	CheckUnusableClass("Scripts/Broken.py", "Broken", "The script file 'Scripts/Broken.py' cannot be imported:\n");
	CheckUnusableClass("Scripts/Raises.py", "Raises", "The script file 'Scripts/Raises.py' cannot be imported:\n");
	CheckUnusableClass("Scripts/Plain.py", "Other", "The script file 'Scripts/Plain.py' has no class Other");
	CheckUnusableClass("Scripts/Plain.py", "Plain", "Plain of the script file 'Scripts/Plain.py' is not a class derived from strata.Script");
	CheckUnusableClass("Scripts/Plain.py", "number", "number of the script file 'Scripts/Plain.py' is not a class derived from strata.Script");
	CheckUnusableClass("Scripts/my-script.py", "Script", "The script file 'Scripts/my-script.py' cannot be a module");
	CheckUnusableClass("Scripts/class.py", "Script", "The script file 'Scripts/class.py' cannot be a module");
	CheckUnusableClass("Scripts/Notes.txt", "Notes", "The script file 'Scripts/Notes.txt' cannot be a module");
	CheckUnusableClass("json.py", "JSONDecoder", "The script file 'json.py' cannot be imported: its module json is another one");

	// What went wrong is in the log with its traceback, which shows the line.
	const ScopedLogCapture log;
	CHECK_FALSE(ScriptEngine::GetFields("Scripts/Raises.py", "Raises").has_value());
	const std::vector<std::string> errors = log.GetTexts(LogLevel::Error);
	REQUIRE(errors.size() == 1);
	CHECK(Contains(errors[0], "File \"Scripts/Raises.py\", line 1, in <module>\n    raise RuntimeError(\"not today\")\n"));
	CHECK(errors[0].ends_with("\nRuntimeError: not today"));
}
