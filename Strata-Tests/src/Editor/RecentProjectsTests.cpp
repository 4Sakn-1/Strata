#include "TestUtils.h"

#include <Editor/RecentProjects.h>

#include <Strata/Core/FileSystem.h>
#include <Strata/Core/PlatformDetection.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;

namespace {

	using Paths = std::vector<std::filesystem::path>;

	// The project file of a project named @p name in @p directory. The list does not ask
	// whether it exists.
	std::filesystem::path GetProjectFile(const std::filesystem::path& directory, const std::string& name)
	{
		return directory / FileSystem::ToPath(name) / FileSystem::ToPath(name + ".stproj");
	}

}

TEST_CASE("Recent projects are listed newest first, and kept in their file", "[editor][recentprojects]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Recent-Projects-List");
	const std::filesystem::path file = directory / "Data" / "RecentProjects.json";
	const std::filesystem::path moon = GetProjectFile(directory, "Moon");
	const std::filesystem::path sun = GetProjectFile(directory, "Sun");
	const std::filesystem::path star = GetProjectFile(directory, "Grüße ✓ 日本");

	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	// There is no file before there is a project to list.
	RecentProjects recent(file);
	CHECK(recent.GetProjectFiles().empty());
	CHECK(recent.GetFile() == file);
	CHECK_FALSE(FileSystem::Exists(file));

	REQUIRE(recent.Add(moon));
	REQUIRE(recent.Add(sun));
	REQUIRE(recent.Add(star));
	CHECK(recent.GetProjectFiles() == Paths{ star, sun, moon });

	// A project that is added again goes to the top, also when it is written apart.
	REQUIRE(recent.Add(directory / "Moon" / ".." / "Moon" / "Moon.stproj"));
	CHECK(recent.GetProjectFiles() == Paths{ moon, star, sun });
	CHECK(RecentProjects(file).GetProjectFiles() == Paths{ moon, star, sun });

	REQUIRE(recent.Remove(star));
	REQUIRE(recent.Remove(GetProjectFile(directory, "Missing")));
	CHECK(recent.GetProjectFiles() == Paths{ moon, sun });
	CHECK(RecentProjects(file).GetProjectFiles() == Paths{ moon, sun });

	REQUIRE(recent.Clear());
	CHECK(recent.GetProjectFiles().empty());
	CHECK(RecentProjects(file).GetProjectFiles().empty());
	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("Recent projects know a project file by every path that leads to it", "[editor][recentprojects]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Recent-Projects-Same");
	const std::filesystem::path file = directory / "RecentProjects.json";
	const std::filesystem::path moon = directory / "Moon" / "Moon.stproj";
	REQUIRE(FileSystem::WriteFileText(moon, "{}"));
	const std::filesystem::path sun = GetProjectFile(directory, "Sun");
	RecentProjects recent(file);
	REQUIRE(recent.Add(moon));
	REQUIRE(recent.Add(sun));

#ifdef ST_PLATFORM_WINDOWS
	// File names on Windows are the same in any case.
	const std::filesystem::path shouted = directory / "MOON" / "moon.STPROJ";
	REQUIRE(recent.Add(shouted));
	CHECK(recent.GetProjectFiles() == Paths{ shouted, sun });
	REQUIRE(recent.Add(moon));
#endif

	const std::filesystem::path link = directory / "Link";
	if (!CreateDirectoryLink(directory / "Moon", link))
		SKIP("This system does not let the tests make links");

	// The list keeps the path that came last. Its file has the newest first: of two paths to
	// one file, reading keeps the first.
	REQUIRE(recent.Add(link / "Moon.stproj"));
	CHECK(recent.GetProjectFiles() == Paths{ link / "Moon.stproj", sun });
	const std::string text = "{ \"Version\": 1, \"Projects\": [ \"" + FileSystem::ToString(moon) + "\", \"" + FileSystem::ToString(link / "Moon.stproj") + "\" ] }";
	REQUIRE(FileSystem::WriteFileText(file, text));
	CHECK(RecentProjects(file).GetProjectFiles() == Paths{ moon });
}

