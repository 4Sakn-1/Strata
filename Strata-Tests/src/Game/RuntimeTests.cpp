#include "Game/GameTestUtils.h"
#include "NoticesTestUtils.h"
#include "Scripting/ScriptTestUtils.h"
#include "TestUtils.h"

#include <Strata/Core/FileSystem.h>
#include <Strata/Game/GameExporter.h>
#include <Strata/Project/Project.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifdef ST_PLATFORM_WINDOWS
	#include <Windows.h>
#endif

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::StartsWith;

namespace {

	std::string ToLower(std::string_view text)
	{
		std::string lower(text);
		for (char& character : lower)
			character = (char)std::tolower((unsigned char)character);
		return lower;
	}

	// The scripts of the games that the tests export: the first update of the game is one of
	// three, and after the third it quits with exit code 7.
	constexpr std::string_view c_Script = R"(
		import strata
		from strata import Script

		class Countdown(Script):
			def __init__(self):
				self.frames = 3

			def on_update(self, timestep):
				self.frames -= 1
				print(f"{self.frames} frames left after {timestep}")
				if self.frames == 0:
					strata.quit(7)
	)";

	// A project in @p directory named @p name, whose start scene counts down and quits.
	Ref<Project> CreateCountdownProject(const std::filesystem::path& directory, const std::string& name)
	{
		const Ref<Project> project = Project::Create(directory, name);
		REQUIRE(project);
		WriteProjectFile(*project, "Scripts/Countdown.py", Dedent(c_Script));
		WriteProjectFile(*project, "Scenes/Main.stscene", SerializeScriptedScene("Player", "Scripts/Countdown.py", "Countdown"));
		project->GetSpecification().StartScene = "Scenes/Main.stscene";
		REQUIRE(project->Save());
		return project;
	}

#ifdef ST_PLATFORM_WINDOWS
	// The names of the DLLs that a module imports, both those it loads as it starts and those
	// it loads when they are first used. No value when the file is not a 64-bit module.
	std::optional<std::vector<std::string>> ReadImports(const std::filesystem::path& file)
	{
		const std::optional<Buffer> data = FileSystem::ReadFileBinary(file);
		if (!data)
			return std::nullopt;

		const std::span<const uint8_t> bytes = data->AsSpan();
		const auto read = [&](size_t offset, auto& value)
		{
			if (offset > bytes.size() || bytes.size() - offset < sizeof(value))
				return false;
			std::memcpy(&value, bytes.data() + offset, sizeof(value));
			return true;
		};

		IMAGE_DOS_HEADER dosHeader;
		IMAGE_NT_HEADERS64 headers;
		if (!read(0, dosHeader) || dosHeader.e_magic != IMAGE_DOS_SIGNATURE || !read((size_t)dosHeader.e_lfanew, headers))
			return std::nullopt;
		if (headers.Signature != IMAGE_NT_SIGNATURE || headers.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
			return std::nullopt;

		const size_t sectionTable = (size_t)dosHeader.e_lfanew + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + headers.FileHeader.SizeOfOptionalHeader;
		std::vector<IMAGE_SECTION_HEADER> sections(headers.FileHeader.NumberOfSections);
		for (size_t index = 0; index < sections.size(); index++)
		{
			if (!read(sectionTable + index * sizeof(IMAGE_SECTION_HEADER), sections[index]))
				return std::nullopt;
		}

		// Where the data at an address of the loaded module is in the file.
		const auto toOffset = [&](uint32_t address) -> std::optional<size_t>
		{
			for (const IMAGE_SECTION_HEADER& section : sections)
			{
				const uint32_t size = std::max(section.Misc.VirtualSize, section.SizeOfRawData);
				if (address >= section.VirtualAddress && address - section.VirtualAddress < size)
					return (size_t)section.PointerToRawData + (address - section.VirtualAddress);
			}
			return std::nullopt;
		};

		const auto readName = [&](uint32_t address) -> std::optional<std::string>
		{
			const std::optional<size_t> offset = toOffset(address);
			if (!offset || *offset >= bytes.size())
				return std::nullopt;
			const char* start = (const char*)bytes.data() + *offset;
			const size_t length = strnlen(start, bytes.size() - *offset);
			return std::string(start, length);
		};

		std::vector<std::string> names;
		const IMAGE_DATA_DIRECTORY& imports = headers.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
		if (imports.VirtualAddress != 0)
		{
			const std::optional<size_t> offset = toOffset(imports.VirtualAddress);
			if (!offset)
				return std::nullopt;
			for (size_t entry = *offset;; entry += sizeof(IMAGE_IMPORT_DESCRIPTOR))
			{
				IMAGE_IMPORT_DESCRIPTOR descriptor;
				if (!read(entry, descriptor))
					return std::nullopt;
				if (descriptor.Name == 0)
					break;
				const std::optional<std::string> name = readName(descriptor.Name);
				if (!name)
					return std::nullopt;
				names.push_back(*name);
			}
		}

		const IMAGE_DATA_DIRECTORY& delayed = headers.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT];
		if (delayed.VirtualAddress != 0)
		{
			const std::optional<size_t> offset = toOffset(delayed.VirtualAddress);
			if (!offset)
				return std::nullopt;
			for (size_t entry = *offset;; entry += sizeof(IMAGE_DELAYLOAD_DESCRIPTOR))
			{
				IMAGE_DELAYLOAD_DESCRIPTOR descriptor;
				if (!read(entry, descriptor))
					return std::nullopt;
				if (descriptor.DllNameRVA == 0)
					break;
				const std::optional<std::string> name = readName(descriptor.DllNameRVA);
				if (!name)
					return std::nullopt;
				names.push_back(*name);
			}
		}

		return names;
	}

	// Whether a DLL is part of every Windows that games run on. The runtime libraries of
	// Visual Studio are not, even where they are in the system directory of a machine: they
	// come with the programs that need them.
	bool IsPartOfWindows(std::string_view name)
	{
		const std::string lower = ToLower(name);

		// API sets, which Windows maps to the DLLs that implement them.
		if (lower.starts_with("api-ms-win-") || lower.starts_with("ext-ms-win-"))
			return true;

		for (const std::string_view library : { "vcruntime", "msvcp", "concrt", "vccorlib", "vcomp", "ucrtbased" })
		{
			if (lower.starts_with(library))
				return false;
		}

		wchar_t systemDirectory[MAX_PATH];
		const UINT length = GetSystemDirectoryW(systemDirectory, MAX_PATH);
		REQUIRE(length > 0);
		REQUIRE(length < MAX_PATH);
		return FileSystem::IsFile(std::filesystem::path(systemDirectory) / FileSystem::ToPath(name));
	}

	// The debug libraries of Visual Studio, which Debug builds use. They may not be passed
	// on: a Debug build only runs where Visual Studio is installed.
	bool IsDebugLibraryOfVisualStudio(std::string_view name)
	{
		const std::string lower = ToLower(name);
		const bool redistributable = lower.starts_with("vcruntime") || lower.starts_with("msvcp") || lower.starts_with("concrt") || lower.starts_with("ucrtbase");
		return redistributable && lower.ends_with("d.dll");
	}
