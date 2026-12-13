#include "stpch.h"
#include "Strata/Game/GameExporter.h"

#include "Strata/Asset/AssetPack.h"
#include "Strata/Asset/AssetPath.h"
#include "Strata/Asset/AssetSource.h"
#include "Strata/Core/FileSystem.h"
#include "Strata/Project/Project.h"
#include "Strata/Scene/Scene.h"
#include "Strata/Scene/SceneSerializer.h"

#include <span>
#include <string>

namespace Strata {

	namespace {

		// Whether @p path is @p directory or lies inside it, once both are absolute and
		// normal, and links are followed as far as the paths exist.
		bool IsWithin(const std::filesystem::path& path, const std::filesystem::path& directory)
		{
			std::error_code error;
			const std::filesystem::path relative = std::filesystem::relative(path, directory, error);
			return !error && !relative.empty() && *relative.begin() != "..";
		}

		// Whether the start scene of a project is there and can be loaded, so that the game
		// can start. Logs an error when it cannot.
		bool CanStart(const ProjectSpecification& settings, AssetSource& source)
		{
			if (settings.StartScene.empty())
			{
				ST_CORE_ERROR("The game '{0}' cannot be exported: its project names no start scene", settings.Name);
				return false;
			}

			if (!source.Exists(settings.StartScene))
			{
				ST_CORE_ERROR("The game '{0}' cannot be exported: its start scene '{1}' does not exist", settings.Name, settings.StartScene);
				return false;
			}

			const std::optional<std::string> text = source.ReadText(settings.StartScene);
			return text && SceneSerializer::Deserialize(*text, source.GetCanonicalPath(settings.StartScene)) != nullptr;
		}

		// Whether the executable of a game, called @p executable, would take the place of
		// something else that games are made of: a file of the runtime or the asset pack.
		// Names are compared without regard to case, as some file systems compare them.
		bool IsTakenName(const std::filesystem::path& runtimeDirectory, std::string_view executable)
		{
			if (AssetPath::Equals(executable, Project::PackFileName))
				return true;

			const std::string runtime = GameExporter::GetExecutableName(GameExporter::RuntimeName);
			std::error_code error;
			for (std::filesystem::directory_iterator entry(runtimeDirectory, error), end; !error && entry != end; entry.increment(error))
			{
				const std::string name = FileSystem::ToString(entry->path().filename());
				if (AssetPath::Equals(name, executable) && !AssetPath::Equals(name, runtime))
					return true;
			}
			return false;
		}

		// Puts the game together in @p directory, which does not exist yet.
		bool WriteGame(const Project& project, const std::filesystem::path& runtimeDirectory, const std::filesystem::path& directory)
		{
			if (!FileSystem::Copy(runtimeDirectory, directory))
				return false;

			const std::string runtimeName = GameExporter::GetExecutableName(GameExporter::RuntimeName);
			const std::string gameName = GameExporter::GetExecutableName(project.GetSpecification().Name);
			if (!FileSystem::Move(directory / FileSystem::ToPath(runtimeName), directory / FileSystem::ToPath(gameName)))
				return false;

			AssetPackWriter pack;
			const Ref<AssetSource>& source = project.GetAssetSource();
			for (const std::string& path : source->List())
			{
				if (!pack.AddFile(path, project.GetAssetDirectory() / FileSystem::ToPath(path)))
					return false;
			}

			const std::string settings = project.Serialize();
			if (!pack.AddData(Project::PackedSettingsPath, std::span((const uint8_t*)settings.data(), settings.size())))
				return false;

			return pack.Write(directory / FileSystem::ToPath(Project::PackFileName));
		}

	}

	std::string GameExporter::GetExecutableName(std::string_view name)
	{
		std::string file(name);
#ifdef ST_PLATFORM_WINDOWS
		file += ".exe";
#endif
		return file;
	}

