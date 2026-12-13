#include "stpch.h"
#include "Strata/Scripting/ScriptEngine.h"

#include "Strata/Asset/AssetManager.h"
#include "Strata/Asset/AssetPath.h"
#include "Strata/Asset/AssetSource.h"
#include "Strata/Core/FileSystem.h"
#include "Strata/Scripting/ScriptGlue.h"
#include "Strata/Scripting/ScriptRun.h"

#include <pybind11/embed.h>

#include <algorithm>
#include <array>
#include <map>
#include <string_view>
#include <thread>
#include <vector>

// Made by PYBIND11_MODULE in ScriptModule.cpp.
extern "C" PyObject* PyInit_strata();

namespace Strata {

	namespace {

		// Modules that the Python of Linux and macOS has compiled into itself, which the build
		// leaves out where they are files (StrataPythonRuntime.cmake): the internals of CPython
		// that its tests use, terminals and line editing. Games have the same standard library
		// everywhere.
		constexpr std::array<std::string_view, 5> c_LeftOutBuiltinModules = { "_testinternalcapi", "_xxtestfuzz", "_curses", "_curses_panel", "readline" };

		// The table of the built-in modules of Python while it runs, without those.
		std::vector<_inittab> s_BuiltinModules;

		struct ScriptEngineData
		{
			std::thread::id Thread;
			py::module_ Module;
			// traceback.format_exception
			py::object FormatException;
			// The runs that are going, by their numbers, which grow in the order they began.
			std::map<uint64_t, ScriptRun*> Runs;
		};

		Scope<ScriptEngineData> s_Data;
		// Run numbers are never used twice, so that what scripts hold of an ended run stays
		// ended.
		uint64_t s_NextRunID = 1;

		// Adds a directory to the places Python imports modules from.
		PyStatus AppendSearchPath(PyConfig& config, const std::filesystem::path& directory)
		{
#ifdef ST_PLATFORM_WINDOWS
			return PyWideStringList_Append(&config.module_search_paths, directory.c_str());
#else
			wchar_t* wide = Py_DecodeLocale(directory.c_str(), nullptr);
			if (!wide)
				return PyStatus_Error("a path of the runtime cannot be decoded");

			const PyStatus status = PyWideStringList_Append(&config.module_search_paths, wide);
			PyMem_RawFree(wide);
			return status;
#endif
		}

		// Has Python forget the modules of the game.
		void Purge()
		{
			try
			{
				s_Data->Module.attr("_purge")();
			}
			catch (const py::error_already_set& error)
			{
				ST_CORE_ERROR("The modules of the game cannot be imported anew:\n{0}", FormatPythonError(error));
			}
		}

		// Puts what is left of the lines that scripts printed into the log.
		void Flush()
		{
			try
			{
				s_Data->Module.attr("_flush")();
			}
			catch (const py::error_already_set& error)
			{
				ST_CORE_ERROR("What scripts printed cannot go into the log:\n{0}", FormatPythonError(error));
			}
		}

		std::optional<std::string> TryFormat(const py::error_already_set& error)
		{
			try
			{
				std::string text;
				for (const py::handle line : s_Data->FormatException(error.value()))
					text += line.cast<std::string>();

				while (!text.empty() && text.back() == '\n')
					text.pop_back();

				return text;
			}
			catch (const py::error_already_set&)
			{
				return std::nullopt;
			}
			catch (const py::cast_error&)
			{
				return std::nullopt;
			}
		}

