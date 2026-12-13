#include "Game/GameTestUtils.h"
#include "TestUtils.h"

#include <Editor/ProjectFiles.h>
#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetPack.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Project/Project.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// A project that is active while the object lives, with the files @p files (asset paths,
	// each holding its own path as text) in its asset directory.
	class FilesProject
	{
	public:
		FilesProject(const std::string& directory, const std::vector<std::string>& files)
		{
			// Opened once the files are there, which its asset source finds then.
			const Ref<Project> created = Project::Create(CreateCleanDirectory(directory), "Files");
			REQUIRE(created);
			m_Project = created;
			for (const std::string& file : files)
				Write(file);
			m_Project = Project::Load(created->GetProjectFile());
			REQUIRE(m_Project);
			m_Active.emplace(m_Project);
		}

		std::filesystem::path GetDiskPath(std::string_view path) const
		{
			return m_Project->GetAssetDirectory() / FileSystem::ToPath(path);
		}

		// The directory of the project, which holds its asset directory.
		std::filesystem::path GetProjectDirectory() const
		{
			return m_Project->GetProjectDirectory();
		}

		void Write(std::string_view path) const
		{
			const std::filesystem::path file = GetDiskPath(path);
			REQUIRE(FileSystem::CreateDirectories(file.parent_path()));
			REQUIRE(FileSystem::WriteFileText(file, path));
		}

		// What the file at @p path on disk holds, or "missing".
		std::string Read(std::string_view path) const
		{
			return FileSystem::ReadFileText(GetDiskPath(path)).value_or("missing");
		}

		bool IsOnDisk(std::string_view path) const
		{
			return FileSystem::Exists(GetDiskPath(path));
		}
	private:
		Ref<Project> m_Project;
		std::optional<ScopedActiveProject> m_Active;
	};

	std::vector<std::string> ListPaths(std::string_view folder)
	{
		std::vector<std::string> paths;
		for (const ProjectFiles::Entry& entry : ProjectFiles::List(folder))
			paths.push_back(entry.IsFolder ? entry.Path + "/" : entry.Path);
		return paths;
	}

	std::span<const uint8_t> AsBytes(std::string_view text)
	{
		return std::span<const uint8_t>((const uint8_t*)text.data(), text.size());
	}

}

TEST_CASE("The files of a project list folders first and hide what assets do not show", "[editor][files]")
{
	const FilesProject project("ProjectFiles-List", {
		"b.png", "A.png", "a.png.meta", "Zebra/z.txt", "alpha/x.txt", ".hidden", ".git/config",
		"__pycache__/x.pyc", "Scripts/Player.py", "Scripts/Deep/Down/File.txt" });
	REQUIRE(FileSystem::CreateDirectories(project.GetDiskPath("Empty")));

	CHECK(ListPaths("") == std::vector<std::string>{ "alpha/", "Empty/", "Scripts/", "Zebra/", "A.png", "b.png" });
	CHECK(ListPaths(".") == ListPaths(""));
	CHECK(ListPaths("scripts") == std::vector<std::string>{ "Scripts/Deep/", "Scripts/Player.py" });
	CHECK(ListPaths("SCRIPTS\\deep") == std::vector<std::string>{ "Scripts/Deep/Down/" });
	CHECK(ListPaths("Empty").empty());

	const std::vector<ProjectFiles::Entry> entries = ProjectFiles::List("Scripts");
	REQUIRE(entries.size() == 2);
	CHECK(entries[1].Name == "Player.py");
	CHECK_FALSE(entries[1].IsFolder);
	CHECK(entries[0].IsFolder);

	// What is not a folder lists nothing.
	CHECK(ListPaths("Missing").empty());
	CHECK(ListPaths("A.png").empty());
	CHECK(ListPaths(".git").empty());
	CHECK(ListPaths("../").empty());

	CHECK(ProjectFiles::IsFolder(""));
	CHECK(ProjectFiles::IsFolder("scripts/deep"));
	CHECK_FALSE(ProjectFiles::IsFolder("A.png"));
	CHECK_FALSE(ProjectFiles::IsFolder("Missing"));
	CHECK_FALSE(ProjectFiles::IsFolder("A.png/x"));

	CHECK(ProjectFiles::GetCanonicalPath("scripts\\PLAYER.PY") == "Scripts/Player.py");
	CHECK(ProjectFiles::GetCanonicalPath("zebra") == "Zebra");
	CHECK(ProjectFiles::GetCanonicalPath("") == "");
	CHECK(ProjectFiles::GetCanonicalPath("a.png.meta") == "");
	CHECK(ProjectFiles::GetCanonicalPath("Missing.png") == "");
}