	bool GameExporter::Export(const Project& project, const GameExportSpecification& specification)
	{
		ST_CORE_VERIFY(!specification.OutputDirectory.empty(), "A game cannot be exported without a directory to export it into");

		const ProjectSpecification& settings = project.GetSpecification();
		if (project.IsPacked())
		{
			ST_CORE_ERROR("The game '{0}' cannot be exported: it has been exported already", settings.Name);
			return false;
		}

		if (!Project::IsValidName(settings.Name))
		{
			ST_CORE_ERROR("The game '{0}' cannot be exported: its name cannot be the name of its executable on every platform", settings.Name);
			return false;
		}

		// Files that were added since the project was opened are part of the game too.
		AssetSource& source = *project.GetAssetSource();
		source.Refresh();
		if (!CanStart(settings, source))
			return false;

		const std::filesystem::path runtimeDirectory = specification.RuntimeDirectory.empty() ? FileSystem::GetExecutableDirectory() / "Runtime" : specification.RuntimeDirectory;
		if (!FileSystem::IsFile(runtimeDirectory / FileSystem::ToPath(GetExecutableName(RuntimeName))))
		{
			ST_CORE_ERROR("The game '{0}' cannot be exported: '{1}' holds no runtime", settings.Name, runtimeDirectory);
			return false;
		}

		if (IsTakenName(runtimeDirectory, GetExecutableName(settings.Name)))
		{
			ST_CORE_ERROR("The game '{0}' cannot be exported: its executable would have the name of another file of the game", settings.Name);
			return false;
		}

		std::filesystem::path output = std::filesystem::absolute(specification.OutputDirectory).lexically_normal();
		if (!output.has_filename())
			output = output.parent_path();
		if (!output.has_filename() || output == output.root_path())
		{
			ST_CORE_ERROR("The game '{0}' cannot be exported into '{1}': a game needs a directory of its own", settings.Name, specification.OutputDirectory);
			return false;
		}

		// The directory is replaced as a whole: it must not hold what the game is made of.
		const std::filesystem::path& assetDirectory = project.GetAssetDirectory();
		if (IsWithin(output, assetDirectory) || IsWithin(assetDirectory, output) || IsWithin(project.GetProjectDirectory(), output) || IsWithin(output, runtimeDirectory) || IsWithin(runtimeDirectory, output))
		{
			ST_CORE_ERROR("The game '{0}' cannot be exported into '{1}': the directory overlaps with the project or the runtime", settings.Name, output);
			return false;
		}

		if (FileSystem::Exists(output))
		{
			std::error_code error;
			if (!FileSystem::IsDirectory(output))
			{
				ST_CORE_ERROR("The game '{0}' cannot be exported into '{1}': it is a file", settings.Name, output);
				return false;
			}

			if (!std::filesystem::is_empty(output, error) && !FileSystem::IsFile(output / FileSystem::ToPath(Project::PackFileName)))
			{
				ST_CORE_ERROR("The game '{0}' cannot be exported into '{1}': the directory holds files, and they are not those of an exported game", settings.Name, output);
				return false;
			}
		}

		// The game is put together next to where it goes. Only once it is complete does it take
		// the place of a game that was exported there before, which is first moved aside as a
		// whole: where files that are in use cannot be moved, as on Windows, a game that runs
		// is left as it is.
		const std::filesystem::path parent = output.parent_path();
		const std::string directoryName = FileSystem::ToString(output.filename());
		const std::filesystem::path staging = parent / FileSystem::ToPath("." + directoryName + ".exporting");
		const std::filesystem::path previous = parent / FileSystem::ToPath("." + directoryName + ".previous");
		if (!FileSystem::Remove(staging) || !FileSystem::Remove(previous))
			return false;

		if (!WriteGame(project, runtimeDirectory, staging))
		{
			FileSystem::Remove(staging);
			return false;
		}

		const bool replacing = FileSystem::Exists(output);
		if (replacing && !FileSystem::Move(output, previous))
		{
			FileSystem::Remove(staging);
			return false;
		}

		if (!FileSystem::Move(staging, output))
		{
			if (replacing)
				FileSystem::Move(previous, output);
			FileSystem::Remove(staging);
			return false;
		}

		if (replacing)
			FileSystem::Remove(previous);

		ST_CORE_INFO("Exported the game '{0}' into '{1}'", settings.Name, output);
		return true;
	}

}