#endif

}

TEST_CASE("The runtime brings what games need to run", "[game][runtime]")
{
	const std::filesystem::path runtime = GetRuntimeDirectory();
	CHECK(FileSystem::IsFile(GetRuntimeExecutable()));
	CHECK(FileSystem::IsFile(runtime / "THIRD_PARTY_NOTICES.txt"));

#ifdef ST_PLATFORM_WINDOWS
	CHECK(FileSystem::IsFile(runtime / "python" / "Lib" / "os.py"));
	CHECK(FileSystem::IsFile(runtime / "vcruntime140.dll"));
	CHECK(FileSystem::IsFile(runtime / "msvcp140.dll"));
#else
	CHECK(FileSystem::IsDirectory(runtime / "python" / "lib"));

	// One library of Python, the one that the runtime loads: links to it under other names
	// would come along as copies of the whole library into every game.
	std::vector<std::string> libraries;
	for (const std::filesystem::path& file : FileSystem::ListFiles(runtime, false))
	{
		const std::string name = FileSystem::ToString(file.filename());
		if (name.starts_with("libpython"))
			libraries.push_back(name);
	}
	REQUIRE(libraries.size() == 1);
#ifdef ST_PLATFORM_MACOS
	CHECK(libraries.front().ends_with(".dylib"));
#else
	CHECK(libraries.front().ends_with(".so.1.0"));
#endif
#endif

	// Debug information stays with the build.
	for (const std::filesystem::path& file : FileSystem::ListFiles(runtime, true))
	{
		INFO("The file is '" << FileSystem::ToString(file) << "'");
		CHECK(ToLower(FileSystem::ToString(file.extension())) != ".pdb");
		CHECK(ToLower(FileSystem::ToString(file.extension())) != ".ilk");
	}
}

