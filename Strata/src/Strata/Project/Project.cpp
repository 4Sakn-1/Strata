#include "stpch.h"
#include "Strata/Project/Project.h"

#include "Strata/Asset/AssetManager.h"
#include "Strata/Asset/AssetPath.h"
#include "Strata/Asset/TextureImporter.h"
#include "Strata/Core/FileSystem.h"
#include "Strata/Project/ProjectSerializer.h"
#include "Strata/Utils/Json.h"

namespace Strata {

	namespace {

		constexpr int c_FileVersion = 1;

		std::filesystem::path MakeAbsolute(const std::filesystem::path& path)
		{
			std::error_code error;
			const std::filesystem::path absolutePath = std::filesystem::absolute(path, error);
			return error ? path : absolutePath;
		}

	}

	Ref<Project> Project::s_ActiveProject;

	Ref<Project> Project::Create(const std::filesystem::path& directory, const std::string& name)
	{
		// The name becomes the name of the project file.
		if (!IsValidName(name))
		{
			ST_CORE_ERROR("'{0}' cannot be the name of a project: it has to work as a file name on every platform", name);
			return nullptr;
		}

		Ref<Project> project(new Project());
		project->m_Specification.Name = name;
		project->m_ProjectDirectory = MakeAbsolute(directory);
		project->m_ProjectFile = project->m_ProjectDirectory / FileSystem::ToPath(name + std::string(FileExtension));

		if (FileSystem::Exists(project->m_ProjectFile))
		{
			ST_CORE_ERROR("The project '{0}' exists already", project->m_ProjectFile);
			return nullptr;
		}

		// The directory comes first: a project file without its assets is a broken project,
		// an empty directory left behind by a failure is not.
		const std::filesystem::path assetDirectory = project->m_ProjectDirectory / FileSystem::ToPath(project->m_Specification.AssetDirectory);
		if (!FileSystem::CreateDirectories(assetDirectory) || !project->Save() || !project->OpenAssetDirectory())
			return nullptr;

		return project;
	}

	bool Project::IsValidName(std::string_view name)
	{
		return !name.empty() && name.find('/') == std::string_view::npos && AssetPath::Normalize(name) == name;
	}

	Ref<Project> Project::Load(const std::filesystem::path& projectFile)
	{
		const std::optional<std::string> text = FileSystem::ReadFileText(projectFile);
		if (!text)
		{
			ST_CORE_ERROR("Could not read the project file '{0}'", projectFile);
			return nullptr;
		}

		Ref<Project> project(new Project());
		project->m_ProjectFile = MakeAbsolute(projectFile);
		project->m_ProjectDirectory = project->m_ProjectFile.parent_path();
		project->m_Specification.Name = FileSystem::ToString(projectFile.stem());

		if (!project->Deserialize(*text, FileSystem::ToString(projectFile)) || !project->OpenAssetDirectory())
			return nullptr;

		return project;
	}

	Ref<Project> Project::LoadPacked(const std::filesystem::path& packFile)
	{
		Ref<AssetSource> source = AssetSource::OpenPack(packFile);
		if (!source)
			return nullptr;

		if (!source->Exists(PackedSettingsPath))
		{
			ST_CORE_ERROR("The asset pack '{0}' does not contain a project", packFile);
			return nullptr;
		}

		const std::optional<std::string> text = source->ReadText(PackedSettingsPath);
		if (!text)
			return nullptr;

		Ref<Project> project(new Project());
		project->m_Packed = true;
		project->m_ProjectDirectory = MakeAbsolute(packFile).parent_path();
		project->m_Specification.Name = FileSystem::ToString(packFile.stem());

		if (!project->Deserialize(*text, FileSystem::ToString(packFile)))
			return nullptr;

		project->m_AssetSource = std::move(source);
		return project;
	}

	bool Project::Save() const
	{
		if (m_Packed)
		{
			ST_CORE_ERROR("The project '{0}' is part of an exported game and cannot be saved", m_Specification.Name);
			return false;
		}

		return FileSystem::WriteFileText(m_ProjectFile, Serialize());
	}

	std::string Project::Serialize() const
	{
		Json root;
		root["Version"] = c_FileVersion;
		root.update(ProjectSerializer::SerializeSpecification(m_Specification));
		return JsonUtils::ToString(root);
	}

	void Project::SetActive(const Ref<Project>& project)
	{
		s_ActiveProject = project;

		TextureImporter::SetDefaultFilter(project ? project->m_Specification.DefaultTextureFilter : TextureFilter::Linear);
		AssetManager::SetSource(project ? project->m_AssetSource : nullptr);
	}

	bool Project::OpenAssetDirectory()
	{
		m_AssetDirectory = m_ProjectDirectory / FileSystem::ToPath(m_Specification.AssetDirectory);
		m_AssetSource = AssetSource::OpenDirectory(m_AssetDirectory);
		return m_AssetSource != nullptr;
	}

	bool Project::Deserialize(std::string_view text, const std::string& name)
	{
		Json root;
		if (!JsonUtils::ParseFile(text, "project", name, c_FileVersion, root))
			return false;

		const JsonContext context(name);

		// Everything a project file does not mention keeps its default, and a game without a
		// name is named after its project file.
		ProjectSpecification specification;
		specification.Name = m_Specification.Name;
		if (!ProjectSerializer::DeserializeSpecification(root, specification))
		{
			ST_CORE_ERROR("The project file '{0}' names the asset directory '{1}', which is not a directory inside the project directory", name, JsonUtils::GetString(root, "AssetDirectory"));
			return false;
		}

		m_Specification = std::move(specification);
		return true;
	}

}
