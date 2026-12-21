#include "stpch.h"

// The module is built into the engine, which hands it to Python itself (see
// ScriptEngine::Init). Its entry point stays inside the executable instead of being exported
// from it, as the entry point of a module in a library of its own would be.
#define PYBIND11_EXPORT
#include "Strata/Scripting/ScriptGlue.h"

#include "Strata/Asset/AssetManager.h"
#include "Strata/Asset/AssetSource.h"
#include "Strata/Core/EmbeddedResources.h"
#include "Strata/Core/FileSystem.h"
#include "Strata/Game/Game.h"
#include "Strata/Project/Project.h"
#include "Strata/Scene/Components.h"
#include "Strata/Scripting/ScriptRun.h"

#include <pybind11/native_enum.h>

#include <algorithm>

namespace Strata {

	namespace {

		// The levels of strata._log, as LogLevel numbers them.
		void LogScriptMessage(int level, const std::string& message)
		{
			switch (level)
			{
				case (int)LogLevel::Trace:
					ST_TRACE("{0}", message);
					return;
				case (int)LogLevel::Info:
					ST_INFO("{0}", message);
					return;
				case (int)LogLevel::Warn:
					ST_WARN("{0}", message);
					return;
				case (int)LogLevel::Error:
					ST_ERROR("{0}", message);
					return;
				case (int)LogLevel::Critical:
					ST_CRITICAL("{0}", message);
					return;
			}

			throw py::value_error(fmt::format("{0} is no log level", level));
		}

		// Where the module @p name of the game is: (path, True) for a package with an
		// __init__.py, (path, False) for a module and (None, True) for a directory without an
		// __init__.py. None when the game has no such module. Module names are spelled exactly
		// as their files are, although asset paths ignore case, so that a game runs the same on
		// every system.
		py::object FindScript(const std::string& name)
		{
			const Ref<AssetSource> source = AssetManager::GetSource();
			if (!source)
				return py::none();

			std::string base = name;
			std::replace(base.begin(), base.end(), '.', '/');

			const std::string package = base + "/__init__.py";
			if (source->GetCanonicalPath(package) == package)
				return py::make_tuple(package, true);

			const std::string module = base + ".py";
			if (source->GetCanonicalPath(module) == module)
				return py::make_tuple(module, false);

			const std::string prefix = base + "/";
			const std::vector<std::string> files = source->List(base);
			const bool directory = std::any_of(files.begin(), files.end(), [&prefix](const std::string& file) { return file.starts_with(prefix); });
			return directory ? py::make_tuple(py::none(), true) : py::object(py::none());
		}

		// The bytes of a script file. Raises ImportError when it cannot be read, which the log
		// says why.
		py::bytes ReadScript(const std::string& path)
		{
			const Ref<AssetSource> source = AssetManager::GetSource();
			const std::optional<Buffer> data = source ? source->Read(path) : std::nullopt;
			if (!data)
				throw py::import_error(fmt::format("the script file '{0}' cannot be read", path));

			return py::bytes(reinterpret_cast<const char*>(data->Data()), (size_t)data->Size());
		}

		[[noreturn]] void ThrowPythonError(PyObject* type, const std::string& message)
		{
			py::set_error(type, message.c_str());
			throw py::error_already_set();
		}

		// The bytes of an asset file that a script names, as the file is now (see
		// AssetSource::ReadNow). Raises ValueError for what is not an asset path,
		// FileNotFoundError when there is no such file and OSError when it cannot be read,
		// which the log says why.
		Buffer ReadAssetFile(const std::string& path)
		{
			RequireScriptThread();
			const std::string assetPath = ToAssetPath(path);
			const Ref<AssetSource> source = AssetManager::GetSource();
			std::optional<Buffer> data = source ? source->ReadNow(assetPath) : std::nullopt;
			if (data)
				return std::move(*data);

			if (!source || !source->ExistsNow(assetPath))
				ThrowPythonError(PyExc_FileNotFoundError, fmt::format("the asset '{0}' does not exist", path));

			ThrowPythonError(PyExc_OSError, fmt::format("the asset '{0}' cannot be read", path));
		}

		py::str ReadAssetText(const std::string& path)
		{
			const Buffer data = ReadAssetFile(path);

			// Some editors put a UTF-8 byte order mark in front of the text.
			std::string_view text = data.AsStringView();
			if (text.starts_with("\xEF\xBB\xBF"))
				text.remove_prefix(3);

			PyObject* result = PyUnicode_DecodeUTF8(text.data(), (Py_ssize_t)text.size(), "strict");
			if (!result)
			{
				// The UnicodeDecodeError, which says where the text breaks, becomes the cause.
				py::raise_from(PyExc_ValueError, fmt::format("the asset '{0}' is not UTF-8 text", path).c_str());
				throw py::error_already_set();
			}

			return py::reinterpret_steal<py::str>(result);
		}

