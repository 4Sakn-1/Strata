#include "Game/GameTestUtils.h"
#include "TestUtils.h"

#include <Strata/Asset/AssetSource.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Game/GameExporter.h>
#include <Strata/Project/Project.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Names = std::vector<std::string>;

	// A runtime directory like the one the build makes, with files that stand for the real ones.
	std::filesystem::path CreateRuntime(const std::string& name)
	{
		const std::filesystem::path directory = CreateCleanDirectory(name);
		REQUIRE(FileSystem::WriteFileText(directory / FileSystem::ToPath(GameExporter::GetExecutableName(GameExporter::RuntimeName)), "runtime"));
		REQUIRE(FileSystem::WriteFileText(directory / "python" / "Lib" / "os.py", "standard library"));
		REQUIRE(FileSystem::WriteFileText(directory / "THIRD_PARTY_NOTICES.txt", "notices"));
		return directory;
	}

	// A project named "Space Game" with a start scene, a texture with import settings and a
	// script. The files are written after the project is created, as they are while a game is
	// made.
	Ref<Project> CreateProject(const std::filesystem::path& directory)
	{
		const Ref<Project> project = Project::Create(directory, "Space Game");
		REQUIRE(project);

		WriteProjectFile(*project, "Scenes/Main.stscene", SerializeScriptedScene("Player", "Scripts/Player.py", "Player"));
		WriteProjectFile(*project, "Textures/Player.png", "pixels");
		WriteProjectFile(*project, "Textures/Player.png.meta", "{ \"Version\": 1 }");
		WriteProjectFile(*project, "Scripts/Player.py", "from strata import Script\n\nclass Player(Script):\n    pass\n");
		project->GetSpecification().StartScene = "Scenes/Main.stscene";
		return project;
	}

	// The names in a directory, sorted.
	Names ListNames(const std::filesystem::path& directory)
	{
		Names names;
		for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(directory))
			names.push_back(FileSystem::ToString(entry.path().filename()));
		std::sort(names.begin(), names.end());
		return names;
	}

	std::string ReadText(const std::filesystem::path& file)
	{
		const std::optional<std::string> text = FileSystem::ReadFileText(file);
		return text ? *text : std::string("<cannot be read>");
	}

	// Checks that the pack of an exported game holds the files of @p project and its settings.
	void CheckPack(const std::filesystem::path& packFile, const Project& project)
	{
		const Ref<Project> packed = Project::LoadPacked(packFile);
		REQUIRE(packed);
		CHECK(packed->Serialize() == project.Serialize());

		const Ref<AssetSource>& source = packed->GetAssetSource();
		Names expected = project.GetAssetSource()->List();
		expected.insert(expected.begin(), std::string(Project::PackedSettingsPath));
		CHECK(source->List() == expected);

		for (const std::string& path : project.GetAssetSource()->List())
		{
			INFO("The asset is '" << path << "'");
			CHECK(source->ReadText(path) == project.GetAssetSource()->ReadText(path));
		}
	}

}

TEST_CASE("Games are exported with their runtime and every asset of their project", "[game][exporter]")
{
	const std::filesystem::path directory = CreateCleanDirectory("GameExporter-Export");
	const std::filesystem::path runtime = CreateRuntime("GameExporter-Export-Runtime");
	const Ref<Project> project = CreateProject(directory / "Project");
	const std::filesystem::path output = directory / "Builds" / "Space Game";

	const ScopedErrorCounter errors;
	REQUIRE(GameExporter::Export(*project, { output, runtime }));
	CHECK(errors.GetErrorCount() == 0);

	// The runtime under the name of the game, the files it brings and the pack.
	const std::string executable = GameExporter::GetExecutableName("Space Game");
	Names expected = { executable, std::string(Project::PackFileName), "THIRD_PARTY_NOTICES.txt", "python" };
	std::sort(expected.begin(), expected.end());
	CHECK(ListNames(output) == expected);
	CHECK(ReadText(output / FileSystem::ToPath(executable)) == "runtime");
	CHECK(ReadText(output / "python" / "Lib" / "os.py") == "standard library");
	CHECK(ReadText(output / "THIRD_PARTY_NOTICES.txt") == "notices");

	// Nothing is left behind next to the game, and the runtime is as it was.
	CHECK(ListNames(output.parent_path()) == Names{ "Space Game" });
	CHECK(FileSystem::IsFile(runtime / FileSystem::ToPath(GameExporter::GetExecutableName(GameExporter::RuntimeName))));

	CheckPack(output / FileSystem::ToPath(Project::PackFileName), *project);

	// Import settings go with the files they are for.
	const Ref<AssetSource> pack = AssetSource::OpenPack(output / FileSystem::ToPath(Project::PackFileName));
	REQUIRE(pack);
	CHECK(pack->ReadText("Textures/Player.png.meta") == "{ \"Version\": 1 }");
}

