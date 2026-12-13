#include "TestUtils.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetPack.h>
#include <Strata/Asset/TextureImporter.h>
#include <Strata/Core/Application.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Project/Project.h>
#include <Strata/Project/ProjectSerializer.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>

#include <iterator>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// Writes a project file called "Game.stproj" into a fresh directory, next to the asset
	// directory a project has by default.
	std::filesystem::path WriteProject(const std::string& name, std::string_view projectFile)
	{
		const std::filesystem::path directory = CreateCleanDirectory(name);
		REQUIRE(FileSystem::CreateDirectories(directory / "Assets"));
		REQUIRE(FileSystem::WriteFileText(directory / "Game.stproj", projectFile));
		return directory / "Game.stproj";
	}

	bool SamePath(const std::filesystem::path& a, const std::filesystem::path& b)
	{
		return a.lexically_normal() == b.lexically_normal();
	}

	std::span<const uint8_t> AsBytes(std::string_view text)
	{
		return std::span<const uint8_t>((const uint8_t*)text.data(), text.size());
	}

	// Closes the active project when a test ends, however it ends.
	class ActiveProjectScope
	{
	public:
		ActiveProjectScope()
		{
			REQUIRE(Project::GetActive() == nullptr);
		}

		~ActiveProjectScope()
		{
			Project::SetActive(nullptr);
			AssetManager::Shutdown();
		}

		ActiveProjectScope(const ActiveProjectScope&) = delete;
		ActiveProjectScope& operator=(const ActiveProjectScope&) = delete;
	};

}