TEST_CASE("Names of files of a project are those that asset paths can have", "[editor][files]")
{
	CHECK(ProjectFiles::IsValidName("Player.png"));
	CHECK(ProjectFiles::IsValidName("New Folder"));
	CHECK(ProjectFiles::IsValidName("\xC3\xA9t\xC3\xA9"));

	for (const std::string_view name : { "", ".", "..", ".hidden", "a/b", "a\\b", "a:b", "a?", "end.", "end ", "NUL", "con.txt", "__pycache__", "Box.png.meta", "x.META" })
	{
		INFO(name);
		CHECK_FALSE(ProjectFiles::IsValidName(name));
	}
}

TEST_CASE("New files of a project get names that nothing has", "[editor][files]")
{
	const FilesProject project("ProjectFiles-UniqueNames", { "Box.png", "box 2.png", "New Folder/x.txt" });

	CHECK(ProjectFiles::GetUniqueName("", "Ball.png") == "Ball.png");
	CHECK(ProjectFiles::GetUniqueName("", "BOX.png") == "BOX 3.png");
	CHECK(ProjectFiles::GetUniqueName("", "Box.PNG") == "Box 3.PNG");
	CHECK(ProjectFiles::GetUniqueName("", "New Folder") == "New Folder 2");
	CHECK(ProjectFiles::GetUniqueName("New Folder", "New Folder") == "New Folder");
	CHECK(ProjectFiles::GetUniqueName("Missing", "Box.png") == "Box.png");
}

TEST_CASE("Folders are created among the files of a project", "[editor][files]")
{
	const FilesProject project("ProjectFiles-CreateFolder", { "Textures/Box.png" });

	{
		const ScopedErrorCounter errors;
		CHECK(ProjectFiles::CreateFolder("", "Sounds") == "Sounds");
		CHECK(ProjectFiles::CreateFolder("textures", "Tiles") == "Textures/Tiles");
		CHECK(errors.GetErrorCount() == 0);
	}
	CHECK(ProjectFiles::IsFolder("Sounds"));
	CHECK(ProjectFiles::IsFolder("Textures/Tiles"));

	const ScopedErrorCounter errors;
	CHECK(ProjectFiles::CreateFolder("", "sounds").empty());
	CHECK(ProjectFiles::CreateFolder("Textures", "box.PNG").empty());
	CHECK(ProjectFiles::CreateFolder("Missing", "Folder").empty());
	CHECK(ProjectFiles::CreateFolder("Textures/Box.png", "Folder").empty());
	CHECK(ProjectFiles::CreateFolder("", ".hidden").empty());
	CHECK(ProjectFiles::CreateFolder("", "a/b").empty());
	CHECK(errors.GetErrorCount() == 6);
	CHECK_FALSE(project.IsOnDisk(".hidden"));
}