		// The name of the module of a script file: "Scripts/Player.py" is Scripts.Player and
		// "Scripts/__init__.py" is the package Scripts. No value for a file that cannot be a
		// module.
		std::optional<std::string> GetModuleName(const std::string& path)
		{
			constexpr std::string_view extension = ".py";
			if (!path.ends_with(extension))
				return std::nullopt;

			std::vector<std::string> parts;
			const std::string_view stem = std::string_view(path).substr(0, path.size() - extension.size());
			for (size_t start = 0; start <= stem.size();)
			{
				const size_t end = std::min(stem.find('/', start), stem.size());
				parts.emplace_back(stem.substr(start, end - start));
				start = end + 1;
			}

			if (parts.back() == "__init__")
				parts.pop_back();
			if (parts.empty())
				return std::nullopt;

			const py::object isKeyword = py::module_::import("keyword").attr("iskeyword");
			std::string name;
			for (const std::string& part : parts)
			{
				const py::str text(part);
				if (!text.attr("isidentifier")().cast<bool>() || isKeyword(text).cast<bool>())
					return std::nullopt;

				if (!name.empty())
					name += '.';
				name += part;
			}

			return name;
		}

		// A field that its class gives no value starts out as nothing.
		ScriptFieldValue GetEmptyValue(ScriptFieldType type)
		{
			switch (type)
			{
				case ScriptFieldType::Bool:
					return false;
				case ScriptFieldType::Int:
					return int64_t(0);
				case ScriptFieldType::Float:
					return 0.0;
				case ScriptFieldType::String:
					return std::string();
				case ScriptFieldType::Vec2:
					return glm::vec2(0.0f);
				case ScriptFieldType::Vec3:
					return glm::vec3(0.0f);
				case ScriptFieldType::Vec4:
					return glm::vec4(0.0f);
				case ScriptFieldType::Entity:
					return UUID::Null();
			}

			ST_CORE_ASSERT(false, "Unknown kind of script field");
			return false;
		}

		// A vector of the module, or a tuple or list that its type takes, as in Vec2((1, 2));
		// nothing for any other value. The type is called rather than cast to: a cast that has
		// to make a vector of the sequence works only while a function of the module runs.
		template<typename T>
		std::optional<ScriptFieldValue> ToVector(const py::handle& value, const char* typeName)
		{
			if (py::isinstance<T>(value))
				return value.cast<T>();
			if (!py::isinstance<py::tuple>(value) && !py::isinstance<py::list>(value))
				return std::nullopt;

			try
			{
				return s_Data->Module.attr(typeName)(value).template cast<T>();
			}
			catch (const py::error_already_set&)
			{
				// The type refused the sequence, such as one of text or of the wrong length.
				return std::nullopt;
			}
		}

		// The value a class gives a field, when it is of the kind of the field: a bool is no
		// number, an int does for a float, and a sequence of numbers for a vector.
		std::optional<ScriptFieldValue> ToFieldValue(const py::handle& value, ScriptFieldType type)
		{
			PyObject* object = value.ptr();
			switch (type)
			{
				case ScriptFieldType::Bool:
					if (PyBool_Check(object))
						return object == Py_True;
					break;
				case ScriptFieldType::Int:
					if (PyLong_Check(object) && !PyBool_Check(object))
					{
						int overflow = 0;
						const long long number = PyLong_AsLongLongAndOverflow(object, &overflow);
						if (overflow == 0 && !(number == -1 && PyErr_Occurred()))
							return (int64_t)number;

						PyErr_Clear();
					}
					break;
				case ScriptFieldType::Float:
					if (PyFloat_Check(object))
						return PyFloat_AS_DOUBLE(object);
					if (PyLong_Check(object) && !PyBool_Check(object))
					{
						const double number = PyLong_AsDouble(object);
						if (!(number == -1.0 && PyErr_Occurred()))
							return number;

						PyErr_Clear();
					}
					break;
				case ScriptFieldType::String:
					if (PyUnicode_Check(object))
					{
						Py_ssize_t size = 0;
						if (const char* text = PyUnicode_AsUTF8AndSize(object, &size))
							return std::string(text, (size_t)size);

						PyErr_Clear();
					}
					break;
				case ScriptFieldType::Vec2:
					return ToVector<glm::vec2>(value, "Vec2");
				case ScriptFieldType::Vec3:
					return ToVector<glm::vec3>(value, "Vec3");
				case ScriptFieldType::Vec4:
					return ToVector<glm::vec4>(value, "Vec4");
				case ScriptFieldType::Entity:
					if (value.is_none())
						return UUID::Null();
					break;
			}

			return std::nullopt;
		}

	}

