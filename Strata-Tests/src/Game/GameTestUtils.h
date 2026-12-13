#pragma once

#include <Strata/Core/Base.h>

#include <filesystem>
#include <string>
#include <string_view>

namespace Strata {

	class Project;

}

namespace Strata::Tests {

	/// Makes a project the active one while the object lives, as an application that plays
	/// it does. When the object goes, no project is active and AssetManager has forgotten
	/// everything it loaded.
	class ScopedActiveProject
	{
	public:
		/// Throws std::runtime_error when another project is active already.
		explicit ScopedActiveProject(const Ref<Project>& project);
		~ScopedActiveProject();

		ScopedActiveProject(const ScopedActiveProject&) = delete;
		ScopedActiveProject& operator=(const ScopedActiveProject&) = delete;
	};

	/// The text of a scene file with one entity, @p entityName, whose ScriptComponent names
	/// the class @p className of the script file @p scriptPath.
	std::string SerializeScriptedScene(std::string_view entityName, std::string_view scriptPath, std::string_view className);

	/// Writes a file into the asset directory of @p project, at an asset path. Throws
	/// std::runtime_error when the file cannot be written.
	void WriteProjectFile(const Project& project, const std::string& path, std::string_view contents);

	/// Where the build puts the runtime with everything it needs, and where GameExporter
	/// takes it from by default: "Runtime" next to the tests.
	std::filesystem::path GetRuntimeDirectory();
	/// StrataRuntime, which plays games, in the directory of the runtime.
	std::filesystem::path GetRuntimeExecutable();

}