TEST_CASE("Recent projects are made absolute, and the oldest fall off the list", "[editor][recentprojects]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Recent-Projects-Limit");
	RecentProjects recent;
	CHECK(recent.GetFile().empty());

	REQUIRE(recent.Add("Relative/Game.stproj"));
	CHECK(recent.GetProjectFiles() == Paths{ (std::filesystem::current_path() / "Relative" / "Game.stproj").lexically_normal() });

	Paths expected;
	for (size_t i = 0; i < RecentProjects::MaxCount + 2; i++)
	{
		const std::filesystem::path projectFile = GetProjectFile(directory, "Game " + std::to_string(i));
		REQUIRE(recent.Add(projectFile));
		expected.insert(expected.begin(), projectFile);
	}
	expected.resize(RecentProjects::MaxCount);
	CHECK(recent.GetProjectFiles() == expected);
}

TEST_CASE("Recent projects are read forgivingly from their file", "[editor][recentprojects]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Recent-Projects-Read");
	const std::filesystem::path file = directory / "RecentProjects.json";
	const std::filesystem::path moon = GetProjectFile(directory, "Moon");
	const std::filesystem::path sun = GetProjectFile(directory, "Sun");

	SECTION("entries that are no paths are left out, and so are repeated ones")
	{
		const std::string text = "{ \"Version\": 1, \"Projects\": [ \"" + FileSystem::ToString(moon) + "\", 3, \"\", null, \"" + FileSystem::ToString(sun) + "\", \"" + FileSystem::ToString(moon) + "\" ] }";
		REQUIRE(FileSystem::WriteFileText(file, text));
		const ScopedWarningCounter warnings;
		const RecentProjects recent(file);
		CHECK(recent.GetProjectFiles() == Paths{ moon, sun });
		CHECK(warnings.GetWarningCount() == 3);
		CHECK_THAT(warnings.GetLastWarning(), ContainsSubstring(FileSystem::ToString(file)));
	}

	SECTION("a list longer than the list can be is cut")
	{
		std::string entries;
		for (size_t i = 0; i < RecentProjects::MaxCount + 3; i++)
			entries += std::string(i > 0 ? ", " : "") + "\"" + FileSystem::ToString(GetProjectFile(directory, "Game " + std::to_string(i))) + "\"";
		REQUIRE(FileSystem::WriteFileText(file, "{ \"Version\": 1, \"Projects\": [ " + entries + " ] }"));
		const ScopedErrorCounter errors;
		const ScopedWarningCounter warnings;
		const RecentProjects recent(file);
		REQUIRE(recent.GetProjectFiles().size() == RecentProjects::MaxCount);
		CHECK(recent.GetProjectFiles().front() == GetProjectFile(directory, "Game 0"));
		CHECK(recent.GetProjectFiles().back() == GetProjectFile(directory, "Game " + std::to_string(RecentProjects::MaxCount - 1)));
		CHECK(errors.GetErrorCount() == 0);
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("a file without a list is an empty list")
	{
		REQUIRE(FileSystem::WriteFileText(file, "{ \"Version\": 1 }"));
		const ScopedErrorCounter errors;
		const ScopedWarningCounter warnings;
		CHECK(RecentProjects(file).GetProjectFiles().empty());
		CHECK(warnings.GetWarningCount() == 0);

		REQUIRE(FileSystem::WriteFileText(file, "{ \"Version\": 1, \"Projects\": \"Moon\" }"));
		CHECK(RecentProjects(file).GetProjectFiles().empty());
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("a file that is not such a list is one that the list replaces")
	{
		const char* const texts[] = { "Moon and Sun", "[ \"Moon\" ]", "{ \"Version\": 2, \"Projects\": [] }" };
		for (const char* text : texts)
		{
			INFO("The file holds " << text);
			REQUIRE(FileSystem::WriteFileText(file, text));
			const ScopedErrorCounter errors;
			RecentProjects recent(file);
			CHECK(recent.GetProjectFiles().empty());
			CHECK(errors.GetErrorCount() == 1);

			REQUIRE(recent.Add(moon));
			CHECK(RecentProjects(file).GetProjectFiles() == Paths{ moon });
		}
	}

	SECTION("a list that cannot be saved changes all the same")
	{
		REQUIRE(FileSystem::CreateDirectories(file));
		const ScopedErrorCounter errors;
		RecentProjects recent(file);
		CHECK(errors.GetErrorCount() == 1);
		CHECK_FALSE(recent.Add(moon));
		CHECK(recent.GetProjectFiles() == Paths{ moon });
		CHECK(errors.GetErrorCount() == 2);
	}
}