	bool ScriptEngine::Init(const ScriptEngineSpecification& specification)
	{
		ST_CORE_VERIFY(!s_Data, "The script engine runs already");
		if (s_Data)
			return false;

		if (Py_IsInitialized())
		{
			ST_CORE_ERROR("Scripts cannot run: something else in the process started Python");
			return false;
		}

		const std::filesystem::path runtime = specification.RuntimeDirectory.empty()
			? FileSystem::GetExecutableDirectory() / "python"
			: specification.RuntimeDirectory;
#ifdef ST_PLATFORM_WINDOWS
		const std::filesystem::path library = runtime / "Lib";
#else
		const std::filesystem::path library = runtime / "lib" / ("python" STRATA_PYTHON_VERSION_SHORT);
#endif
		if (!FileSystem::IsFile(library / "os.py"))
		{
			ST_CORE_ERROR("Scripts cannot run: there is no Python runtime in '{0}'", runtime);
			return false;
		}

		// Python's table of built-in modules goes back to its own whenever Python stops.
		bool registered = false;
		for (const _inittab* entry = PyImport_Inittab; entry->name; entry++)
			registered = registered || std::string_view(entry->name) == "strata";
		if (!registered && PyImport_AppendInittab("strata", &PyInit_strata) != 0)
		{
			ST_CORE_ERROR("Scripts cannot run: Python does not take the module strata");
			return false;
		}

		// Python reads the table when it starts, and when it stops puts its own back without
		// freeing this one. The table that is read from may be the last one of these.
		std::vector<_inittab> modules;
		for (const _inittab* entry = PyImport_Inittab; entry->name; entry++)
		{
			if (std::find(c_LeftOutBuiltinModules.begin(), c_LeftOutBuiltinModules.end(), entry->name) == c_LeftOutBuiltinModules.end())
				modules.push_back(*entry);
		}
		modules.push_back({ nullptr, nullptr });
		s_BuiltinModules = std::move(modules);
		PyImport_Inittab = s_BuiltinModules.data();

		PyPreConfig preconfig;
		PyPreConfig_InitIsolatedConfig(&preconfig);
		preconfig.utf8_mode = 1;
		PyStatus status = Py_PreInitialize(&preconfig);
		if (PyStatus_Exception(status))
		{
			ST_CORE_ERROR("Scripts cannot run: Python cannot be set up: {0}", status.err_msg ? status.err_msg : "no reason given");
			return false;
		}

		// Isolated: no environment variables, no user directories, no site packages. The
		// standard library is found below the home directory.
		PyConfig config;
		PyConfig_InitIsolatedConfig(&config);
		config.site_import = 0;
		config.write_bytecode = 0;
		config.install_signal_handlers = 0;
		config.parse_argv = 0;
#ifdef ST_PLATFORM_WINDOWS
		status = PyConfig_SetString(&config, &config.home, runtime.c_str());
		const std::filesystem::path extensions = runtime / "DLLs";
#else
		status = PyConfig_SetBytesString(&config, &config.home, runtime.c_str());
		const std::filesystem::path extensions = library / "lib-dynload";
#endif
		// Modules come from the standard library of the runtime and its extension modules
		// and from nowhere else. Left to search for itself, Python would also look in the
		// directory of the executable and in a zip file next to its library, ahead of the
		// modules of the game.
		config.module_search_paths_set = 1;
		for (const std::filesystem::path& directory : { library, extensions })
		{
			if (!PyStatus_Exception(status))
				status = AppendSearchPath(config, directory);
		}
		if (PyStatus_Exception(status))
		{
			PyConfig_Clear(&config);
			ST_CORE_ERROR("Scripts cannot run: Python cannot be set up: {0}", status.err_msg ? status.err_msg : "no reason given");
			return false;
		}

		try
		{
			py::initialize_interpreter(&config, 0, nullptr, false);
		}
		catch (const std::runtime_error& error)
		{
			ST_CORE_ERROR("Scripts cannot run: Python does not start: {0}", error.what());
			return false;
		}

		s_Data = CreateScope<ScriptEngineData>();
		s_Data->Thread = std::this_thread::get_id();
		bool started = true;
		try
		{
			s_Data->FormatException = py::module_::import("traceback").attr("format_exception");
			s_Data->Module = py::module_::import("strata");
			s_Data->Module.attr("_start")();
		}
		catch (const py::error_already_set& error)
		{
			ST_CORE_ERROR("Scripts cannot run: the module strata cannot be made:\n{0}", FormatPythonError(error));
			started = false;
		}

		// After the exception is gone: it holds on to Python objects.
		if (!started)
		{
			s_Data.reset();
			py::finalize_interpreter();
			return false;
		}

		ST_CORE_INFO("Scripts run on Python {0}", GetPythonVersion());
		return true;
	}