TEST_CASE("Exporting a game again replaces the game that was exported", "[game][exporter]")
{
	const std::filesystem::path directory = CreateCleanDirectory("GameExporter-Again");
	const std::filesystem::path runtime = CreateRuntime("GameExporter-Again-Runtime");
	const Ref<Project> project = CreateProject(directory / "Project");
	const std::filesystem::path output = directory / "Space Game";
	REQUIRE(GameExporter::Export(*project, { output, runtime }));

	// The game is replaced as a whole, with what is in it now.
	REQUIRE(FileSystem::WriteFileText(output / "Saves" / "Slot 1.sav", "progress"));
	WriteProjectFile(*project, "Textures/Player.png", "new pixels");
	WriteProjectFile(*project, "Textures/Enemy.png", "enemy pixels");
	REQUIRE(FileSystem::WriteFileText(runtime / "THIRD_PARTY_NOTICES.txt", "new notices"));

	const ScopedErrorCounter errors;
	REQUIRE(GameExporter::Export(*project, { output, runtime }));
	CHECK(errors.GetErrorCount() == 0);

	CHECK_FALSE(FileSystem::Exists(output / "Saves"));
	CHECK(ReadText(output / "THIRD_PARTY_NOTICES.txt") == "new notices");
	CHECK(ListNames(directory) == Names{ "Project", "Space Game" });
	CheckPack(output / FileSystem::ToPath(Project::PackFileName), *project);

	// An empty directory takes a game too.
	const std::filesystem::path empty = directory / "Empty";
	REQUIRE(FileSystem::CreateDirectories(empty));
	CHECK(GameExporter::Export(*project, { empty, runtime }));
	CHECK(FileSystem::IsFile(empty / FileSystem::ToPath(Project::PackFileName)));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Games are only exported into directories of their own", "[game][exporter]")
{
	const std::filesystem::path directory = CreateCleanDirectory("GameExporter-Directory");
	const std::filesystem::path runtime = CreateRuntime("GameExporter-Directory-Runtime");
	const Ref<Project> project = CreateProject(directory / "Project");

	SECTION("not into one that holds other files")
	{
		const std::filesystem::path output = directory / "Documents";
		REQUIRE(FileSystem::WriteFileText(output / "Letter.txt", "Dear player"));

		const ScopedErrorCounter errors;
		CHECK_FALSE(GameExporter::Export(*project, { output, runtime }));
		CHECK(errors.GetErrorCount() == 1);
		CHECK(ListNames(output) == Names{ "Letter.txt" });
	}

	SECTION("not into a file")
	{
		const std::filesystem::path output = directory / "Game.txt";
		REQUIRE(FileSystem::WriteFileText(output, "text"));

		const ScopedErrorCounter errors;
		CHECK_FALSE(GameExporter::Export(*project, { output, runtime }));
		CHECK(errors.GetErrorCount() == 1);
		CHECK(ReadText(output) == "text");
	}

	SECTION("not into the root of a drive")
	{
		const ScopedErrorCounter errors;
		CHECK_FALSE(GameExporter::Export(*project, { directory.root_path(), runtime }));
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("not into the project or the runtime, nor into a directory that holds them")
	{
		const std::filesystem::path outputs[] = {
			project->GetAssetDirectory(),
			project->GetAssetDirectory() / "Build",
			project->GetProjectDirectory(),
			directory,
			runtime,
			runtime / "Game",
			runtime.parent_path(),
		};

		for (const std::filesystem::path& output : outputs)
		{
			INFO("The directory is '" << FileSystem::ToString(output) << "'");
			const bool existed = FileSystem::Exists(output);

			const ScopedErrorCounter errors;
			CHECK_FALSE(GameExporter::Export(*project, { output, runtime }));
			CHECK(errors.GetErrorCount() == 1);
			CHECK(FileSystem::Exists(output) == existed);
		}
	}

	// Nothing was written into the project or the runtime either.
	CHECK(ListNames(project->GetProjectDirectory()) == Names{ "Assets", "Space Game.stproj" });
	Names runtimeNames = { GameExporter::GetExecutableName(GameExporter::RuntimeName), "THIRD_PARTY_NOTICES.txt", "python" };
	std::sort(runtimeNames.begin(), runtimeNames.end());
	CHECK(ListNames(runtime) == runtimeNames);
}

TEST_CASE("Games that cannot be played are not exported", "[game][exporter]")
{
	const std::filesystem::path directory = CreateCleanDirectory("GameExporter-Refused");
	std::filesystem::path runtime = CreateRuntime("GameExporter-Refused-Runtime");
	Ref<Project> project = CreateProject(directory / "Project");
	const std::filesystem::path output = directory / "Game";

	SECTION("without a start scene")
	{
		project->GetSpecification().StartScene.clear();
	}

	SECTION("with a start scene that does not exist")
	{
		project->GetSpecification().StartScene = "Scenes/Missing.stscene";
	}

	SECTION("with a start scene that cannot be loaded")
	{
		WriteProjectFile(*project, "Scenes/Main.stscene", "{ \"Version\": 1, \"Entities\": ");
	}

	SECTION("with a name that cannot be the name of a file")
	{
		project->GetSpecification().Name = "Space/Game";
	}

	SECTION("with a name that would be that of another file of the game")
	{
		REQUIRE(FileSystem::WriteFileText(runtime / FileSystem::ToPath(GameExporter::GetExecutableName("Launcher")), "another program"));
		project->GetSpecification().Name = "launcher";
	}

	SECTION("from a runtime directory without the runtime")
	{
		runtime = CreateCleanDirectory("GameExporter-Refused-NoRuntime");
	}

	SECTION("once it has been exported")
	{
		REQUIRE(GameExporter::Export(*project, { directory / "Exported", runtime }));
		project = Project::LoadPacked(directory / "Exported" / FileSystem::ToPath(Project::PackFileName));
		REQUIRE(project);
	}

	const ScopedErrorCounter errors;
	CHECK_FALSE(GameExporter::Export(*project, { output, runtime }));
	CHECK(errors.GetErrorCount() == 1);
	CHECK_FALSE(FileSystem::Exists(output));
}

TEST_CASE("Games are exported into a directory that is named", "[game][exporter]")
{
	const std::filesystem::path directory = CreateCleanDirectory("GameExporter-NoDirectory");
	const Ref<Project> project = CreateProject(directory / "Project");
	CHECK_THROWS_AS(GameExporter::Export(*project, {}), AssertionException);
}

TEST_CASE("A game is replaced only once nothing uses it, where the system needs that", "[game][exporter]")
{
	const std::filesystem::path directory = CreateCleanDirectory("GameExporter-InUse");
	const std::filesystem::path runtime = CreateRuntime("GameExporter-InUse-Runtime");
	const Ref<Project> project = CreateProject(directory / "Project");
	const std::filesystem::path output = directory / "Space Game";
	REQUIRE(GameExporter::Export(*project, { output, runtime }));
	REQUIRE(FileSystem::WriteFileText(runtime / "THIRD_PARTY_NOTICES.txt", "new notices"));

	// A file of the game is open, as the files of a game are while it runs.
	std::ifstream open(output / "THIRD_PARTY_NOTICES.txt");
	REQUIRE(open.is_open());

	const ScopedErrorCounter errors;
#ifdef ST_PLATFORM_WINDOWS
	// Windows moves no directory that holds a file in use: the game stays as it was.
	CHECK_FALSE(GameExporter::Export(*project, { output, runtime }));
	CHECK(errors.GetErrorCount() == 1);
	open.close();
	CHECK(ReadText(output / "THIRD_PARTY_NOTICES.txt") == "notices");
	CheckPack(output / FileSystem::ToPath(Project::PackFileName), *project);
#else
	// Other systems let the files that are in use live on while the game is replaced.
	CHECK(GameExporter::Export(*project, { output, runtime }));
	CHECK(errors.GetErrorCount() == 0);
	open.close();
	CHECK(ReadText(output / "THIRD_PARTY_NOTICES.txt") == "new notices");
#endif
	CHECK(ListNames(directory) == Names{ "Project", "Space Game" });
}