TEST_CASE("The runtime does not contain the user interface of the editor", "[game][runtime]")
{
	// A text that ImGui puts into every program that links it: the name of the window that
	// it draws into when a frame names none.
	constexpr std::string_view marker = "Debug##Default";
	const auto contains = [&](const std::filesystem::path& file)
	{
		const std::optional<Buffer> contents = FileSystem::ReadFileBinary(file);
		REQUIRE(contents);
		return contents->AsStringView().find(marker) != std::string_view::npos;
	};

	// The tests draw with ImGui, which shows that the marker is found where ImGui is.
	CHECK(contains(FileSystem::GetExecutablePath()));
	CHECK_FALSE(contains(GetRuntimeExecutable()));
}

TEST_CASE("The notices of games name every component that becomes part of them", "[game][runtime]")
{
	const std::optional<std::string> notices = FileSystem::ReadFileText(GetRuntimeDirectory() / "THIRD_PARTY_NOTICES.txt");
	REQUIRE(notices);
	CheckNotices(*notices, { "Components that become part of games" });
}

#ifdef ST_PLATFORM_WINDOWS
TEST_CASE("Games load nothing that does not come with them or with Windows", "[game][runtime]")
{
	const std::filesystem::path runtime = GetRuntimeDirectory();
	std::vector<std::string> missing;
	size_t modules = 0;

	for (const std::filesystem::path& relative : FileSystem::ListFiles(runtime, true))
	{
		const std::string extension = ToLower(FileSystem::ToString(relative.extension()));
		if (extension != ".exe" && extension != ".dll" && extension != ".pyd")
			continue;

		INFO("The module is '" << FileSystem::ToString(relative) << "'");
		const std::filesystem::path file = runtime / relative;
		const std::optional<std::vector<std::string>> imports = ReadImports(file);
		REQUIRE(imports);
		modules++;

		for (const std::string& name : *imports)
		{
			// Windows looks for the DLLs of a module next to it and next to the executable.
			const std::filesystem::path library = FileSystem::ToPath(name);
			if (FileSystem::IsFile(file.parent_path() / library) || FileSystem::IsFile(runtime / library) || IsPartOfWindows(name))
				continue;
#ifdef ST_DEBUG
			if (IsDebugLibraryOfVisualStudio(name))
				continue;
#endif
			missing.push_back(FileSystem::ToString(relative) + " needs " + name);
		}
	}

	CHECK(modules > 10);

	std::string list;
	for (const std::string& entry : missing)
		list += "\n  " + entry;
	INFO("What is missing:" << list);
	CHECK(missing.empty());
}
#endif

TEST_CASE("Headless games play on machines without a Vulkan driver, which is worth a warning and no error", "[game][runtime]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Runtime-Without-Vulkan");
	const Ref<Project> project = CreateCountdownProject(directory / "Project", "Countdown");
	const std::filesystem::path game = directory / "Game";
	REQUIRE(GameExporter::Export(*project, { game }));
	const std::filesystem::path executable = game / FileSystem::ToPath(GameExporter::GetExecutableName("Countdown"));

	// The loader of Vulkan looks for drivers only in the files that these name, here one that
	// is not there. Where there is no loader, as on macOS without the SDK, there is no driver
	// either.
	const ScopedEnvironmentValue driverFiles("VK_DRIVER_FILES", "strata-no-such-driver.json");
	const ScopedEnvironmentValue icdFileNames("VK_ICD_FILENAMES", "strata-no-such-driver.json");

	const std::filesystem::path log = directory / "Game.log";
	const ProcessResult result = RunProcess(executable, { "--headless", "--fixed-timestep", "0.015625", "--frames", "100", "--log", FileSystem::ToString(log) });
	REQUIRE(result.Started);
	INFO("The game wrote:\n" << result.Output);
	CHECK(result.ExitCode == 7);

	const std::optional<std::string> text = FileSystem::ReadFileText(log);
	REQUIRE(text);
	CHECK_THAT(*text, ContainsSubstring("[warning] STRATA: 'Countdown' is running without a graphics device; nothing can be rendered."));
	CHECK_THAT(*text, ContainsSubstring("[info] APP: 0 frames left after 0.015625"));
	CHECK_THAT(*text, !ContainsSubstring("] [error] "));
	CHECK_THAT(*text, !ContainsSubstring("] [critical] "));
}

