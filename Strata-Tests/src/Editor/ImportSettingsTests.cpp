#include "Editor/EditorTestUtils.h"
#include "Game/GameTestUtils.h"
#include "GraphicsTestUtils.h"
#include "TestUtils.h"

#include <Editor/ContentBrowserPanel.h>
#include <Editor/EditorLayer.h>
#include <Editor/ImportSettings.h>
#include <Editor/ImportSettingsPanel.h>
#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetPack.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Renderer/Texture.h>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// An active project whose asset directory holds "Textures/Box.png", 4 by 2 pixels, and
	// the file "Notes.txt".
	class TextureProject
	{
	public:
		explicit TextureProject(const std::string& directory)
		{
			const Ref<Project> created = Project::Create(CreateCleanDirectory(directory), "Textures");
			REQUIRE(created);
			REQUIRE(FileSystem::CreateDirectories(created->GetAssetDirectory() / "Textures"));
			REQUIRE(Image(4, 2).SavePNG(created->GetAssetDirectory() / "Textures" / "Box.png"));
			REQUIRE(FileSystem::WriteFileText(created->GetAssetDirectory() / "Notes.txt", "notes"));
			m_Project = Project::Load(created->GetProjectFile());
			REQUIRE(m_Project);
			m_Active.emplace(m_Project);
		}

		std::filesystem::path GetSettingsFile() const
		{
			return m_Project->GetAssetDirectory() / "Textures" / "Box.png.meta";
		}

		std::string ReadSettings() const
		{
			return FileSystem::ReadFileText(GetSettingsFile()).value_or("missing");
		}

		void WriteSettings(std::string_view text) const
		{
			REQUIRE(FileSystem::WriteFileText(GetSettingsFile(), text));
			AssetManager::Refresh();
		}
	private:
		Ref<Project> m_Project;
		std::optional<ScopedActiveProject> m_Active;
	};

	using TextureSettings = ImportSettings::Texture;

}

TEST_CASE_METHOD(GraphicsFixture, "The editor writes the import settings of textures", "[editor][importsettings]")
{
	const TextureProject project("ImportSettings-Texture");
	CHECK(ImportSettings::ReadTexture("Textures/Box.png") == TextureSettings{});

	const TextureSettings pixelArt{ TextureFilter::Nearest, TextureWrap::Repeat };
	{
		const ScopedErrorCounter errors;
		REQUIRE(ImportSettings::WriteTexture("textures/BOX.png", pixelArt));
		CHECK(errors.GetErrorCount() == 0);
	}
	CHECK(project.ReadSettings() == "{\n  \"Version\": 1,\n  \"Filter\": \"Nearest\",\n  \"Wrap\": \"Repeat\"\n}\n");
	CHECK(ImportSettings::ReadTexture("Textures/Box.png") == pixelArt);

	// The texture is loaded with them.
	const Ref<Texture2D> texture = AssetManager::Get<Texture2D>("Textures/Box.png");
	REQUIRE(texture);
	CHECK(texture->GetSpecification().Filter == TextureFilter::Nearest);
	CHECK(texture->GetSpecification().Wrap == TextureWrap::Repeat);

	SECTION("Defaults leave no file behind")
	{
		REQUIRE(ImportSettings::WriteTexture("Textures/Box.png", TextureSettings{}));
		CHECK_FALSE(FileSystem::Exists(project.GetSettingsFile()));
		CHECK(ImportSettings::ReadTexture("Textures/Box.png") == TextureSettings{});
		const Ref<Texture2D> reloaded = AssetManager::Get<Texture2D>("Textures/Box.png");
		REQUIRE(reloaded);
		CHECK(reloaded->GetSpecification().Wrap == TextureWrap::Clamp);

		// Nothing to delete is no failure.
		CHECK(ImportSettings::WriteTexture("Textures/Box.png", TextureSettings{}));
	}

	SECTION("Members the editor does not know are kept, after those it knows")
	{
		project.WriteSettings(R"({ "Wrap": "Repeat", "Custom": [1, 2], "Version": 1 })");
		REQUIRE(ImportSettings::WriteTexture("Textures/Box.png", TextureSettings{ TextureFilter::Linear, TextureWrap::Clamp }));
		CHECK(project.ReadSettings() == "{\n  \"Version\": 1,\n  \"Filter\": \"Linear\",\n  \"Custom\": [1, 2]\n}\n");

		REQUIRE(ImportSettings::WriteTexture("Textures/Box.png", TextureSettings{}));
		CHECK(project.ReadSettings() == "{\n  \"Version\": 1,\n  \"Custom\": [1, 2]\n}\n");
	}
}