TEST_CASE("Files of a project are renamed with their import settings", "[editor][files]")
{
	const FilesProject project("ProjectFiles-Rename", { "Textures/Box.png", "Textures/Box.png.meta", "Textures/Ball.png", "Scripts/Player.py" });
	REQUIRE(AssetManager::Exists("Textures/Box.png"));

	SECTION("A file takes its import settings along and the assets see it at once")
	{
		const ScopedErrorCounter errors;
		CHECK(ProjectFiles::Rename("textures/box.png", "Crate.png") == "Textures/Crate.png");
		CHECK(errors.GetErrorCount() == 0);
		CHECK(project.Read("Textures/Crate.png") == "Textures/Box.png");
		CHECK(project.Read("Textures/Crate.png.meta") == "Textures/Box.png.meta");
		CHECK_FALSE(project.IsOnDisk("Textures/Box.png"));
		CHECK_FALSE(project.IsOnDisk("Textures/Box.png.meta"));
		CHECK(AssetManager::Exists("Textures/Crate.png"));
		CHECK_FALSE(AssetManager::Exists("Textures/Box.png"));
	}

	SECTION("A name may change only in case")
	{
		CHECK(ProjectFiles::Rename("Textures/Box.png", "BOX.png") == "Textures/BOX.png");
		CHECK(ProjectFiles::GetCanonicalPath("textures/box.png") == "Textures/BOX.png");
		CHECK(ProjectFiles::GetCanonicalPath("textures/box.png.meta").empty());
		CHECK(project.Read("Textures/BOX.png.meta") == "Textures/Box.png.meta");
		CHECK(ListPaths("Textures") == std::vector<std::string>{ "Textures/Ball.png", "Textures/BOX.png" });
	}

	SECTION("The same name changes nothing")
	{
		const ScopedErrorCounter errors;
		CHECK(ProjectFiles::Rename("Textures/Box.png", "Box.png") == "Textures/Box.png");
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("A folder takes everything in it along")
	{
		CHECK(ProjectFiles::Rename("Textures", "Images") == "Images");
		CHECK(project.Read("Images/Box.png.meta") == "Textures/Box.png.meta");
		CHECK(AssetManager::Exists("Images/Ball.png"));
		CHECK_FALSE(ProjectFiles::IsFolder("Textures"));
	}

	SECTION("Names that are taken or cannot be used are refused")
	{
		const ScopedErrorCounter errors;
		CHECK(ProjectFiles::Rename("Textures/Box.png", "ball.PNG").empty());
		CHECK(ProjectFiles::Rename("Textures/Box.png", "Box.png.meta").empty());
		CHECK(ProjectFiles::Rename("Textures/Box.png", "../Box.png").empty());
		CHECK(ProjectFiles::Rename("Textures/Missing.png", "Other.png").empty());
		CHECK(ProjectFiles::Rename("", "Other").empty());
		CHECK(ProjectFiles::Rename("Textures", "scripts").empty());
		CHECK(errors.GetErrorCount() == 6);
		CHECK(project.Read("Textures/Box.png") == "Textures/Box.png");
		CHECK(project.Read("Textures/Ball.png") == "Textures/Ball.png");
	}

	SECTION("Names that the disk sees alike replace nothing")
	{
		// "\xC3\x89" is the capital of "\xC3\xA9": asset paths tell them apart, file systems that
		// ignore case may not.
		project.Write("Textures/\xC3\xA9t\xC3\xA9.png");
		const ScopedErrorCounter errors;
		const std::string renamed = ProjectFiles::Rename("Textures/Ball.png", "\xC3\x89t\xC3\xA9.png");
		CHECK(project.Read("Textures/\xC3\xA9t\xC3\xA9.png") == "Textures/\xC3\xA9t\xC3\xA9.png");
		if (renamed.empty())
		{
			CHECK(errors.GetErrorCount() == 1);
			CHECK(project.Read("Textures/Ball.png") == "Textures/Ball.png");
		}
		else
		{
			CHECK(errors.GetErrorCount() == 0);
			CHECK(project.Read("Textures/\xC3\x89t\xC3\xA9.png") == "Textures/Ball.png");
		}
	}

	SECTION("Import settings that belong to no file are not taken on")
	{
		project.Write("Textures/Old.png.meta");
		const ScopedErrorCounter errors;
		CHECK(ProjectFiles::Rename("Textures/Ball.png", "Old.png").empty());
		CHECK(errors.GetErrorCount() == 1);
		CHECK(project.Read("Textures/Ball.png") == "Textures/Ball.png");

		// A folder has no import settings to be in the way of.
		CHECK(ProjectFiles::CreateFolder("Textures", "Folder") == "Textures/Folder");
		CHECK(ProjectFiles::Rename("Textures/Folder", "Old.png") == "Textures/Old.png");
	}
}

TEST_CASE("Files of a project move into other folders", "[editor][files]")
{
	const FilesProject project("ProjectFiles-Move", { "Box.png", "Box.png.meta", "Textures/Ball.png", "Textures/Tiles/Grass.png", "Other/Box.png" });

	SECTION("Files and folders move with what belongs to them")
	{
		const ScopedErrorCounter errors;
		CHECK(ProjectFiles::Move("box.png", "textures/tiles") == "Textures/Tiles/Box.png");
		CHECK(project.Read("Textures/Tiles/Box.png.meta") == "Box.png.meta");
		CHECK(ProjectFiles::Move("Textures/Tiles", "") == "Tiles");
		CHECK(project.Read("Tiles/Grass.png") == "Textures/Tiles/Grass.png");
		CHECK(AssetManager::Exists("Tiles/Box.png"));
		CHECK(ProjectFiles::Move("Tiles", ".") == "Tiles");
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("Moves that cannot be made are refused")
	{
		const ScopedErrorCounter errors;
		CHECK(ProjectFiles::Move("Box.png", "Other").empty());
		CHECK(ProjectFiles::Move("Textures", "Textures").empty());
		CHECK(ProjectFiles::Move("Textures", "Textures/Tiles").empty());
		CHECK(ProjectFiles::Move("Box.png", "Missing").empty());
		CHECK(ProjectFiles::Move("Box.png", "Textures/Ball.png").empty());
		CHECK(ProjectFiles::Move("Missing.png", "Other").empty());
		CHECK(ProjectFiles::Move("", "Other").empty());
		CHECK(errors.GetErrorCount() == 7);
		CHECK(project.Read("Box.png") == "Box.png");
		CHECK(project.Read("Other/Box.png") == "Other/Box.png");
		CHECK(ProjectFiles::IsFolder("Textures/Tiles"));
	}
}

TEST_CASE("Files of a project are deleted with their import settings", "[editor][files]")
{
	const FilesProject project("ProjectFiles-Remove", { "Box.png", "Box.png.meta", "Textures/Ball.png", "Textures/Ball.png.meta", "Textures/Deep/Grass.png" });

	{
		const ScopedErrorCounter errors;
		CHECK(ProjectFiles::Remove("BOX.png"));
		CHECK(ProjectFiles::Remove("textures"));
		CHECK(errors.GetErrorCount() == 0);
	}
	CHECK_FALSE(project.IsOnDisk("Box.png"));
	CHECK_FALSE(project.IsOnDisk("Box.png.meta"));
	CHECK_FALSE(project.IsOnDisk("Textures"));
	CHECK_FALSE(AssetManager::Exists("Textures/Deep/Grass.png"));
	CHECK(ListPaths("").empty());

	const ScopedErrorCounter errors;
	CHECK_FALSE(ProjectFiles::Remove("Box.png"));
	CHECK_FALSE(ProjectFiles::Remove(""));
	CHECK_FALSE(ProjectFiles::Remove("../"));
	CHECK(errors.GetErrorCount() == 3);
	CHECK(FileSystem::IsDirectory(project.GetDiskPath("")));
}

TEST_CASE("Files and directories of the computer are imported into a project", "[editor][files]")
{
	const FilesProject project("ProjectFiles-Import", { "Textures/Box.png", "Textures/Ball.png.meta" });
	const std::filesystem::path source = CreateCleanDirectory("ProjectFiles-Import-Source");
	const auto writeSource = [&](std::string_view path)
	{
		const std::filesystem::path file = source / FileSystem::ToPath(path);
		REQUIRE(FileSystem::CreateDirectories(file.parent_path()));
		REQUIRE(FileSystem::WriteFileText(file, std::string("source ") + std::string(path)));
	};
	for (const std::string_view path : { "Box.png", "Box.png.meta", "Ball.png", "Sounds/Beep.wav", "Sounds/Deep/Boom.wav", ".hidden" })
		writeSource(path);

	SECTION("Files come with their import settings, under names that are free")
	{
		const ScopedErrorCounter errors;
		CHECK(ProjectFiles::Import(source / "Box.png", "textures") == "Textures/Box 2.png");
		CHECK(project.Read("Textures/Box 2.png") == "source Box.png");
		CHECK(project.Read("Textures/Box 2.png.meta") == "source Box.png.meta");
		CHECK(project.Read("Textures/Box.png") == "Textures/Box.png");
		CHECK(AssetManager::Exists("Textures/Box 2.png"));

		// The settings that belong to no file are not taken on.
		CHECK(ProjectFiles::Import(source / "Ball.png", "Textures") == "Textures/Ball 2.png");
		CHECK_FALSE(project.IsOnDisk("Textures/Ball 2.png.meta"));
		CHECK(ProjectFiles::Import(source / "Ball.png", "") == "Ball.png");
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("Directories come with everything in them")
	{
		CHECK(ProjectFiles::Import(source / "Sounds", "") == "Sounds");
		CHECK(ProjectFiles::Import(source / "Sounds" / "", "") == "Sounds 2");
		CHECK(project.Read("Sounds/Deep/Boom.wav") == "source Sounds/Deep/Boom.wav");
		CHECK(project.Read("Sounds 2/Beep.wav") == "source Sounds/Beep.wav");
		CHECK(AssetManager::Exists("Sounds/Deep/Boom.wav"));
	}

	SECTION("Links in directories are left out, which could lead anywhere")
	{
		// A link back to the directory, which would be copied without end, and one to the
		// assets, which would be copied into themselves.
		if (!CreateDirectoryLink(source / "Sounds", source / "Sounds" / "Loop") || !CreateDirectoryLink(project.GetDiskPath(""), source / "Sounds" / "Deep" / "Assets"))
			SKIP("This system does not let the tests make links");

		const ScopedWarningCounter warnings;
		const ScopedErrorCounter errors;
		CHECK(ProjectFiles::Import(source / "Sounds", "") == "Sounds");
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(errors.GetErrorCount() == 0);
		CHECK(project.Read("Sounds/Deep/Boom.wav") == "source Sounds/Deep/Boom.wav");
		CHECK_FALSE(project.IsOnDisk("Sounds/Loop"));
		CHECK_FALSE(project.IsOnDisk("Sounds/Deep/Assets"));
	}

	SECTION("What cannot be imported leaves nothing behind")
	{
		const ScopedErrorCounter errors;
		CHECK(ProjectFiles::Import(source / "Missing.png", "").empty());
		CHECK(ProjectFiles::Import(source / ".hidden", "").empty());
		CHECK(ProjectFiles::Import(source / "Box.png", "Missing").empty());
		CHECK(ProjectFiles::Import(source / "Box.png", "Textures/Box.png").empty());

		// The asset directory, and the directory of the project that holds it.
		CHECK(ProjectFiles::Import(project.GetDiskPath(""), "Textures").empty());
		CHECK(ProjectFiles::Import(project.GetProjectDirectory(), "Textures").empty());
		CHECK(ProjectFiles::Import(project.GetDiskPath("Textures"), "Textures").empty());
		CHECK(errors.GetErrorCount() == 7);
		CHECK(ListPaths("") == std::vector<std::string>{ "Textures/" });
		CHECK(ListPaths("Textures") == std::vector<std::string>{ "Textures/Box.png" });
	}

	SECTION("Files of the project itself are copied")
	{
		CHECK(ProjectFiles::Import(project.GetDiskPath("Textures/Box.png"), "Textures") == "Textures/Box 2.png");
		CHECK(ProjectFiles::Import(project.GetDiskPath("Textures"), "") == "Textures 2");
		CHECK(project.Read("Textures 2/Box 2.png") == "Textures/Box.png");
	}
}

TEST_CASE("Files of a project are written, with the folders on their way", "[editor][files]")
{
	const FilesProject project("ProjectFiles-Write", { "Scripts/Player.py", "Textures/Box.png" });

	const ScopedErrorCounter errors;
	CHECK(ProjectFiles::Write("Scripts/Enemy.py", AsBytes("class Enemy: pass\n")) == "Scripts/Enemy.py");
	CHECK(project.Read("Scripts/Enemy.py") == "class Enemy: pass\n");
	CHECK(AssetManager::Exists("Scripts/Enemy.py"));

	// A file whose name differs only in case is the same file, as the disk spells it.
	CHECK(ProjectFiles::Write("scripts/player.PY", AsBytes("changed")) == "Scripts/Player.py");
	CHECK(project.Read("Scripts/Player.py") == "changed");
	CHECK(ListPaths("Scripts") == std::vector<std::string>{ "Scripts/Enemy.py", "Scripts/Player.py" });

	// Folders that are not there yet are made, those that are are taken as they are spelled.
	CHECK(ProjectFiles::Write("Levels/Deep/Grüße ✓.stscene", AsBytes("{}")) == "Levels/Deep/Grüße ✓.stscene");
	CHECK(ProjectFiles::Write("textures/Tiles/Grass.png", AsBytes("grass")) == "Textures/Tiles/Grass.png");
	CHECK(project.Read("Levels/Deep/Grüße ✓.stscene") == "{}");
	CHECK(project.Read("Textures/Tiles/Grass.png") == "grass");

	// Any bytes, and none.
	const std::vector<uint8_t> bytes = { 0, 1, 2, 0x80, 0xFF, '\n', '\r' };
	CHECK(ProjectFiles::Write("Sounds/Beep.wav", bytes) == "Sounds/Beep.wav");
	const std::optional<Buffer> written = FileSystem::ReadFileBinary(project.GetDiskPath("Sounds/Beep.wav"));
	REQUIRE(written);
	CHECK(std::vector<uint8_t>(written->Data(), written->Data() + written->Size()) == bytes);
	CHECK(ProjectFiles::Write("Empty.txt", {}) == "Empty.txt");
	CHECK(project.Read("Empty.txt").empty());
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Files of a project are written together with one look at the asset directory", "[editor][files]")
{
	const FilesProject project("ProjectFiles-Write-Together", { "Scripts/Player.py" });

	const ScopedErrorCounter errors;
	const uint64_t generation = AssetManager::GetGeneration();
	const std::vector<ProjectFiles::FileContents> files = {
		{ "scripts/player.PY", "changed" },
		{ "Scripts/.hidden", "x" },
		{ "Levels/One.stscene", "{}" }
	};
	CHECK(ProjectFiles::Write(files) == std::vector<std::string>{ "Scripts/Player.py", "", "Levels/One.stscene" });
	CHECK(errors.GetErrorCount() == 1);
	CHECK(AssetManager::GetGeneration() == generation + 1);
	CHECK(project.Read("Scripts/Player.py") == "changed");
	CHECK(project.Read("Levels/One.stscene") == "{}");
	CHECK(AssetManager::Exists("Levels/One.stscene"));

	// Without a file that could be written, the asset directory is not looked at again.
	CHECK(ProjectFiles::Write(std::vector<ProjectFiles::FileContents>{ { "../Outside.txt", "x" } }) == std::vector<std::string>{ "" });
	CHECK(ProjectFiles::Write(std::span<const ProjectFiles::FileContents>()).empty());
	CHECK(errors.GetErrorCount() == 2);
	CHECK(AssetManager::GetGeneration() == generation + 1);
	CHECK_FALSE(FileSystem::Exists(project.GetProjectDirectory() / "Outside.txt"));
}

TEST_CASE("Files of a project that cannot be written leave nothing behind", "[editor][files]")
{
	const FilesProject project("ProjectFiles-Write-Refused", { "Scripts/Player.py", "Textures/Gone.png.meta" });

	const ScopedErrorCounter errors;
	// What is no asset path, or holds names that assets cannot have.
	CHECK(ProjectFiles::Write("", AsBytes("x")).empty());
	CHECK(ProjectFiles::Write("../Outside.txt", AsBytes("x")).empty());
	CHECK(ProjectFiles::Write("Scripts/.hidden", AsBytes("x")).empty());
	CHECK(ProjectFiles::Write("New/__pycache__/Player.pyc", AsBytes("x")).empty());
	CHECK(ProjectFiles::Write("Scripts/Player.py.meta", AsBytes("x")).empty());
	CHECK(errors.GetErrorCount() == 5);

	// A file on the way, a folder in the place of the file, and the import settings of a file
	// that is gone, which a new file would take on.
	CHECK(ProjectFiles::Write("Scripts/Player.py/Inner.py", AsBytes("x")).empty());
	CHECK(ProjectFiles::Write("scripts", AsBytes("x")).empty());
	CHECK(ProjectFiles::Write("Textures/gone.PNG", AsBytes("x")).empty());
	CHECK(errors.GetErrorCount() == 8);

	// A file that the disk refuses, after the folders on its way were made, which go again.
	CHECK(ProjectFiles::Write("Made/Deeper/" + std::string(300, 'a') + ".txt", AsBytes("x")).empty());
	CHECK(errors.GetErrorCount() == 9);

	CHECK(ListPaths("") == std::vector<std::string>{ "Scripts/", "Textures/" });
	CHECK(ListPaths("Scripts") == std::vector<std::string>{ "Scripts/Player.py" });
	CHECK(project.Read("Scripts/Player.py") == "Scripts/Player.py");
	CHECK_FALSE(project.IsOnDisk("Textures/Gone.png"));
	CHECK_FALSE(project.IsOnDisk("Made"));
	CHECK_FALSE(FileSystem::Exists(project.GetProjectDirectory() / "Outside.txt"));
}

TEST_CASE("The files of a project need a project that is being made", "[editor][files]")
{
	const auto checkRefused = []
	{
		const ScopedErrorCounter errors;
		CHECK_THROWS_AS(ProjectFiles::List(""), AssertionException);
		CHECK_THROWS_AS(ProjectFiles::IsFolder("Textures"), AssertionException);
		CHECK_THROWS_AS(ProjectFiles::GetCanonicalPath("Textures"), AssertionException);
		CHECK_THROWS_AS(ProjectFiles::GetUniqueName("", "Folder"), AssertionException);
		CHECK_THROWS_AS(ProjectFiles::CreateFolder("", "Folder"), AssertionException);
		CHECK_THROWS_AS(ProjectFiles::Rename("Box.png", "Ball.png"), AssertionException);
		CHECK_THROWS_AS(ProjectFiles::Move("Box.png", ""), AssertionException);
		CHECK_THROWS_AS(ProjectFiles::Remove("Box.png"), AssertionException);
		CHECK_THROWS_AS(ProjectFiles::Import(GetOutputDirectory(), ""), AssertionException);
		CHECK_THROWS_AS(ProjectFiles::Write("Box.png", {}), AssertionException);
		CHECK_THROWS_AS(ProjectFiles::Write(std::span<const ProjectFiles::FileContents>()), AssertionException);
		CHECK(errors.GetErrorCount() == 11);
	};

	SECTION("No project")
	{
		checkRefused();
	}

	SECTION("An exported project, whose files are in a pack")
	{
		const std::filesystem::path directory = CreateCleanDirectory("ProjectFiles-Packed");
		const Ref<Project> project = Project::Create(directory / "Source", "Packed");
		REQUIRE(project);
		const std::string settings = project->Serialize();
		AssetPackWriter writer;
		REQUIRE(writer.AddData(Project::PackedSettingsPath, std::span<const uint8_t>((const uint8_t*)settings.data(), settings.size())));
		REQUIRE(writer.Write(directory / "Game.stpack"));
		const Ref<Project> packed = Project::LoadPacked(directory / "Game.stpack");
		REQUIRE(packed);
		const ScopedActiveProject active(packed);
		checkRefused();
	}
}

TEST_CASE("Files of a project change once other programs let go of them", "[editor][files]")
{
	const FilesProject project("ProjectFiles-InUse", { "Textures/Ball.png", "Textures/Ball.png.meta", "Box.png" });
	const ScopedErrorCounter errors;

	SECTION("A folder that holds a file in use is renamed")
	{
		HeldFile held(project.GetDiskPath("Textures/Ball.png"), HeldFile::Sharing::Everything);
		held.LetGoAfter(HeldFile::Moment);
		CHECK(ProjectFiles::Rename("Textures", "Images") == "Images");
		CHECK(project.Read("Images/Ball.png") == "Textures/Ball.png");
	}

	SECTION("A file in use is deleted with its import settings")
	{
		HeldFile held(project.GetDiskPath("Textures/Ball.png"), HeldFile::Sharing::AllButDeletion);
		held.LetGoAfter(HeldFile::Moment);
		CHECK(ProjectFiles::Remove("Textures/Ball.png"));
		CHECK_FALSE(project.IsOnDisk("Textures/Ball.png"));
		CHECK_FALSE(project.IsOnDisk("Textures/Ball.png.meta"));
	}

	SECTION("A file in use is imported")
	{
		const std::filesystem::path source = CreateCleanDirectory("ProjectFiles-InUse-Source") / "Crate.png";
		REQUIRE(FileSystem::WriteFileText(source, "crate"));
		HeldFile held(source, HeldFile::Sharing::Nothing);
		held.LetGoAfter(HeldFile::Moment);
		CHECK(ProjectFiles::Import(source, "") == "Crate.png");
		CHECK(project.Read("Crate.png") == "crate");
	}

	CHECK(errors.GetErrorCount() == 0);
}