TEST_CASE("Exported games play on their own until they end", "[game][runtime]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Runtime-Exported");
	const Ref<Project> project = CreateCountdownProject(directory / "Project", "Countdown");
	const std::filesystem::path game = directory / "Game";
	REQUIRE(GameExporter::Export(*project, { game }));
	const std::filesystem::path executable = game / FileSystem::ToPath(GameExporter::GetExecutableName("Countdown"));

	// A game ends with the exit code it gives, and its log goes where the command line says,
	// under any name.
	{
		const std::filesystem::path log = directory / "Logs" / FileSystem::ToPath("Grüße ✓ 日本.log");
		const ProcessResult result = RunProcess(executable, { "--headless", "--fixed-timestep", "0.015625", "--frames", "100", "--log", FileSystem::ToString(log) });
		REQUIRE(result.Started);
		INFO("The game wrote:\n" << result.Output);
		CHECK(result.ExitCode == 7);

		const std::optional<std::string> text = FileSystem::ReadFileText(log);
		REQUIRE(text);
		CHECK_THAT(*text, ContainsSubstring("[info] APP: 2 frames left after 0.015625"));
		CHECK_THAT(*text, ContainsSubstring("[info] APP: 1 frames left after 0.015625"));
		CHECK_THAT(*text, ContainsSubstring("[info] APP: 0 frames left after 0.015625"));
		CHECK_THAT(*text, !ContainsSubstring("] [error] "));
	}

	// It ends with success after as many frames as it may play.
	{
		const std::filesystem::path log = directory / "Frames.log";
		const ProcessResult result = RunProcess(executable, { "--headless", "--frames=2", "--log=" + FileSystem::ToString(log) });
		REQUIRE(result.Started);
		INFO("The game wrote:\n" << result.Output);
		CHECK(result.ExitCode == 0);

		const std::optional<std::string> text = FileSystem::ReadFileText(log);
		REQUIRE(text);
		CHECK_THAT(*text, ContainsSubstring("1 frames left"));
		CHECK_THAT(*text, !ContainsSubstring("0 frames left"));
	}

	// It tells how to use it instead of playing when it is asked to.
	{
		const ProcessResult help = RunProcess(executable, { "--help" });
		REQUIRE(help.Started);
		CHECK(help.ExitCode == 0);
		CHECK_THAT(help.Output, StartsWith("Usage: Countdown [options]\n"));

		const ProcessResult version = RunProcess(executable, { "--version" });
		REQUIRE(version.Started);
		CHECK(version.ExitCode == 0);
		CHECK(version.Output == "Strata " STRATA_VERSION "\n");
	}

	// It refuses options it does not know, as command-line programs do.
	{
		const ProcessResult result = RunProcess(executable, { "--headless", "--speed", "2" });
		REQUIRE(result.Started);
		CHECK(result.ExitCode == 2);
		CHECK_THAT(result.Output, ContainsSubstring("'--speed' is not an option of games"));
	}
}

TEST_CASE("The runtime plays projects from their directory", "[game][runtime]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Runtime-Project");
	const Ref<Project> project = CreateCountdownProject(directory / "Project", "Countdown");
	const std::filesystem::path log = directory / "Countdown.log";

	const ProcessResult result = RunProcess(GetRuntimeExecutable(), { "--project", FileSystem::ToString(project->GetProjectFile()), "--headless", "--log", FileSystem::ToString(log) });
	REQUIRE(result.Started);
	INFO("The runtime wrote:\n" << result.Output);
	CHECK(result.ExitCode == 7);

	const std::optional<std::string> text = FileSystem::ReadFileText(log);
	REQUIRE(text);
	CHECK_THAT(*text, ContainsSubstring("0 frames left"));
}

TEST_CASE("The runtime ends with an error without a game to play", "[game][runtime]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Runtime-NoGame");

	SECTION("next to it")
	{
		const std::filesystem::path log = directory / "Runtime.log";
		const ProcessResult result = RunProcess(GetRuntimeExecutable(), { "--headless", "--log", FileSystem::ToString(log) });
		REQUIRE(result.Started);
		CHECK(result.ExitCode == 1);
		CHECK_THAT(result.Output, ContainsSubstring(std::string(Project::PackFileName)));

		// The log says so too.
		const std::optional<std::string> text = FileSystem::ReadFileText(log);
		REQUIRE(text);
		CHECK_THAT(*text, ContainsSubstring("] [error] STRATA: "));
		CHECK_THAT(*text, ContainsSubstring(std::string(Project::PackFileName)));
	}

	SECTION("in a project that names no start scene")
	{
		const Ref<Project> project = Project::Create(directory / "Project", "Empty");
		REQUIRE(project);
		const std::filesystem::path log = directory / "Empty.log";

		const ProcessResult result = RunProcess(GetRuntimeExecutable(), { "--project", FileSystem::ToString(project->GetProjectFile()), "--headless", "--log", FileSystem::ToString(log) });
		REQUIRE(result.Started);
		CHECK(result.ExitCode == 1);

		const std::optional<std::string> text = FileSystem::ReadFileText(log);
		REQUIRE(text);
		CHECK_THAT(*text, ContainsSubstring("[error] STRATA: The game 'Empty' cannot start: its project names no start scene"));
	}
}