	void ScriptEngine::Shutdown()
	{
		if (!s_Data)
			return;

		ST_CORE_VERIFY(IsScriptThread(), "The script engine stops on the thread that started it");
		if (!IsScriptThread())
			return;

		for (ScriptRun* run : GetScriptRuns())
			run->Stop();

		try
		{
			s_Data->Module.attr("_stop")();
		}
		catch (const py::error_already_set& error)
		{
			ST_CORE_ERROR("Python does not stop cleanly:\n{0}", FormatPythonError(error));
		}

		// Nothing of Python may outlive it.
		s_Data.reset();
		py::finalize_interpreter();
	}

	bool ScriptEngine::IsInitialized()
	{
		return s_Data != nullptr;
	}

	std::string ScriptEngine::GetPythonVersion()
	{
		const std::string_view version = Py_GetVersion();
		return std::string(version.substr(0, version.find(' ')));
	}

	bool ScriptEngine::Execute(std::string_view code, std::string_view name)
	{
		const bool usable = IsScriptThread();
		ST_CORE_VERIFY(usable, "Python code runs while the script engine runs, on its thread");
		if (!usable)
			return false;

		bool succeeded = true;
		try
		{
			const py::str source(code.data(), code.size());
			const py::str filename(name.data(), name.size());
			s_Data->Module.attr("_remember_source")(filename, source);

			const py::module_ builtins = py::module_::import("builtins");
			const py::object compiled = builtins.attr("compile")(source, filename, "exec", 0, true);
			py::dict globals;
			globals["__name__"] = "__console__";
			builtins.attr("exec")(compiled, globals);
		}
		catch (const py::error_already_set& error)
		{
			ST_CORE_ERROR("{0} failed:\n{1}", name, FormatPythonError(error));
			succeeded = false;
		}

		Flush();
		for (ScriptRun* run : GetScriptRuns())
			run->DestroyPendingEntities();

		return succeeded;
	}

	std::optional<std::vector<ScriptField>> ScriptEngine::GetFields(std::string_view file, std::string_view className)
	{
		const bool usable = IsScriptThread();
		ST_CORE_VERIFY(usable, "Script fields are read while the script engine runs, on its thread");
		if (!usable)
			return std::nullopt;

		std::optional<ScriptClass> scriptClass = LoadScriptClass(file, className);
		if (!scriptClass)
			return std::nullopt;

		return std::move(scriptClass->Fields);
	}

	bool ScriptEngine::ReloadScripts()
	{
		const bool usable = IsScriptThread();
		ST_CORE_VERIFY(usable, "Scripts are reloaded while the script engine runs, on its thread");
		if (!usable || !s_Data->Runs.empty())
			return false;

		Purge();
		return true;
	}