		py::bytes ReadAssetBytes(const std::string& path)
		{
			const Buffer data = ReadAssetFile(path);
			return py::bytes(data.As<char>(), (size_t)data.Size());
		}

		bool AssetExists(const std::string& path)
		{
			RequireScriptThread();
			const std::string assetPath = ToAssetPath(path);
			const Ref<AssetSource> source = AssetManager::GetSource();
			return source && source->ExistsNow(assetPath);
		}

		// strata.Log, which holds nothing.
		struct ScriptLog
		{
		};

		void BindModuleFunctions(py::module_& module)
		{
			module.def("_log", &LogScriptMessage, py::arg("level"), py::arg("message"));
			module.def("_find_script", &FindScript, py::arg("name"));
			module.def("_read_script", &ReadScript, py::arg("path"));

			module.def("scenes", []()
			{
				py::list scenes;
				RequireScriptThread();
				for (const ScriptRun* run : GetScriptRuns())
					scenes.append(py::cast(ScriptScene{ run->GetID() }));

				return scenes;
			}, "The scenes that run, in the order they started.");
			py::native_enum<CursorMode>(module, "CursorMode", "enum.Enum", "How the mouse cursor behaves over the picture of the game.")
				.value("NORMAL", CursorMode::Normal, "Shown, and free to go anywhere.")
				.value("HIDDEN", CursorMode::Hidden, "Not shown while it is over the picture of the game.")
				.value("LOCKED", CursorMode::Locked, "Not shown, and kept in the window: Input.mouse_delta says how the mouse moves, and Input.mouse_position is no place on the picture.")
				.finalize();
			module.def("set_cursor_mode", [](CursorMode mode)
			{
				RequireScriptThread();
				Game* game = Game::GetRunning();
				if (!game)
					throw std::runtime_error("there is no game to set the cursor of");

				game->SetCursorMode(mode);
			}, py::arg("mode"),
				"Has the mouse cursor behave as mode says over the picture of the game, until the game ends or asks for another mode. A game starts with CursorMode.NORMAL. In the editor, the cursor behaves so only while the window Game has the focus, and Escape gives back a locked cursor until the picture is clicked.");
			module.def("cursor_mode", []()
			{
				RequireScriptThread();
				Game* game = Game::GetRunning();
				if (!game)
					throw std::runtime_error("there is no game to have a cursor");

				return game->GetCursorMode();
			}, "How the game has the mouse cursor behave, as set_cursor_mode asked for it last.");
			module.def("set_fullscreen", [](bool on)
			{
				RequireScriptThread();
				Game* game = Game::GetRunning();
				if (!game)
					throw std::runtime_error("there is no game to fill the screen with");

				game->SetFullscreen(on);
			}, py::arg("on").noconvert(),
				"Has the game fill the screen, or play in its window, from the end of the frame on. Players switch with F11 or Alt+Enter. In the editor, the game stays in its window Game.");
			module.def("is_fullscreen", []()
			{
				RequireScriptThread();
				Game* game = Game::GetRunning();
				if (!game)
					throw std::runtime_error("there is no game to fill the screen with");

				return game->IsFullscreen();
			}, "Whether the game fills the screen, or would where it could: as the project setting Fullscreen says when the game starts, until set_fullscreen or the player changes it.");
			module.def("game_data", []() -> py::dict
			{
				RequireScriptThread();
				Game* game = Game::GetRunning();
				if (!game)
					throw std::runtime_error("there is no game to keep data for");

				// The dict lives in the module, which outlives the modules of the game that
				// every scene imports anew, and is made again for every run of a game.
				py::module_ strata = py::module_::import("strata");
				const uint64_t run = game->GetRunID();
				if (strata.attr("_game_data_run").is_none() || strata.attr("_game_data_run").cast<uint64_t>() != run)
				{
					strata.attr("_game_data") = py::dict();
					strata.attr("_game_data_run") = run;
				}
				return strata.attr("_game_data");
			}, "A dict that lives as long as the game: what scripts put into it is there for the scenes that load_scene starts later, whose modules are imported anew, until the game stops. A game that starts begins with an empty one. Keep plain values in it, such as numbers, strings, lists and dicts: an object of a class of the game keeps the class of the scene that made it.");
			module.def("data_directory", []() -> py::object
			{
				RequireScriptThread();
				if (!Game::GetRunning())
					throw std::runtime_error("there is no game to keep files for");

				const Ref<Project>& project = Project::GetActive();
				const std::filesystem::path directory = project ? Game::GetDataDirectory(project->GetSpecification().Name) : std::filesystem::path();
				if (directory.empty())
					return py::none();

				return py::str(FileSystem::ToString(directory));
			}, "The directory where the game keeps the files of its players, such as saved games and settings: the one named after the game in the data directory of the user, where its log also goes. It is the same directory when the game plays in the editor. It may not exist yet, so create it before writing into it, with os.makedirs(strata.data_directory(), exist_ok=True). None when the user has no data directory, or the game no project to be named after.");
			module.def("read_asset_text", &ReadAssetText, py::arg("path"),
				"The text of an asset file, named by its asset path, such as the JSON of the data of a game. The file is read as it is when the function is called: while the game is made, a file that the editor or another program saved after the game started is read with what it holds now, and an exported game reads its asset pack. A byte order mark at the start is left out, and line breaks stay as the file has them. Raises ValueError for a path that is not an asset path and for a file that is not UTF-8 text, FileNotFoundError when there is no such file, and OSError when it cannot be read, which the log says why.");
			module.def("read_asset_bytes", &ReadAssetBytes, py::arg("path"),
				"The bytes of an asset file, named by its asset path, read as read_asset_text reads text. Raises ValueError for a path that is not an asset path, FileNotFoundError when there is no such file, and OSError when it cannot be read, which the log says why.");
			module.def("asset_exists", &AssetExists, py::arg("path"),
				"Whether there is an asset file at an asset path, as read_asset_text and read_asset_bytes find files: one that was saved after the game started included. A directory is no asset file. Raises ValueError for a path that is not an asset path.");
			module.def("load_scene", [](const std::string& path)
			{
				RequireScriptThread();
				Game* game = Game::GetRunning();
				if (!game)
					throw std::runtime_error("there is no game to load a scene into");

				return game->LoadScene(ToAssetPath(path));
			}, py::arg("path"),
				"Has the game go on with the scene of a file, named by its asset path, once the update of the current frame is over: the scene that runs stops, and the new one starts and has its first update in the same frame, before it is drawn. What the new scene asks for in that update happens at the end of the next frame. A later call takes the place of an earlier one. Returns False when the scene cannot be loaded, and the log says why; nothing changes then.");
			module.def("quit", [](int64_t exitCode)
			{
				RequireScriptThread();
				Game* game = Game::GetRunning();
				if (!game)
					throw std::runtime_error("there is no game to quit");

				// POSIX systems pass on the lowest 8 bits of an exit code alone.
				if (exitCode < 0 || exitCode > 255)
					throw py::value_error(fmt::format("exit_code has to be from 0 to 255, not {0}", exitCode));

				game->Quit((int)exitCode);
			}, py::arg("exit_code") = 0, "Ends the game once the update of the current frame is over, without the change of scene that load_scene may have asked for. An exported game then exits with exit_code, from 0 to 255: the exit codes that every system passes on as they are.");
			module.attr("ALL_LAYERS") = AllCollisionLayers;

			py::class_<ScriptLog> log(module, "Log",
				"Puts messages into the log of the game, next to what scripts print, which goes in as info.", py::is_final());
			log.def_static("trace", [](const py::handle& message) { LogScriptMessage((int)LogLevel::Trace, py::str(message)); },
				py::arg("message"), "Logs a message that only matters while a game is being worked on: exported games leave it out.");
			log.def_static("info", [](const py::handle& message) { LogScriptMessage((int)LogLevel::Info, py::str(message)); },
				py::arg("message"), "Logs a message.");
			log.def_static("warn", [](const py::handle& message) { LogScriptMessage((int)LogLevel::Warn, py::str(message)); },
				py::arg("message"), "Logs a message about something that may be wrong.");
			log.def_static("error", [](const py::handle& message) { LogScriptMessage((int)LogLevel::Error, py::str(message)); },
				py::arg("message"), "Logs a message about something that is wrong.");
			log.def_static("critical", [](const py::handle& message) { LogScriptMessage((int)LogLevel::Critical, py::str(message)); },
				py::arg("message"), "Logs a message about something that keeps the game from going on.");
		}

		// The part of the module that is written in Python, which uses everything else.
		void ExecuteModuleSource(py::module_& module)
		{
			constexpr const char* name = "<strata>";
			const std::span<const uint8_t> resource = EmbeddedResources::Get("Scripting/strata.py");
			ST_CORE_ASSERT(!resource.empty(), "strata.py is built into the engine");

			const py::str source(reinterpret_cast<const char*>(resource.data()), resource.size());
			// Tracebacks show its lines, which no file holds.
			py::module_::import("linecache").attr("cache")[py::str(name)] = py::make_tuple(py::len(source), py::none(), source.attr("splitlines")(true), name);

			const py::module_ builtins = py::module_::import("builtins");
			const py::object code = builtins.attr("compile")(source, name, "exec", 0, true);
			builtins.attr("exec")(code, module.attr("__dict__"));
		}

	}

	void BindModule(py::module_& module)
	{
		BindMath(module);
		BindScene(module);
		BindTextures(module);
		BindSimulation(module);
		BindComponents(module);
		BindInput(module);
		BindModuleFunctions(module);
		ExecuteModuleSource(module);
	}

}

PYBIND11_MODULE(strata, module)
{
	Strata::BindModule(module);
}