TEST_CASE("Projects are created with a project file and an asset directory", "[project]")
{
	// Not even the directory of the project has to exist.
	const std::filesystem::path directory = CreateCleanDirectory("Project-Create") / "New" / "Space Game";
	const ScopedErrorCounter errors;

	const Ref<Project> project = Project::Create(directory, "Space Game");
	REQUIRE(project);
	CHECK(errors.GetErrorCount() == 0);

	CHECK(project->GetSpecification().Name == "Space Game");
	CHECK(SamePath(project->GetProjectFile(), directory / "Space Game.stproj"));
	CHECK(SamePath(project->GetProjectDirectory(), directory));
	CHECK(SamePath(project->GetAssetDirectory(), directory / "Assets"));
	CHECK(project->GetProjectFile().is_absolute());
	CHECK(project->GetProjectDirectory().is_absolute());
	CHECK(project->GetAssetDirectory().is_absolute());
	CHECK_FALSE(project->IsPacked());

	CHECK(FileSystem::IsFile(directory / "Space Game.stproj"));
	CHECK(FileSystem::IsDirectory(directory / "Assets"));
	CHECK(FileSystem::ReadFileText(directory / "Space Game.stproj") == project->Serialize());

	REQUIRE(project->GetAssetSource());
	CHECK(project->GetAssetSource()->List().empty());

	// A project that was created is one that can be loaded.
	const Ref<Project> loaded = Project::Load(directory / "Space Game.stproj");
	REQUIRE(loaded);
	CHECK(loaded->Serialize() == project->Serialize());
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Projects are not created over existing ones or with unusable names", "[project]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Project-CreateRefused");
	REQUIRE(Project::Create(directory, "Game"));
	const std::optional<std::string> original = FileSystem::ReadFileText(directory / "Game.stproj");
	REQUIRE(original);

	const ScopedErrorCounter errors;

	SECTION("a project that exists is left alone")
	{
		CHECK(Project::Create(directory, "Game") == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("the name has to work as a file name everywhere")
	{
		const char* names[] = { "", ".", "..", "a/b", "a\\b", "../Game", "what?", "a:b", "con", "COM1", "dot.", "space " };
		for (const char* name : names)
		{
			INFO("Name: '" << name << "'");
			CHECK(Project::Create(directory, name) == nullptr);
		}

		CHECK(errors.GetErrorCount() == std::size(names));
	}

	// Nothing was written.
	CHECK(FileSystem::ListFiles(directory, true).size() == 1);
	CHECK(FileSystem::ReadFileText(directory / "Game.stproj") == original);
}

TEST_CASE("Project names are names that files can have on every platform", "[project]")
{
	for (const std::string_view name : { "Space Game", "Jeu d'\xC3\xA9t\xC3\xA9", "A", "Game 2.0" })
	{
		INFO("The name is '" << name << "'");
		CHECK(Project::IsValidName(name));
	}

	for (const std::string_view name : { "", "Space/Game", "Space\\Game", ".", "..", "NUL", "con.txt", "Game.", "Game ", "Game?", "Game:", "Ga*me", "Ga<me", "Ga>me", "Ga|me", "Ga\"me", "Ga\tme" })
	{
		INFO("The name is '" << name << "'");
		CHECK_FALSE(Project::IsValidName(name));
	}
}

TEST_CASE("Project names and directories can use any language", "[project]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Project-Unicode") / FileSystem::ToPath("\xE3\x82\xB2\xE3\x83\xBC\xE3\x83\xA0");
	const std::string name = "Jeu d'\xC3\xA9t\xC3\xA9";
	const ScopedErrorCounter errors;

	const Ref<Project> created = Project::Create(directory, name);
	REQUIRE(created);
	CHECK(FileSystem::IsFile(directory / FileSystem::ToPath(name + ".stproj")));

	const Ref<Project> loaded = Project::Load(created->GetProjectFile());
	REQUIRE(loaded);
	CHECK(loaded->GetSpecification().Name == name);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Project settings survive saving and loading", "[project]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Project-RoundTrip");
	const Ref<Project> created = Project::Create(directory, "Round Trip");
	REQUIRE(created);

	ProjectSpecification& specification = created->GetSpecification();
	specification.Name = "Renamed \xE2\x98\x85 \"quoted\"";
	specification.StartScene = "Scenes/Main.stscene";
	specification.WindowWidth = 640;
	specification.WindowHeight = 360;
	specification.Resizable = false;
	specification.Fullscreen = true;
	specification.VSync = false;
	specification.DefaultTextureFilter = TextureFilter::Nearest;
	specification.Physics.Gravity = { 1.5f, -20.0f };
	specification.Physics.StepsPerSecond = 120;
	specification.Physics.SubSteps = 8;
	specification.Physics.MaxStepsPerFrame = 3;
	REQUIRE(created->Save());

	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	const Ref<Project> loaded = Project::Load(created->GetProjectFile());
	REQUIRE(loaded);

	const ProjectSpecification& result = loaded->GetSpecification();
	CHECK(result.Name == specification.Name);
	CHECK(result.AssetDirectory == "Assets");
	CHECK(result.StartScene == "Scenes/Main.stscene");
	CHECK(result.WindowWidth == 640);
	CHECK(result.WindowHeight == 360);
	CHECK_FALSE(result.Resizable);
	CHECK(result.Fullscreen);
	CHECK_FALSE(result.VSync);
	CHECK(result.DefaultTextureFilter == TextureFilter::Nearest);
	CHECK(result.Physics.Gravity == glm::vec2(1.5f, -20.0f));
	CHECK(result.Physics.StepsPerSecond == 120);
	CHECK(result.Physics.SubSteps == 8);
	CHECK(result.Physics.MaxStepsPerFrame == 3);

	CHECK(loaded->Serialize() == created->Serialize());
	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("Project files have a format that does not change by accident", "[project]")
{
	const Ref<Project> project = Project::Create(CreateCleanDirectory("Project-Format"), "Game");
	REQUIRE(project);

	CHECK(project->Serialize() ==
		"{\n"
		"  \"Version\": 1,\n"
		"  \"Name\": \"Game\",\n"
		"  \"AssetDirectory\": \"Assets\",\n"
		"  \"StartScene\": \"\",\n"
		"  \"Window\": {\n"
		"    \"Width\": 1280,\n"
		"    \"Height\": 720,\n"
		"    \"Resizable\": true,\n"
		"    \"Fullscreen\": false,\n"
		"    \"VSync\": true\n"
		"  },\n"
		"  \"Rendering\": {\n"
		"    \"DefaultTextureFilter\": \"Linear\"\n"
		"  },\n"
		"  \"Physics\": {\n"
		"    \"Gravity\": [0.0, -9.81],\n"
		"    \"StepsPerSecond\": 60,\n"
		"    \"SubSteps\": 4,\n"
		"    \"MaxStepsPerFrame\": 8\n"
		"  }\n"
		"}\n");
}

TEST_CASE("Project files may leave settings out", "[project]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;
	const ProjectSpecification defaults;

	SECTION("an empty project file")
	{
		const Ref<Project> project = Project::Load(WriteProject("Project-Empty", "{}"));
		REQUIRE(project);

		// The project is called like its file.
		const ProjectSpecification& specification = project->GetSpecification();
		CHECK(specification.Name == "Game");
		CHECK(specification.AssetDirectory == defaults.AssetDirectory);
		CHECK(specification.StartScene.empty());
		CHECK(specification.WindowWidth == defaults.WindowWidth);
		CHECK(specification.WindowHeight == defaults.WindowHeight);
		CHECK(specification.Resizable == defaults.Resizable);
		CHECK(specification.Fullscreen == defaults.Fullscreen);
		CHECK(specification.VSync == defaults.VSync);
		CHECK(specification.DefaultTextureFilter == defaults.DefaultTextureFilter);
		CHECK(specification.Physics.Gravity == defaults.Physics.Gravity);
		CHECK(specification.Physics.StepsPerSecond == defaults.Physics.StepsPerSecond);
		CHECK(specification.Physics.SubSteps == defaults.Physics.SubSteps);
		CHECK(specification.Physics.MaxStepsPerFrame == defaults.Physics.MaxStepsPerFrame);
	}

	SECTION("some settings")
	{
		const Ref<Project> project = Project::Load(WriteProject("Project-Partial", R"({
			"Name": "Partial",
			"Window": { "Width": 800, "Fullscreen": true },
			"Rendering": { "DefaultTextureFilter": "nearest" },
			"Physics": { "Gravity": [0, 0], "SubSteps": 2 }
		})"));
		REQUIRE(project);

		const ProjectSpecification& specification = project->GetSpecification();
		CHECK(specification.Name == "Partial");
		CHECK(specification.WindowWidth == 800);
		CHECK(specification.WindowHeight == defaults.WindowHeight);
		CHECK(specification.Fullscreen);
		CHECK(specification.VSync == defaults.VSync);
		CHECK(specification.DefaultTextureFilter == TextureFilter::Nearest);
		CHECK(specification.Physics.Gravity == glm::vec2(0.0f, 0.0f));
		CHECK(specification.Physics.StepsPerSecond == defaults.Physics.StepsPerSecond);
		CHECK(specification.Physics.SubSteps == 2);
		CHECK(specification.Physics.MaxStepsPerFrame == defaults.Physics.MaxStepsPerFrame);
	}

	SECTION("the fewest and the most physics steps")
	{
		const Ref<Project> fewest = Project::Load(WriteProject("Project-PhysicsFewest", R"({
			"Physics": { "StepsPerSecond": 1, "SubSteps": 1, "MaxStepsPerFrame": 1 }
		})"));
		REQUIRE(fewest);
		CHECK(fewest->GetSpecification().Physics.StepsPerSecond == 1);
		CHECK(fewest->GetSpecification().Physics.SubSteps == 1);
		CHECK(fewest->GetSpecification().Physics.MaxStepsPerFrame == 1);

		const Ref<Project> most = Project::Load(WriteProject("Project-PhysicsMost", R"({
			"Physics": { "StepsPerSecond": 1000, "SubSteps": 32, "MaxStepsPerFrame": 100 }
		})"));
		REQUIRE(most);
		CHECK(most->GetSpecification().Physics.StepsPerSecond == PhysicsSettings::StepsPerSecondLimit);
		CHECK(most->GetSpecification().Physics.SubSteps == PhysicsSettings::SubStepsLimit);
		CHECK(most->GetSpecification().Physics.MaxStepsPerFrame == PhysicsSettings::StepsPerFrameLimit);
	}

	SECTION("an empty name")
	{
		const Ref<Project> project = Project::Load(WriteProject("Project-NoName", R"({ "Name": "" })"));
		REQUIRE(project);
		CHECK(project->GetSpecification().Name == "Game");
	}

	SECTION("settings this build does not know are skipped")
	{
		const Ref<Project> project = Project::Load(WriteProject("Project-Extra", R"({
			"Name": "Extra",
			"Networking": { "Port": 4000 },
			"Window": { "Opacity": 0.5 }
		})"));
		REQUIRE(project);
		CHECK(project->GetSpecification().Name == "Extra");
	}

	SECTION("a byte order mark in front")
	{
		const Ref<Project> project = Project::Load(WriteProject("Project-Marked", "\xEF\xBB\xBF{ \"Name\": \"Marked\" }"));
		REQUIRE(project);
		CHECK(project->GetSpecification().Name == "Marked");
	}

	SECTION("the smallest and the largest window")
	{
		const Ref<Project> project = Project::Load(WriteProject("Project-WindowLimits", R"({
			"Window": { "Width": 16, "Height": 16384 }
		})"));
		REQUIRE(project);
		CHECK(project->GetSpecification().WindowWidth == Project::MinWindowSize);
		CHECK(project->GetSpecification().WindowHeight == Project::MaxWindowSize);
	}

	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("Project settings that cannot be used keep their defaults", "[project]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;
	const ProjectSpecification defaults;

	SECTION("values of the wrong kind or out of range")
	{
		const std::filesystem::path projectFile = WriteProject("Project-Unusable", R"({
			"Name": 5,
			"StartScene": "../Outside.stscene",
			"Window": { "Width": 15, "Height": 16385, "Resizable": "yes", "Fullscreen": 1, "VSync": null },
			"Rendering": { "DefaultTextureFilter": "Blurry" }
		})");

		const Ref<Project> project = Project::Load(projectFile);
		REQUIRE(project);

		const ProjectSpecification& specification = project->GetSpecification();
		CHECK(specification.Name == "Game");
		CHECK(specification.StartScene.empty());
		CHECK(specification.WindowWidth == defaults.WindowWidth);
		CHECK(specification.WindowHeight == defaults.WindowHeight);
		CHECK(specification.Resizable == defaults.Resizable);
		CHECK(specification.Fullscreen == defaults.Fullscreen);
		CHECK(specification.VSync == defaults.VSync);
		CHECK(specification.DefaultTextureFilter == defaults.DefaultTextureFilter);

		// One warning per setting, and each says which file it is about.
		CHECK(warnings.GetWarningCount() == 8);
		CHECK(warnings.GetLastWarning() == FileSystem::ToString(projectFile) + ": 'DefaultTextureFilter' is \"Blurry\", not one of Nearest, Linear; the default is used");
	}

	SECTION("physics settings out of range")
	{
		const std::filesystem::path projectFile = WriteProject("Project-PhysicsUnusable", R"({
			"Physics": { "Gravity": [0, 1e300], "StepsPerSecond": 0, "SubSteps": 33, "MaxStepsPerFrame": 2.5 }
		})");

		const Ref<Project> project = Project::Load(projectFile);
		REQUIRE(project);

		const PhysicsSettings& settings = project->GetSpecification().Physics;
		CHECK(settings.Gravity == defaults.Physics.Gravity);
		CHECK(settings.StepsPerSecond == defaults.Physics.StepsPerSecond);
		CHECK(settings.SubSteps == defaults.Physics.SubSteps);
		CHECK(settings.MaxStepsPerFrame == defaults.Physics.MaxStepsPerFrame);

		CHECK(warnings.GetWarningCount() == 4);
		CHECK(warnings.GetLastWarning() == FileSystem::ToString(projectFile) + ": 'MaxStepsPerFrame' is 2.5, not a whole number from 1 to 100; the default is used");
	}

	SECTION("groups that are not groups")
	{
		const Ref<Project> project = Project::Load(WriteProject("Project-NoGroups", R"({
			"Window": 800,
			"Rendering": "Nearest",
			"Physics": [0, -10]
		})"));
		REQUIRE(project);
		CHECK(project->GetSpecification().WindowWidth == defaults.WindowWidth);
		CHECK(project->GetSpecification().DefaultTextureFilter == defaults.DefaultTextureFilter);
		CHECK(project->GetSpecification().Physics.Gravity == defaults.Physics.Gravity);
		CHECK(warnings.GetWarningCount() == 3);
	}

	SECTION("a version that is not a number")
	{
		const Ref<Project> project = Project::Load(WriteProject("Project-VersionText", R"({ "Version": "1", "Name": "Texty" })"));
		REQUIRE(project);
		CHECK(project->GetSpecification().Name == "Texty");
		CHECK(warnings.GetWarningCount() == 1);
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Project settings are read into settings that keep what is left out", "[project]")
{
	ProjectSpecification specification;
	specification.Name = "Blocks";
	specification.StartScene = "Scenes/Main.stscene";
	specification.WindowWidth = 400;
	specification.Physics.SubSteps = 2;

	// What is written reads back as it was, in the form of a project file.
	const Json written = ProjectSerializer::SerializeSpecification(specification);
	CHECK(written == Json::parse(R"json({
		"Name": "Blocks",
		"AssetDirectory": "Assets",
		"StartScene": "Scenes/Main.stscene",
		"Window": { "Width": 400, "Height": 720, "Resizable": true, "Fullscreen": false, "VSync": true },
		"Rendering": { "DefaultTextureFilter": "Linear" },
		"Physics": { "Gravity": [0.0, -9.81], "StepsPerSecond": 60, "SubSteps": 2, "MaxStepsPerFrame": 8 }
	})json"));
	ProjectSpecification read;
	REQUIRE(ProjectSerializer::DeserializeSpecification(written, read));
	CHECK(ProjectSerializer::SerializeSpecification(read) == written);

	// Only what is given changes.
	const ScopedWarningCounter warnings;
	REQUIRE(ProjectSerializer::DeserializeSpecification(Json::parse(R"json({ "Window": { "Height": 800 }, "Physics": { "Gravity": [0, -20] } })json"), specification));
	CHECK(specification.Name == "Blocks");
	CHECK(specification.StartScene == "Scenes/Main.stscene");
	CHECK(specification.WindowWidth == 400);
	CHECK(specification.WindowHeight == 800);
	CHECK(specification.Physics.Gravity == glm::vec2(0.0f, -20.0f));
	CHECK(specification.Physics.SubSteps == 2);
	REQUIRE(ProjectSerializer::DeserializeSpecification(Json::parse(R"json({ "Name": "", "StartScene": "scenes\\Other.stscene" })json"), specification));
	CHECK(specification.Name == "Blocks");
	CHECK(specification.StartScene == "scenes/Other.stscene");
	REQUIRE(ProjectSerializer::DeserializeSpecification(Json::parse(R"json({ "StartScene": "" })json"), specification));
	CHECK(specification.StartScene.empty());
	CHECK(warnings.GetWarningCount() == 0);

	// What cannot be used keeps its value, and a context that collects is told why.
	specification.StartScene = "Scenes/Main.stscene";
	{
		const JsonContext context("Settings", JsonContext::Problems::Collect);
		REQUIRE(ProjectSerializer::DeserializeSpecification(Json::parse(R"json({ "StartScene": "../Outside.stscene", "Window": { "Width": 15 } })json"), specification));
		CHECK(context.GetProblems() == std::vector<std::string>{
			"Settings: 'StartScene' is \"../Outside.stscene\", not an asset path",
			"Settings: 'Width' is 15, not a whole number from 16 to 16384"
		});
	}
	CHECK(specification.StartScene == "Scenes/Main.stscene");
	CHECK(specification.WindowWidth == 400);
	CHECK(warnings.GetWarningCount() == 0);

	// An asset directory outside the project is no setting that can be taken at all.
	const ProjectSpecification before = specification;
	CHECK_FALSE(ProjectSerializer::DeserializeSpecification(Json::parse(R"json({ "Name": "Other", "AssetDirectory": "../Elsewhere" })json"), specification));
	CHECK(ProjectSerializer::SerializeSpecification(specification) == ProjectSerializer::SerializeSpecification(before));
}

TEST_CASE("Project files that cannot be used are refused", "[project]")
{
	const ScopedErrorCounter errors;

	SECTION("a file that does not exist")
	{
		CHECK(Project::Load(CreateCleanDirectory("Project-Missing") / "Game.stproj") == nullptr);
	}

	SECTION("a directory")
	{
		CHECK(Project::Load(CreateCleanDirectory("Project-Directory")) == nullptr);
	}

	SECTION("an empty file")
	{
		CHECK(Project::Load(WriteProject("Project-Blank", "")) == nullptr);
	}

	SECTION("text that is not JSON")
	{
		CHECK(Project::Load(WriteProject("Project-NotJson", "{ \"Name\": ")) == nullptr);
	}

	SECTION("JSON that is not an object")
	{
		CHECK(Project::Load(WriteProject("Project-NotObject", "[1, 2, 3]")) == nullptr);
	}

	SECTION("a project of a newer version of the engine")
	{
		CHECK(Project::Load(WriteProject("Project-Newer", R"({ "Version": 2 })")) == nullptr);
	}

	SECTION("a version that never existed")
	{
		CHECK(Project::Load(WriteProject("Project-VersionZero", R"({ "Version": 0 })")) == nullptr);
	}

	SECTION("an asset directory that does not exist")
	{
		CHECK(Project::Load(WriteProject("Project-NoAssets", R"({ "AssetDirectory": "Missing" })")) == nullptr);
	}

	SECTION("an asset directory outside the project")
	{
		// The directory exists: it is refused for where it is.
		CreateCleanDirectory("Project-Elsewhere");
		CHECK(Project::Load(WriteProject("Project-Outside", R"({ "AssetDirectory": "../Project-Elsewhere" })")) == nullptr);
	}

	SECTION("an absolute asset directory")
	{
		const std::string elsewhere = FileSystem::ToString(CreateCleanDirectory("Project-Absolute-Elsewhere"));

		Json root;
		root["AssetDirectory"] = elsewhere;
		CHECK(Project::Load(WriteProject("Project-Absolute", JsonUtils::ToString(root))) == nullptr);
	}

	SECTION("the project directory as the asset directory")
	{
		CHECK(Project::Load(WriteProject("Project-Dot", R"({ "AssetDirectory": "." })")) == nullptr);
	}

	SECTION("no asset directory at all")
	{
		CHECK(Project::Load(WriteProject("Project-EmptyDirectory", R"({ "AssetDirectory": "" })")) == nullptr);
	}

	CHECK(errors.GetErrorCount() == 1);
}

TEST_CASE("A loaded project reads the assets next to its project file", "[project]")
{
	const std::filesystem::path projectFile = WriteProject("Project-Assets", R"({ "AssetDirectory": "Content/Game" })");
	const std::filesystem::path directory = projectFile.parent_path();
	REQUIRE(FileSystem::WriteFileText(directory / "Content" / "Game" / "Scenes" / "Main.stscene", "{}"));
	REQUIRE(FileSystem::WriteFileText(directory / "Assets" / "Unused.txt", "not an asset of this project"));

	const ScopedErrorCounter errors;
	const Ref<Project> project = Project::Load(projectFile);
	REQUIRE(project);

	CHECK(project->GetSpecification().AssetDirectory == "Content/Game");
	CHECK(SamePath(project->GetAssetDirectory(), directory / "Content" / "Game"));
	REQUIRE(project->GetAssetSource());
	CHECK(project->GetAssetSource()->List() == std::vector<std::string>{ "Scenes/Main.stscene" });

	// The project keeps reading where it was opened, whatever happens to the setting.
	project->GetSpecification().AssetDirectory = "Assets";
	CHECK(SamePath(project->GetAssetDirectory(), directory / "Content" / "Game"));
	CHECK(project->GetAssetSource()->Exists("Scenes/Main.stscene"));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("The active project is where assets are loaded from", "[project]")
{
	const Ref<Project> project = Project::Create(CreateCleanDirectory("Project-Active"), "Active");
	REQUIRE(project);
	project->GetSpecification().DefaultTextureFilter = TextureFilter::Nearest;
	REQUIRE(FileSystem::WriteFileText(project->GetAssetDirectory() / "Readme.txt", "hello"));
	project->GetAssetSource()->Refresh();

	const ActiveProjectScope scope;
	REQUIRE(AssetManager::GetSource() == nullptr);

	const ScopedErrorCounter errors;
	uint64_t generation = AssetManager::GetGeneration();

	Project::SetActive(project);
	CHECK(Project::GetActive() == project);
	CHECK(AssetManager::GetSource() == project->GetAssetSource());
	CHECK(AssetManager::Exists("Readme.txt"));
	CHECK(TextureImporter::GetDefaultFilter() == TextureFilter::Nearest);
	CHECK(AssetManager::GetGeneration() > generation);

	// Activating it again applies settings that changed in the meantime.
	generation = AssetManager::GetGeneration();
	project->GetSpecification().DefaultTextureFilter = TextureFilter::Linear;
	Project::SetActive(project);
	CHECK(Project::GetActive() == project);
	CHECK(TextureImporter::GetDefaultFilter() == TextureFilter::Linear);
	CHECK(AssetManager::GetGeneration() > generation);

	project->GetSpecification().DefaultTextureFilter = TextureFilter::Nearest;
	Project::SetActive(project);

	generation = AssetManager::GetGeneration();
	Project::SetActive(nullptr);
	CHECK(Project::GetActive() == nullptr);
	CHECK(AssetManager::GetSource() == nullptr);
	CHECK_FALSE(AssetManager::Exists("Readme.txt"));
	CHECK(TextureImporter::GetDefaultFilter() == TextureFilter::Linear);
	CHECK(AssetManager::GetGeneration() > generation);

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("An application closes the active project when it shuts down", "[project][application]")
{
	const Ref<Project> project = Project::Create(CreateCleanDirectory("Project-Shutdown"), "Shutdown");
	REQUIRE(project);

	const ActiveProjectScope scope;
	{
		// An application that needs neither a window nor a GPU.
		ApplicationSpecification specification;
		specification.Name = "ProjectTests";
		specification.Headless = true;
		specification.EnableGraphics = false;
		const Application application(specification);

		Project::SetActive(project);
		REQUIRE(AssetManager::GetSource() == project->GetAssetSource());
	}

	CHECK(Project::GetActive() == nullptr);
	CHECK(AssetManager::GetSource() == nullptr);
	CHECK(AssetManager::GetLoadedCount() == 0);
}

TEST_CASE("Exported projects are opened from their asset pack", "[project]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Project-Packed");
	const Ref<Project> project = Project::Create(directory / "Source", "Packed Game");
	REQUIRE(project);
	project->GetSpecification().StartScene = "Scenes/Main.stscene";
	project->GetSpecification().WindowWidth = 800;
	project->GetSpecification().DefaultTextureFilter = TextureFilter::Nearest;

	const std::filesystem::path packFile = directory / "Game.stpak";
	const ScopedErrorCounter errors;

	SECTION("a pack with the settings of the project")
	{
		AssetPackWriter writer;
		REQUIRE(writer.AddData(Project::PackedSettingsPath, AsBytes(project->Serialize())));
		REQUIRE(writer.AddData("Scenes/Main.stscene", AsBytes("{}")));
		REQUIRE(writer.Write(packFile));

		const Ref<Project> packed = Project::LoadPacked(packFile);
		REQUIRE(packed);
		CHECK(packed->IsPacked());
		CHECK(packed->GetProjectFile().empty());
		CHECK(packed->GetAssetDirectory().empty());
		CHECK(SamePath(packed->GetProjectDirectory(), directory));
		CHECK(packed->GetProjectDirectory().is_absolute());

		CHECK(packed->GetSpecification().Name == "Packed Game");
		CHECK(packed->GetSpecification().StartScene == "Scenes/Main.stscene");
		CHECK(packed->GetSpecification().WindowWidth == 800);
		CHECK(packed->GetSpecification().DefaultTextureFilter == TextureFilter::Nearest);
		CHECK(packed->Serialize() == project->Serialize());

		REQUIRE(packed->GetAssetSource());
		CHECK(packed->GetAssetSource()->Exists("Scenes/Main.stscene"));
		CHECK(errors.GetErrorCount() == 0);

		// It can be the active project like any other.
		{
			const ActiveProjectScope scope;
			Project::SetActive(packed);
			CHECK(AssetManager::Exists("scenes/main.stscene"));
			CHECK(TextureImporter::GetDefaultFilter() == TextureFilter::Nearest);
		}

		// An exported game cannot be changed.
		CHECK_FALSE(packed->Save());
		CHECK(errors.GetErrorCount() == 1);
		CHECK(FileSystem::ListFiles(directory, false).size() == 1);
	}

	SECTION("a pack without settings is not a project")
	{
		AssetPackWriter writer;
		REQUIRE(writer.AddData("Scenes/Main.stscene", AsBytes("{}")));
		REQUIRE(writer.Write(packFile));

		CHECK(Project::LoadPacked(packFile) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("settings that are not JSON")
	{
		AssetPackWriter writer;
		REQUIRE(writer.AddData(Project::PackedSettingsPath, AsBytes("not a project")));
		REQUIRE(writer.Write(packFile));

		CHECK(Project::LoadPacked(packFile) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("settings of a newer version of the engine")
	{
		AssetPackWriter writer;
		REQUIRE(writer.AddData(Project::PackedSettingsPath, AsBytes(R"({ "Version": 99 })")));
		REQUIRE(writer.Write(packFile));

		CHECK(Project::LoadPacked(packFile) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("a file that is not an asset pack")
	{
		REQUIRE(FileSystem::WriteFileText(packFile, "this is not an asset pack"));
		CHECK(Project::LoadPacked(packFile) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("a pack that does not exist")
	{
		CHECK(Project::LoadPacked(packFile) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}
}

TEST_CASE("No asset can take the place of the settings in an exported project", "[project]")
{
	// Asset directories do not list names that start with a dot, so a file at the path that
	// is reserved for the settings never ends up in a pack made from one.
	const std::filesystem::path directory = CreateCleanDirectory("Project-Reserved");
	REQUIRE(FileSystem::WriteFileText(directory / FileSystem::ToPath(Project::PackedSettingsPath), "{}"));
	REQUIRE(FileSystem::WriteFileText(directory / "Visible.txt", "asset"));

	const Ref<AssetSource> source = AssetSource::OpenDirectory(directory);
	REQUIRE(source);
	CHECK_FALSE(source->Exists(Project::PackedSettingsPath));
	CHECK(source->List() == std::vector<std::string>{ "Visible.txt" });
}
