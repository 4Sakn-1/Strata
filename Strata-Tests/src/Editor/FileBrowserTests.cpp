#include "ImGui/ImGuiTestUtils.h"
#include "TestUtils.h"

#include <Editor/FileBrowser.h>

#include <Strata/Core/Application.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/ImGui/ImGuiItemRecorder.h>

#include <catch2/catch_test_macros.hpp>
#include <imgui.h>

#include <filesystem>
#include <string>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	constexpr const char* c_Window = "Browser";

	// A directory with something of every kind that browsers tell apart.
	std::filesystem::path CreateBrowsedDirectory(const std::string& name)
	{
		const std::filesystem::path directory = CreateCleanDirectory(name);
		for (const char* subdirectory : { "Levels/Forest", "assets", ".git" })
			REQUIRE(FileSystem::CreateDirectories(directory / subdirectory));
		for (const char* file : { "Game.stproj", "Other.STPROJ", "beta.stproj", "notes.txt", ".hidden.stproj", "Levels/Level.stproj" })
			REQUIRE(FileSystem::WriteFileText(directory / file, "{}"));
		return directory;
	}

	// Shows @p browser in a window of its own and counts the files it chooses.
	void PushBrowser(InterfaceFixture& fixture, FileBrowser& browser, int& chosen)
	{
		fixture.GetApplication().PushLayer(new InterfaceLayer([&browser, &chosen]
		{
			ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
			ImGui::SetNextWindowSize(ImVec2(600.0f, 440.0f));
			ImGui::Begin(c_Window, nullptr, ImGuiWindowFlags_NoSavedSettings);
			if (browser.Draw(360.0f))
				chosen++;
			ImGui::End();
		}));
		fixture.RunFrames(2);
	}

	// Checks that the browser lists @p names from the top down.
	void CheckListed(const InterfaceFixture& fixture, const std::vector<std::string>& names)
	{
		float previous = -1.0f;
		for (const std::string& name : names)
		{
			const ImGuiItem& item = fixture.GetItem(name, c_Window);
			INFO("The entry is " << name);
			CHECK(item.Min.y > previous);
			previous = item.Min.y;
		}
	}

	// Replaces what the path field of the browser holds with @p path, and goes there.
	void TypePath(InterfaceFixture& fixture, const std::string& path)
	{
		fixture.ClickItem("##Path", c_Window);
		fixture.PressKey(Key::A, KeyModifiers::Command);
		fixture.Type(path);
		fixture.PressKey(Key::Enter);
		fixture.RunFrames();
	}

}

TEST_CASE("File browsers list directories first and then the files that they look for", "[editor][filebrowser]")
{
	const std::filesystem::path directory = CreateBrowsedDirectory("Editor-FileBrowser-List");
	InterfaceFixture fixture({ 640, 480 }, false);

	SECTION("files with their extensions, written in any case")
	{
		FileBrowser browser(FileBrowser::Mode::File, { ".stproj" });
		REQUIRE(browser.SetDirectory(directory));
		int chosen = 0;
		PushBrowser(fixture, browser, chosen);

		// In the order of the alphabet, whatever the case of the letters.
		CheckListed(fixture, { "assets/", "Levels/", "beta.stproj", "Game.stproj", "Other.STPROJ" });
		CHECK(fixture.FindItem("notes.txt") == nullptr);
		// Names that start with a dot are hidden.
		CHECK(fixture.FindItem(".git/") == nullptr);
		CHECK(fixture.FindItem(".hidden.stproj") == nullptr);
	}

	SECTION("every file without extensions to look for")
	{
		FileBrowser browser(FileBrowser::Mode::File);
		REQUIRE(browser.SetDirectory(directory));
		int chosen = 0;
		PushBrowser(fixture, browser, chosen);

		CheckListed(fixture, { "assets/", "Levels/", "beta.stproj", "Game.stproj", "notes.txt", "Other.STPROJ" });
		CHECK(fixture.FindItem(".hidden.stproj") == nullptr);
	}

	SECTION("no files when they look for directories")
	{
		FileBrowser browser(FileBrowser::Mode::Directory);
		REQUIRE(browser.SetDirectory(directory));
		int chosen = 0;
		PushBrowser(fixture, browser, chosen);

		CheckListed(fixture, { "assets/", "Levels/" });
		CHECK(fixture.FindItem("Game.stproj") == nullptr);
		CHECK(fixture.FindItem("notes.txt") == nullptr);
	}
}