TEST_CASE("Changes of import settings keep what they leave alone", "[editor][importsettings]")
{
	const TextureProject project("ImportSettings-Change");

	// Written by another program, after the asset source looked at the files: the settings
	// on the disk are those that count.
	REQUIRE(FileSystem::WriteFileText(project.GetSettingsFile(), R"({ "Version": 1, "Wrap": "Repeat", "Custom": true })"));

	ImportSettings::TextureChange nearest;
	nearest.Filter = std::make_optional(std::optional<TextureFilter>(TextureFilter::Nearest));
	{
		const ScopedErrorCounter errors;
		const ScopedWarningCounter warnings;
		CHECK(ImportSettings::ChangeTexture("Textures/Box.png", nearest) == TextureSettings{ TextureFilter::Nearest, TextureWrap::Repeat });
		CHECK(errors.GetErrorCount() == 0);
		CHECK(warnings.GetWarningCount() == 0);
	}
	CHECK(project.ReadSettings() == "{\n  \"Version\": 1,\n  \"Filter\": \"Nearest\",\n  \"Wrap\": \"Repeat\",\n  \"Custom\": true\n}\n");

	// The default filter of the project again, then the wrap alone.
	ImportSettings::TextureChange projectFilter;
	projectFilter.Filter = std::make_optional(std::optional<TextureFilter>());
	CHECK(ImportSettings::ChangeTexture("Textures/Box.png", projectFilter) == TextureSettings{ std::nullopt, TextureWrap::Repeat });
	ImportSettings::TextureChange clamp;
	clamp.Wrap = TextureWrap::Clamp;
	CHECK(ImportSettings::ChangeTexture("Textures/Box.png", clamp) == TextureSettings{});
	CHECK(project.ReadSettings() == "{\n  \"Version\": 1,\n  \"Custom\": true\n}\n");

	// A change of nothing writes the settings as they are.
	CHECK(ImportSettings::ChangeTexture("Textures/Box.png", ImportSettings::TextureChange()) == TextureSettings{});
	CHECK(project.ReadSettings() == "{\n  \"Version\": 1,\n  \"Custom\": true\n}\n");

	// A value that names nothing and that the change leaves alone is the default, after a
	// warning, and is written as such.
	REQUIRE(FileSystem::WriteFileText(project.GetSettingsFile(), R"({ "Version": 1, "Filter": "Blurry" })"));
	{
		const ScopedWarningCounter warnings;
		CHECK(ImportSettings::ChangeTexture("Textures/Box.png", clamp) == TextureSettings{});
		CHECK(warnings.GetWarningCount() == 1);
	}
	CHECK_FALSE(FileSystem::Exists(project.GetSettingsFile()));

	// A change fails as writing does, and says so once.
	REQUIRE(FileSystem::WriteFileText(project.GetSettingsFile(), "{ broken"));
	{
		const ScopedErrorCounter errors;
		CHECK_FALSE(ImportSettings::ChangeTexture("Textures/Box.png", nearest).has_value());
		CHECK_FALSE(ImportSettings::ChangeTexture("Textures/Missing.png", nearest).has_value());
		CHECK(errors.GetErrorCount() == 2);
	}
	CHECK(project.ReadSettings() == "{ broken");
}

TEST_CASE("Import settings that the editor cannot use are left as they are", "[editor][importsettings]")
{
	const TextureProject project("ImportSettings-Unusable");

	SECTION("Values that name nothing are read as the defaults, after a warning")
	{
		project.WriteSettings(R"({ "Filter": "Blurry", "Wrap": 3 })");
		const ScopedWarningCounter warnings;
		CHECK(ImportSettings::ReadTexture("Textures/Box.png") == TextureSettings{});
		CHECK(warnings.GetWarningCount() == 2);
	}

	SECTION("Settings that cannot be read are not replaced")
	{
		for (const std::string_view text : { "{ \"Filter\": ", "[1]", R"({ "Version": 2, "Filter": "Nearest" })", R"({ "Version": 2.0, "Filter": "Nearest" })", R"({ "Version": 0 })", R"({ "Version": -3 })" })
		{
			project.WriteSettings(text);
			const ScopedErrorCounter errors;
			CHECK_FALSE(ImportSettings::WriteTexture("Textures/Box.png", TextureSettings{ TextureFilter::Linear, TextureWrap::Repeat }));
			CHECK(errors.GetErrorCount() == 1);
			CHECK(project.ReadSettings() == text);
		}
	}

	SECTION("Settings that cannot be written are reported once")
	{
		std::error_code error;
		REQUIRE(std::filesystem::create_directories(project.GetSettingsFile(), error));
		const ScopedErrorCounter errors;
		CHECK_FALSE(ImportSettings::WriteTexture("Textures/Box.png", TextureSettings{ TextureFilter::Nearest }));
		CHECK(errors.GetErrorCount() == 1);
		CHECK(FileSystem::IsDirectory(project.GetSettingsFile()));
	}

	SECTION("Only files of the assets have import settings")
	{
		const ScopedErrorCounter errors;
		CHECK_FALSE(ImportSettings::WriteTexture("Textures/Missing.png", TextureSettings{}));
		CHECK_FALSE(ImportSettings::WriteTexture("Textures", TextureSettings{}));
		CHECK_FALSE(ImportSettings::WriteTexture("../Box.png", TextureSettings{}));
		CHECK_FALSE(ImportSettings::WriteTexture("Notes.txt", TextureSettings{ TextureFilter::Nearest }));
		CHECK(errors.GetErrorCount() == 4);
		CHECK_FALSE(FileSystem::Exists(project.GetSettingsFile().parent_path().parent_path() / "Notes.txt.meta"));
		CHECK_FALSE(FileSystem::Exists(project.GetSettingsFile()));
	}
}

