#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Scene/Components.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	/// How ScriptEngine::Init sets up Python.
	struct ScriptEngineSpecification
	{
		/// The directory of the Python runtime: the standard library and its extension
		/// modules, as the build puts them next to every executable. Empty: the directory
		/// "python" next to the running executable.
		std::filesystem::path RuntimeDirectory;
	};

	/// A field of a script class: an attribute of the class whose type annotation is of a kind
	/// that scene files hold, which every entity can give a value of its own (see
	/// ScriptComponent::Fields).
	struct ScriptField
	{
		std::string Name;
		ScriptFieldType Type = ScriptFieldType::Float;
		/// The value the class gives the field. A field that the class only annotates starts
		/// out as nothing: false, 0, the empty string, a vector of zeros or no entity.
		ScriptFieldValue Default;
	};

	/// Runs the Python interpreter that the scripts of games are written for (see
	/// ScriptComponent and SceneScripts), with the module strata, through which they use the
	/// engine.
	///
	/// The interpreter keeps to itself: it uses the runtime that comes with the engine and
	/// none of the Python installations of the system, does not read the environment, and
	/// reads and writes text as UTF-8 on every platform. It imports the scripts of the game
	/// from its assets (see AssetManager::GetSource): "Scripts/Player.py" is the module
	/// Scripts.Player, its name spelled exactly as the file's. Nothing else is imported but
	/// the standard library, which comes first. What scripts print goes into the log,
	/// sys.stderr as errors and warnings as warnings, and no script can wait for input. The
	/// modules of the game are imported anew whenever a scene starts running while no other
	/// one runs, so that a game sees its files as they are.
	///
	/// The application starts and stops it. Everything here belongs to the thread that
	/// started it, which holds on to Python while it runs: threads that scripts start get to
	/// run only while Python code runs on it.
	class ScriptEngine
	{
	public:
		/// Starts Python. Starting it while it runs is a mistake of the caller. Returns false
		/// and logs an error when the runtime is not where the specification says or Python
		/// cannot start.
		static bool Init(const ScriptEngineSpecification& specification = {});
		/// Stops Python. The scripts of scenes that still run end first, as when their scenes
		/// stop, and those scenes run on without them. Does nothing when the engine does not
		/// run.
		static void Shutdown();
		/// Whether Python runs: after an Init that succeeded, until Shutdown.
		static bool IsInitialized();

		/// The version of the Python the engine runs, such as "3.14.10".
		static std::string GetPythonVersion();

		/// Runs Python @p code in a namespace of its own, as a console or a tool does: it sees
		/// the modules that the scripts of running scenes see, and can reach those scenes
		/// through strata.scenes(). @p name names the code in tracebacks. What it prints is in
		/// the log, and the entities it destroys are gone, when it returns. Returns false and
		/// logs the exception the code raised, with its traceback, when it did not run to its
		/// end. Running code while the engine does not run is a mistake of the caller.
		static bool Execute(std::string_view code, std::string_view name = "<code>");

		/// The fields of the class @p className of the script file @p file, as a
		/// ScriptComponent names them: those of the base classes first, each class's in the
		/// order it declares them. The file is imported if it has not been; see ReloadScripts.
		/// Returns no value and logs an error when the class cannot be imported or found, or
		/// its fields cannot be read. Attributes annotated as fields whose values are not of
		/// their kind are no fields, with a warning. Asking while the engine does not run is a
		/// mistake of the caller.
		static std::optional<std::vector<ScriptField>> GetFields(std::string_view file, std::string_view className);

		/// Forgets the modules of the game, so that they are imported anew when they are used
		/// next, by GetFields for example. A scene that starts while no other one runs does
		/// this itself. Returns false, and forgets nothing, while scenes run: their scripts
		/// keep the modules they were made of. Calling it while the engine does not run is a
		/// mistake of the caller.
		static bool ReloadScripts();
	};

}