	uint64_t BeginScriptRun(ScriptRun& run)
	{
		ST_CORE_ASSERT(IsScriptThread());
		if (s_Data->Runs.empty())
			Purge();

		const uint64_t id = s_NextRunID++;
		s_Data->Runs[id] = &run;
		return id;
	}

	void EndScriptRun(uint64_t runID)
	{
		if (s_Data)
			s_Data->Runs.erase(runID);
	}

	std::vector<ScriptRun*> GetScriptRuns()
	{
		std::vector<ScriptRun*> runs;
		if (!s_Data)
			return runs;

		runs.reserve(s_Data->Runs.size());
		for (const auto& [id, run] : s_Data->Runs)
			runs.push_back(run);

		return runs;
	}

	bool IsScriptThread()
	{
		return s_Data && std::this_thread::get_id() == s_Data->Thread;
	}

	void RequireScriptThread()
	{
		if (!s_Data)
			throw std::runtime_error("the script engine does not run");
		if (!IsScriptThread())
			throw std::runtime_error("strata is used on the thread of the script engine only");
	}

	ScriptRun* FindScriptRun(uint64_t runID)
	{
		RequireScriptThread();
		const auto found = s_Data->Runs.find(runID);
		return found != s_Data->Runs.end() ? found->second : nullptr;
	}

	ScriptRun& ResolveRun(uint64_t runID)
	{
		ScriptRun* run = FindScriptRun(runID);
		if (!run)
			throw std::runtime_error("the scene no longer runs");

		return *run;
	}

	Entity ResolveEntity(const ScriptEntity& entity)
	{
		ResolveRun(entity.RunID);
		if (!entity.Handle.IsValid())
			throw std::runtime_error("the entity was destroyed");

		return entity.Handle;
	}

	py::module_& GetScriptModule()
	{
		ST_CORE_ASSERT(s_Data, "The script engine does not run");
		return s_Data->Module;
	}

	std::optional<ScriptClass> LoadScriptClass(std::string_view file, std::string_view className)
	{
		const Ref<AssetSource>& source = AssetManager::GetSource();
		if (!source)
		{
			ST_CORE_ERROR("The script '{0}' cannot be loaded: no project is open", file);
			return std::nullopt;
		}

		const std::string path = source->GetCanonicalPath(file);
		if (path.empty())
		{
			ST_CORE_ERROR("The script file '{0}' does not exist", file);
			return std::nullopt;
		}

		const std::string name(className);
		try
		{
			const std::optional<std::string> moduleName = GetModuleName(path);
			if (!moduleName)
			{
				ST_CORE_ERROR("The script file '{0}' cannot be a module: its name has to end in .py, and its own name and those of its directories have to be Python names", path);
				return std::nullopt;
			}

			const py::object module = py::module_::import("importlib").attr("import_module")(*moduleName);
			const py::object loader = py::getattr(py::getattr(module, "__spec__", py::none()), "loader", py::none());
			const bool fromFile = py::isinstance(loader, s_Data->Module.attr("_AssetLoader"))
				&& py::object(loader.attr("path")).equal(py::str(path));
			if (!fromFile)
			{
				ST_CORE_ERROR("The script file '{0}' cannot be imported: its module {1} is another one, {2}", path, *moduleName,
					py::repr(module).cast<std::string>());
				return std::nullopt;
			}

			const py::object type = py::getattr(module, name.c_str(), py::none());
			if (type.is_none())
			{
				ST_CORE_ERROR("The script file '{0}' has no class {1}", path, name);
				return std::nullopt;
			}

			const py::object issubclass = py::module_::import("builtins").attr("issubclass");
			if (!PyType_Check(type.ptr()) || !issubclass(type, s_Data->Module.attr("Script")).cast<bool>())
			{
				ST_CORE_ERROR("{1} of the script file '{0}' is not a class derived from strata.Script", path, name);
				return std::nullopt;
			}

			std::optional<std::vector<ScriptField>> fields = ReadScriptFields(type, path, name);
			if (!fields)
				return std::nullopt;

			return ScriptClass{ type, std::move(*fields) };
		}
		catch (const py::error_already_set& error)
		{
			ST_CORE_ERROR("The script file '{0}' cannot be imported:\n{1}", path, FormatPythonError(error));
			return std::nullopt;
		}
	}