TEST_CASE("Import settings are written into a project that is being made", "[editor][importsettings]")
{
	SECTION("No project")
	{
		const ScopedErrorCounter errors;
		CHECK_THROWS_AS(ImportSettings::WriteTexture("Textures/Box.png", TextureSettings{}), AssertionException);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("An exported project, whose files are in a pack")
	{
		const std::filesystem::path directory = CreateCleanDirectory("ImportSettings-Packed");
		const Ref<Project> project = Project::Create(directory / "Source", "Packed");
		REQUIRE(project);
		const std::string settings = project->Serialize();
		AssetPackWriter writer;
		REQUIRE(writer.AddData(Project::PackedSettingsPath, std::span<const uint8_t>((const uint8_t*)settings.data(), settings.size())));
		REQUIRE(writer.Write(directory / "Game.stpack"));
		const Ref<Project> packed = Project::LoadPacked(directory / "Game.stpack");
		REQUIRE(packed);
		const ScopedActiveProject active(packed);

		const ScopedErrorCounter errors;
		CHECK_THROWS_AS(ImportSettings::WriteTexture("Textures/Box.png", TextureSettings{}), AssertionException);
		CHECK(errors.GetErrorCount() == 1);
	}
}

TEST_CASE("The import settings of the file selected in the content browser are changed in their window", "[editor][importsettings]")
{
	const Ref<Project> project = CreateTestProject("ImportSettings-Panel");
	REQUIRE(FileSystem::CreateDirectories(project->GetAssetDirectory() / "Textures"));
	REQUIRE(Image(40, 20).SavePNG(project->GetAssetDirectory() / "Textures" / "Box.png"));
	EditorFixture fixture(EditorSpecification{ project->GetProjectFile() });
	fixture.RunFrames(2);
	constexpr std::string_view window = ImportSettingsPanel::Title;
	CHECK(fixture.FindItem("##Filter", window) == nullptr);

	// Folders have none.
	fixture.ClickItem("Textures", ContentBrowserPanel::Title);
	fixture.RunFrames();
	CHECK(fixture.GetEditor().GetContentBrowser().GetSelection() == "Textures");
	CHECK(fixture.FindItem("##Filter", window) == nullptr);

	REQUIRE(fixture.GetEditor().GetContentBrowser().SetFolder("Textures"));
	fixture.RunFrames();
	fixture.WaitPastDoubleClickTime();
	fixture.ClickItem("Box.png", ContentBrowserPanel::Title);
	fixture.RunFrames();
	REQUIRE(fixture.FindItem("##Filter", window));
	CHECK(fixture.FindItem("##Wrap", window));

	// A combo lists its choices in the frame after it opens.
	fixture.ClickItem("##Filter", window);
	fixture.RunFrames();
	fixture.ClickItem("Nearest");
	fixture.RunFrames();
	fixture.ClickItem("##Wrap", window);
	fixture.RunFrames();
	fixture.ClickItem("Repeat");
	fixture.RunFrames(2);
	CHECK(ImportSettings::ReadTexture("Textures/Box.png") == TextureSettings{ TextureFilter::Nearest, TextureWrap::Repeat });

	fixture.ClickItem("##Filter", window);
	fixture.RunFrames();
	fixture.ClickItem("Project Default");
	fixture.RunFrames(2);
	CHECK(ImportSettings::ReadTexture("Textures/Box.png") == TextureSettings{ std::nullopt, TextureWrap::Repeat });
	fixture.Capture("ImportSettings-Panel");
}

TEST_CASE("Import settings that another program has open are deleted once it lets go of them", "[editor][importsettings]")
{
	const TextureProject project("ImportSettings-InUse");
	project.WriteSettings(R"({ "Version": 1, "Filter": "Nearest" })");
	HeldFile held(project.GetSettingsFile(), HeldFile::Sharing::AllButDeletion);
	held.LetGoAfter(HeldFile::Moment);

	// Settings of nothing but defaults go.
	ImportSettings::TextureChange projectFilter;
	projectFilter.Filter = std::make_optional(std::optional<TextureFilter>());
	const ScopedErrorCounter errors;
	CHECK(ImportSettings::ChangeTexture("Textures/Box.png", projectFilter) == TextureSettings{});
	CHECK(errors.GetErrorCount() == 0);
	CHECK_FALSE(FileSystem::Exists(project.GetSettingsFile()));
}