TEST_CASE("File browsers go into directories and choose files", "[editor][filebrowser]")
{
	const std::filesystem::path directory = CreateBrowsedDirectory("Editor-FileBrowser-Files");
	InterfaceFixture fixture({ 640, 480 }, false);
	FileBrowser browser(FileBrowser::Mode::File, { ".stproj" });
	REQUIRE(browser.SetDirectory(directory));
	int chosen = 0;
	PushBrowser(fixture, browser, chosen);
	CHECK(browser.GetSelection().empty());

	// A double click goes into a directory, and Up out of it.
	fixture.DoubleClickItem("Levels/", c_Window);
	CHECK(browser.GetDirectory() == directory / "Levels");
	CheckListed(fixture, { "Forest/", "Level.stproj" });
	fixture.ClickItem("Up", c_Window);
	CHECK(browser.GetDirectory() == directory);
	CHECK(fixture.FindItem("Game.stproj"));

	// A click selects a file; directories are not what is looked for.
	fixture.ClickItem("Game.stproj", c_Window);
	CHECK(browser.GetSelection() == directory / "Game.stproj");
	fixture.ClickItem("assets/", c_Window);
	CHECK(browser.GetSelection() == directory / "Game.stproj");
	CHECK(chosen == 0);

	// A double click chooses one.
	fixture.DoubleClickItem("Other.STPROJ", c_Window);
	CHECK(browser.GetSelection() == directory / "Other.STPROJ");
	CHECK(chosen == 1);

	// Another directory has nothing selected.
	fixture.DoubleClickItem("Levels/", c_Window);
	CHECK(browser.GetSelection().empty());
	CHECK(chosen == 1);
}

TEST_CASE("File browsers that look for directories choose the one they show or the one selected", "[editor][filebrowser]")
{
	const std::filesystem::path directory = CreateBrowsedDirectory("Editor-FileBrowser-Directories");
	InterfaceFixture fixture({ 640, 480 }, false);
	FileBrowser browser(FileBrowser::Mode::Directory);
	REQUIRE(browser.SetDirectory(directory));
	int chosen = 0;
	PushBrowser(fixture, browser, chosen);

	CHECK(browser.GetSelection() == directory);
	fixture.ClickItem("Levels/", c_Window);
	CHECK(browser.GetSelection() == directory / "Levels");

	fixture.DoubleClickItem("assets/", c_Window);
	CHECK(browser.GetDirectory() == directory / "assets");
	CHECK(browser.GetSelection() == directory / "assets");
	CHECK(chosen == 0);
}

TEST_CASE("File browsers go to the directory whose path is typed", "[editor][filebrowser]")
{
	const std::filesystem::path directory = CreateBrowsedDirectory("Editor-FileBrowser-Typed");
	InterfaceFixture fixture({ 640, 480 }, false);
	FileBrowser browser(FileBrowser::Mode::File, { ".stproj" });
	REQUIRE(browser.SetDirectory(directory));
	int chosen = 0;
	PushBrowser(fixture, browser, chosen);

	TypePath(fixture, FileSystem::ToString(directory / "Levels" / "Forest"));
	CHECK(browser.GetDirectory() == directory / "Levels" / "Forest");

	// What is not a directory leaves the browser where it is.
	TypePath(fixture, FileSystem::ToString(directory / "Game.stproj"));
	CHECK(browser.GetDirectory() == directory / "Levels" / "Forest");
	TypePath(fixture, FileSystem::ToString(directory / "Missing"));
	CHECK(browser.GetDirectory() == directory / "Levels" / "Forest");
	CHECK(chosen == 0);
}

TEST_CASE("File browsers show only directories", "[editor][filebrowser]")
{
	const std::filesystem::path directory = CreateBrowsedDirectory("Editor-FileBrowser-Set");
	FileBrowser browser(FileBrowser::Mode::File, { ".stproj" });
	REQUIRE(browser.SetDirectory(directory));

	CHECK_FALSE(browser.SetDirectory(directory / "Game.stproj"));
	CHECK_FALSE(browser.SetDirectory(directory / "Missing"));
	CHECK_FALSE(browser.SetDirectory(std::filesystem::path()));
	CHECK(browser.GetDirectory() == directory);

	// Directories are kept in their plainest form.
	REQUIRE(browser.SetDirectory(directory / "Levels" / ".." / "assets" / ""));
	CHECK(browser.GetDirectory() == directory / "assets");
	CHECK(browser.GetDirectory().is_absolute());
}