	std::optional<std::vector<ScriptField>> ReadScriptFields(const py::handle& scriptClass, std::string_view file, std::string_view className)
	{
		std::vector<ScriptField> fields;
		try
		{
			const py::object missing = s_Data->Module.attr("_MISSING");
			for (const py::handle entry : s_Data->Module.attr("_fields")(scriptClass))
			{
				const py::tuple declared = entry.cast<py::tuple>();
				const std::string kind = declared[1].cast<std::string>();
				const auto type = std::find_if(std::begin(ScriptFieldTypeNames), std::end(ScriptFieldTypeNames), [&kind](const auto& name)
				{
					return name.second == kind;
				});
				ST_CORE_ASSERT(type != std::end(ScriptFieldTypeNames), "strata._fields names a kind of field that does not exist");

				ScriptField field;
				field.Name = declared[0].cast<std::string>();
				field.Type = type->first;

				const py::object value = declared[2];
				if (value.is(missing))
				{
					field.Default = GetEmptyValue(field.Type);
				}
				else if (std::optional<ScriptFieldValue> converted = ToFieldValue(value, field.Type))
				{
					field.Default = std::move(*converted);
				}
				else
				{
					ST_CORE_WARN("{0}.{1} of the script file '{2}' is annotated as {3}, but its value {4} is not one: it is no field",
						className, field.Name, file, kind, py::repr(value).cast<std::string>());
					continue;
				}

				fields.push_back(std::move(field));
			}
		}
		catch (const py::error_already_set& error)
		{
			ST_CORE_ERROR("The fields of {0} of the script file '{1}' cannot be read:\n{2}", className, file, FormatPythonError(error));
			return std::nullopt;
		}

		return fields;
	}

	std::pair<std::string, std::string> GetScriptName(const py::handle& scriptClass)
	{
		const py::object issubclass = py::module_::import("builtins").attr("issubclass");
		if (!PyType_Check(scriptClass.ptr()) || !issubclass(scriptClass, s_Data->Module.attr("Script")).cast<bool>())
			throw py::type_error(fmt::format("a script is a class derived from strata.Script, not {0}", py::repr(scriptClass).cast<std::string>()));

		const std::string name = scriptClass.attr("__name__").cast<std::string>();
		const py::object module = py::module_::import("sys").attr("modules").attr("get")(scriptClass.attr("__module__"));
		const py::object loader = py::getattr(py::getattr(module, "__spec__", py::none()), "loader", py::none());
		if (!py::isinstance(loader, s_Data->Module.attr("_AssetLoader")) || loader.attr("path").is_none())
			throw py::value_error(fmt::format("the script {0} is not defined in a script file of the game", name));
		if (!scriptClass.attr("__qualname__").equal(scriptClass.attr("__name__")) || !py::getattr(module, name.c_str(), py::none()).is(scriptClass))
			throw py::value_error(fmt::format("the script {0} is not defined at the top of its file", name));

		return { loader.attr("path").cast<std::string>(), name };
	}

	std::string ToAssetPath(const std::string& path)
	{
		std::string normalized = AssetPath::Normalize(path);
		if (normalized.empty())
			throw py::value_error(fmt::format("'{0}' is not an asset path", path));

		return normalized;
	}

	std::string FormatPythonError(const py::error_already_set& error)
	{
		if (s_Data && s_Data->FormatException)
		{
			if (std::optional<std::string> text = TryFormat(error))
				return std::move(*text);
		}

		return error.what();
	}

}
