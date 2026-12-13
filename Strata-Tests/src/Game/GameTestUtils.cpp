#include "Game/GameTestUtils.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Game/GameExporter.h>
#include <Strata/Project/Project.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>

#include <stdexcept>

namespace Strata::Tests {

	ScopedActiveProject::ScopedActiveProject(const Ref<Project>& project)
	{
		if (Project::GetActive())
			throw std::runtime_error("Another project is active already");

		Project::SetActive(project);
	}

	ScopedActiveProject::~ScopedActiveProject()
	{
		Project::SetActive(nullptr);
		AssetManager::Shutdown();
	}

	std::string SerializeScriptedScene(std::string_view entityName, std::string_view scriptPath, std::string_view className)
	{
		Scene scene;
		ScriptComponent& script = scene.CreateEntity(entityName).AddComponent<ScriptComponent>();
		script.File = scriptPath;
		script.ClassName = className;
		return SceneSerializer::Serialize(scene);
	}

	void WriteProjectFile(const Project& project, const std::string& path, std::string_view contents)
	{
		if (!FileSystem::WriteFileText(project.GetAssetDirectory() / FileSystem::ToPath(path), contents))
			throw std::runtime_error("Could not write the asset '" + path + "'");
	}

	std::filesystem::path GetRuntimeDirectory()
	{
		return FileSystem::GetExecutableDirectory() / "Runtime";
	}

	std::filesystem::path GetRuntimeExecutable()
	{
		return GetRuntimeDirectory() / FileSystem::ToPath(GameExporter::GetExecutableName(GameExporter::RuntimeName));
	}

}
