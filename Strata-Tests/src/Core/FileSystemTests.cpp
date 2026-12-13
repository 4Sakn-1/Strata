#include "TestUtils.h"

#include <Strata/Core/FileSystem.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

using namespace Strata;

TEST_CASE("FileSystem round-trips text files", "[core][filesystem]")
{
	const std::filesystem::path directory = Tests::CreateCleanDirectory("FileSystem-Text");
	const std::filesystem::path file = directory / "nested" / "dir" / "hello.txt";

	// Parent directories are created on demand.
	REQUIRE(FileSystem::WriteFileText(file, "Hello Strata\nLine two"));
	REQUIRE(FileSystem::IsFile(file));

	const std::optional<std::string> text = FileSystem::ReadFileText(file);
	REQUIRE(text.has_value());
	CHECK(*text == "Hello Strata\nLine two");

	// Overwriting replaces the previous contents entirely.
	REQUIRE(FileSystem::WriteFileText(file, "short"));
	CHECK(FileSystem::ReadFileText(file).value() == "short");

	// No temporary files are left behind by the atomic write.
	CHECK(FileSystem::ListFiles(directory, true).size() == 1);
}

TEST_CASE("FileSystem strips a UTF-8 byte order mark", "[core][filesystem]")
{
	const std::filesystem::path directory = Tests::CreateCleanDirectory("FileSystem-Bom");
	const std::filesystem::path file = directory / "bom.txt";

	const uint8_t bytes[] = { 0xEF, 0xBB, 0xBF, 'a', 'b', 'c' };
	REQUIRE(FileSystem::WriteFileBinary(file, bytes));

	CHECK(FileSystem::ReadFileText(file).value() == "abc");
	CHECK(FileSystem::ReadFileBinary(file).value().Size() == 6);
}

TEST_CASE("FileSystem round-trips binary files", "[core][filesystem]")
{
	const std::filesystem::path directory = Tests::CreateCleanDirectory("FileSystem-Binary");
	const std::filesystem::path file = directory / "data.bin";

	std::vector<uint8_t> data(100000);
	for (size_t i = 0; i < data.size(); i++)
		data[i] = (uint8_t)(i * 31 + 7);

	REQUIRE(FileSystem::WriteFileBinary(file, data));

	const std::optional<Buffer> read = FileSystem::ReadFileBinary(file);
	REQUIRE(read.has_value());
	REQUIRE(read->Size() == data.size());
	CHECK(std::memcmp(read->Data(), data.data(), data.size()) == 0);

	// Empty files are valid, and reading one is not a failure.
	const std::filesystem::path emptyFile = directory / "empty.bin";
	REQUIRE(FileSystem::WriteFileBinary(emptyFile, {}));
	CHECK(FileSystem::Exists(emptyFile));
	REQUIRE(FileSystem::ReadFileBinary(emptyFile).has_value());
	CHECK(FileSystem::ReadFileBinary(emptyFile)->Empty());
	CHECK(FileSystem::ReadFileText(emptyFile).value().empty());
}

TEST_CASE("FileSystem reports missing files", "[core][filesystem]")
{
	const std::filesystem::path directory = Tests::CreateCleanDirectory("FileSystem-Missing");
	const std::filesystem::path missing = directory / "does-not-exist.txt";

	CHECK_FALSE(FileSystem::Exists(missing));
	CHECK_FALSE(FileSystem::IsFile(missing));
	CHECK_FALSE(FileSystem::IsDirectory(missing));
	CHECK_FALSE(FileSystem::ReadFileBinary(missing).has_value());
	CHECK_FALSE(FileSystem::ReadFileText(missing).has_value());

	// Reading a directory as a file fails cleanly.
	CHECK_FALSE(FileSystem::ReadFileBinary(directory).has_value());
	CHECK_FALSE(FileSystem::ReadFileText(directory).has_value());

	// Removing something that does not exist is not an error.
	CHECK(FileSystem::Remove(missing));
}

TEST_CASE("FileSystem manages directories", "[core][filesystem]")
{
	const std::filesystem::path directory = Tests::CreateCleanDirectory("FileSystem-Directories");

	const std::filesystem::path nested = directory / "a" / "b" / "c";
	REQUIRE(FileSystem::CreateDirectories(nested));
	CHECK(FileSystem::IsDirectory(nested));
	CHECK_FALSE(FileSystem::IsFile(nested));
	// Creating an existing directory succeeds.
	CHECK(FileSystem::CreateDirectories(nested));

	REQUIRE(FileSystem::WriteFileText(directory / "a" / "one.txt", "1"));
	REQUIRE(FileSystem::WriteFileText(nested / "two.txt", "2"));
	REQUIRE(FileSystem::WriteFileText(directory / "zero.txt", "0"));

	SECTION("ListFiles returns sorted relative paths")
	{
		const std::vector<std::filesystem::path> shallow = FileSystem::ListFiles(directory, false);
		REQUIRE(shallow.size() == 1);
		CHECK(FileSystem::ToString(shallow[0]) == "zero.txt");

		const std::vector<std::filesystem::path> deep = FileSystem::ListFiles(directory, true);
		REQUIRE(deep.size() == 3);
		CHECK(FileSystem::ToString(deep[0]) == "a/b/c/two.txt");
		CHECK(FileSystem::ToString(deep[1]) == "a/one.txt");
		CHECK(FileSystem::ToString(deep[2]) == "zero.txt");

		CHECK(FileSystem::ListFiles(directory / "missing", true).empty());
	}

	SECTION("Copy duplicates files and directory trees")
	{
		REQUIRE(FileSystem::Copy(directory / "zero.txt", directory / "copies" / "zero-copy.txt"));
		CHECK(FileSystem::ReadFileText(directory / "copies" / "zero-copy.txt").value() == "0");

		// Copying over an existing file replaces it.
		REQUIRE(FileSystem::WriteFileText(directory / "copies" / "zero-copy.txt", "old"));
		REQUIRE(FileSystem::Copy(directory / "zero.txt", directory / "copies" / "zero-copy.txt"));
		CHECK(FileSystem::ReadFileText(directory / "copies" / "zero-copy.txt").value() == "0");

		REQUIRE(FileSystem::Copy(directory / "a", directory / "a-copy"));
		CHECK(FileSystem::ReadFileText(directory / "a-copy" / "one.txt").value() == "1");
		CHECK(FileSystem::ReadFileText(directory / "a-copy" / "b" / "c" / "two.txt").value() == "2");

		CHECK_FALSE(FileSystem::Copy(directory / "missing.txt", directory / "nowhere.txt"));
	}

	SECTION("Move renames files and directories")
	{
		REQUIRE(FileSystem::Move(directory / "zero.txt", directory / "moved" / "renamed.txt"));
		CHECK_FALSE(FileSystem::Exists(directory / "zero.txt"));
		CHECK(FileSystem::ReadFileText(directory / "moved" / "renamed.txt").value() == "0");

		REQUIRE(FileSystem::Move(directory / "a", directory / "a-moved"));
		CHECK_FALSE(FileSystem::Exists(directory / "a"));
		CHECK(FileSystem::ReadFileText(directory / "a-moved" / "b" / "c" / "two.txt").value() == "2");

		CHECK_FALSE(FileSystem::Move(directory / "missing.txt", directory / "nowhere.txt"));
	}

	SECTION("Remove deletes files and whole trees")
	{
		REQUIRE(FileSystem::Remove(directory / "zero.txt"));
		CHECK_FALSE(FileSystem::Exists(directory / "zero.txt"));

		REQUIRE(FileSystem::Remove(directory / "a"));
		CHECK_FALSE(FileSystem::Exists(directory / "a"));
	}

	SECTION("Remove deletes a link, not what it points to")
	{
		if (!Tests::CreateDirectoryLink(directory / "a", directory / "link"))
			SKIP("Links to directories cannot be created here");

		CHECK(FileSystem::ReadFileText(directory / "link" / "one.txt").value() == "1");

		// A tree that contains the link.
		REQUIRE(FileSystem::CreateDirectories(directory / "tree"));
		REQUIRE(Tests::CreateDirectoryLink(directory / "a", directory / "tree" / "link"));
		REQUIRE(FileSystem::Remove(directory / "tree"));
		CHECK_FALSE(FileSystem::Exists(directory / "tree"));
		CHECK(FileSystem::ReadFileText(directory / "a" / "one.txt").value() == "1");

		// The link itself.
		REQUIRE(FileSystem::Remove(directory / "link"));
		CHECK_FALSE(FileSystem::Exists(directory / "link"));
		CHECK(FileSystem::ReadFileText(directory / "a" / "one.txt").value() == "1");
		CHECK(FileSystem::ReadFileText(nested / "two.txt").value() == "2");
	}
}

TEST_CASE("FileSystem converts paths to and from UTF-8", "[core][filesystem]")
{
	const std::filesystem::path path = std::filesystem::path("Assets") / "Sprites" / "player.png";
	CHECK(FileSystem::ToString(path) == "Assets/Sprites/player.png");
	CHECK(FileSystem::ToPath("Assets/Sprites/player.png") == path);

	// Non-ASCII names survive the round trip (U+00E9, U+4E16).
	const std::string utf8 = "caf\xC3\xA9/\xE4\xB8\x96.txt";
	CHECK(FileSystem::ToString(FileSystem::ToPath(utf8)) == utf8);

	const std::filesystem::path directory = Tests::CreateCleanDirectory("FileSystem-Unicode");
	const std::filesystem::path file = directory / FileSystem::ToPath(utf8);
	REQUIRE(FileSystem::WriteFileText(file, "unicode"));
	CHECK(FileSystem::ReadFileText(file).value() == "unicode");
}

TEST_CASE("FileSystem finds the directory where applications keep the files of the user", "[core][filesystem]")
{
	const std::filesystem::path directory = FileSystem::GetUserDataDirectory();
	REQUIRE_FALSE(directory.empty());
	CHECK(directory.is_absolute());

#ifdef ST_PLATFORM_LINUX
	// The XDG Base Directory Specification has the environment name the directory, when it
	// names it with an absolute path.
	{
		const Tests::ScopedEnvironmentValue dataHome("XDG_DATA_HOME", "/srv/strata/data");
		CHECK(FileSystem::GetUserDataDirectory() == std::filesystem::path("/srv/strata/data"));
	}
	{
		const Tests::ScopedEnvironmentValue dataHome("XDG_DATA_HOME", "relative/data");
		CHECK(FileSystem::GetUserDataDirectory() != std::filesystem::path("relative/data"));
		CHECK(FileSystem::GetUserDataDirectory().is_absolute());
	}
#endif
}

TEST_CASE("FileSystem locates the running executable", "[core][filesystem]")
{
	const std::filesystem::path executable = FileSystem::GetExecutablePath();
	REQUIRE_FALSE(executable.empty());
	CHECK(executable.is_absolute());
	CHECK(FileSystem::IsFile(executable));
	CHECK(executable.stem() == "StrataTests");
	CHECK(FileSystem::GetExecutableDirectory() == executable.parent_path());
}

TEST_CASE("FileSystem changes files as std::filesystem does, and logs nothing when it fails", "[core][filesystem]")
{
	const std::filesystem::path directory = Tests::CreateCleanDirectory("FileSystem-Changes");
	REQUIRE(FileSystem::WriteFileText(directory / "a" / "one.txt", "1"));
	REQUIRE(FileSystem::WriteFileText(directory / "a" / "b" / "two.txt", "2"));
	REQUIRE(FileSystem::WriteFileText(directory / "zero.txt", "0"));
	REQUIRE(FileSystem::WriteFileText(directory / "other.txt", "other"));

	const Tests::ScopedErrorCounter errors;
	std::error_code error;

	SECTION("Rename moves files and directories")
	{
		FileSystem::Rename(directory / "zero.txt", directory / "renamed.txt", error);
		CHECK_FALSE(error);
		CHECK(FileSystem::ReadFileText(directory / "renamed.txt").value() == "0");
		FileSystem::Rename(directory / "a", directory / "c", error);
		CHECK_FALSE(error);
		CHECK(FileSystem::ReadFileText(directory / "c" / "b" / "two.txt").value() == "2");

		FileSystem::Rename(directory / "missing.txt", directory / "nowhere.txt", error);
		CHECK(error);

		// No system puts a file in the place of a directory, which is no reason to wait.
		const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
		FileSystem::Rename(directory / "renamed.txt", directory / "c", error);
		CHECK(error);
		CHECK(std::chrono::steady_clock::now() - start < FileSystem::RetryTime / 2);
		CHECK(FileSystem::ReadFileText(directory / "renamed.txt").value() == "0");
	}

	SECTION("CopyNewFile copies a file to where nothing is")
	{
		FileSystem::CopyNewFile(directory / "zero.txt", directory / "copy.txt", error);
		CHECK_FALSE(error);
		CHECK(FileSystem::ReadFileText(directory / "copy.txt").value() == "0");

		FileSystem::CopyNewFile(directory / "zero.txt", directory / "other.txt", error);
		CHECK(error);
		CHECK(FileSystem::ReadFileText(directory / "other.txt").value() == "other");
		FileSystem::CopyNewFile(directory / "missing.txt", directory / "nothing.txt", error);
		CHECK(error);
		CHECK_FALSE(FileSystem::Exists(directory / "nothing.txt"));
	}

	SECTION("RemoveEntry deletes a file or an empty directory")
	{
		FileSystem::RemoveEntry(directory / "zero.txt", error);
		CHECK_FALSE(error);
		CHECK_FALSE(FileSystem::Exists(directory / "zero.txt"));
		FileSystem::RemoveEntry(directory / "zero.txt", error);
		CHECK_FALSE(error);

		// A directory that holds files stays, which is no reason to wait either.
		const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
		FileSystem::RemoveEntry(directory / "a", error);
		CHECK(error);
		CHECK(std::chrono::steady_clock::now() - start < FileSystem::RetryTime / 2);
		CHECK(FileSystem::IsFile(directory / "a" / "one.txt"));

		REQUIRE(FileSystem::CreateDirectories(directory / "empty"));
		FileSystem::RemoveEntry(directory / "empty", error);
		CHECK_FALSE(error);
		CHECK_FALSE(FileSystem::Exists(directory / "empty"));
	}

	SECTION("RemoveTree deletes a directory with everything in it")
	{
		FileSystem::RemoveTree(directory / "a", error);
		CHECK_FALSE(error);
		CHECK_FALSE(FileSystem::Exists(directory / "a"));
		FileSystem::RemoveTree(directory / "a", error);
		CHECK_FALSE(error);
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("FileSystem changes files once other programs let go of them", "[core][filesystem]")
{
	const std::filesystem::path directory = Tests::CreateCleanDirectory("FileSystem-InUse");
	const std::filesystem::path level = directory / "Game" / "Data" / "level.txt";
	REQUIRE(FileSystem::WriteFileText(level, "level"));
	REQUIRE(FileSystem::WriteFileText(directory / "save.txt", "old"));

	const Tests::ScopedErrorCounter errors;
	std::error_code error;

	// Every section makes sure first that Windows refuses the change while the file is open.
	SECTION("A directory that holds a file in use is moved")
	{
		// As search indexers and virus scanners open files: sharing them for everything.
		Tests::HeldFile held(level, Tests::HeldFile::Sharing::Everything);
#ifdef ST_PLATFORM_WINDOWS
		std::filesystem::rename(directory / "Game", directory / "Moved", error);
		REQUIRE(error);
#endif
		held.LetGoAfter(Tests::HeldFile::Moment);
		CHECK(FileSystem::Move(directory / "Game", directory / "Moved"));
		CHECK(FileSystem::ReadFileText(directory / "Moved" / "Data" / "level.txt").value() == "level");
	}

	SECTION("A directory that holds a file in use changes the case of its name")
	{
		Tests::HeldFile held(level, Tests::HeldFile::Sharing::Everything);
#ifdef ST_PLATFORM_WINDOWS
		std::filesystem::rename(directory / "Game", directory / "GAME", error);
		REQUIRE(error);
#endif
		held.LetGoAfter(Tests::HeldFile::Moment);
		CHECK(FileSystem::Move(directory / "Game", directory / "GAME"));
		CHECK(FileSystem::ReadFileText(directory / "GAME" / "Data" / "level.txt").value() == "level");

		std::vector<std::string> names;
		for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(directory))
			names.push_back(FileSystem::ToString(entry.path().filename()));
		std::sort(names.begin(), names.end());
		CHECK(names == std::vector<std::string>{ "GAME", "save.txt" });
	}

	SECTION("A file in use is replaced")
	{
		Tests::HeldFile held(directory / "save.txt", Tests::HeldFile::Sharing::AllButDeletion);
#ifdef ST_PLATFORM_WINDOWS
		std::filesystem::rename(level, directory / "save.txt", error);
		REQUIRE(error);
#endif
		held.LetGoAfter(Tests::HeldFile::Moment);
		CHECK(FileSystem::WriteFileText(directory / "save.txt", "new"));
		CHECK(FileSystem::ReadFileText(directory / "save.txt").value() == "new");
	}

	SECTION("A directory that holds a file in use is deleted")
	{
		Tests::HeldFile held(level, Tests::HeldFile::Sharing::AllButDeletion);
#ifdef ST_PLATFORM_WINDOWS
		std::filesystem::remove(level, error);
		REQUIRE(error);
#endif
		held.LetGoAfter(Tests::HeldFile::Moment);
		CHECK(FileSystem::Remove(directory / "Game"));
		CHECK_FALSE(FileSystem::Exists(directory / "Game"));
	}

	SECTION("A file in use is copied")
	{
		Tests::HeldFile held(directory / "save.txt", Tests::HeldFile::Sharing::Nothing);
#ifdef ST_PLATFORM_WINDOWS
		std::filesystem::copy_file(directory / "save.txt", directory / "first.txt", error);
		REQUIRE(error);
#endif
		held.LetGoAfter(Tests::HeldFile::Moment);
		FileSystem::CopyNewFile(directory / "save.txt", directory / "copy.txt", error);
		CHECK_FALSE(error);
		CHECK(FileSystem::ReadFileText(directory / "copy.txt").value() == "old");
	}

	SECTION("A directory that holds a file in use is copied")
	{
		Tests::HeldFile held(level, Tests::HeldFile::Sharing::Nothing);
#ifdef ST_PLATFORM_WINDOWS
		std::filesystem::copy_file(level, directory / "first.txt", error);
		REQUIRE(error);
#endif
		held.LetGoAfter(Tests::HeldFile::Moment);
		CHECK(FileSystem::Copy(directory / "Game", directory / "Copy"));
		CHECK(FileSystem::ReadFileText(directory / "Copy" / "Data" / "level.txt").value() == "level");
	}

	CHECK(errors.GetErrorCount() == 0);
}

#ifdef ST_PLATFORM_WINDOWS
TEST_CASE("FileSystem does not wait for what Windows refuses for good, such as replacing read-only files", "[core][filesystem]")
{
	const std::filesystem::path directory = Tests::CreateCleanDirectory("FileSystem-ReadOnly");
	const std::filesystem::path scene = directory / "Scene.txt";
	REQUIRE(FileSystem::WriteFileText(scene, "old"));
	REQUIRE(FileSystem::WriteFileText(directory / "New.txt", "new"));

	// As version control leaves the files that nobody works on.
	const std::filesystem::perms writable = std::filesystem::perms::owner_write | std::filesystem::perms::group_write | std::filesystem::perms::others_write;
	std::filesystem::permissions(scene, writable, std::filesystem::perm_options::remove);

	const Tests::ScopedErrorCounter errors;
	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	CHECK_FALSE(FileSystem::WriteFileText(scene, "newer"));
	CHECK_FALSE(FileSystem::Copy(directory / "New.txt", scene));
	CHECK(std::chrono::steady_clock::now() - start < FileSystem::RetryTime / 2);
	CHECK(errors.GetErrorCount() == 2);
	CHECK(FileSystem::ReadFileText(scene).value() == "old");
	CHECK(FileSystem::ListFiles(directory, false) == std::vector<std::filesystem::path>{ "New.txt", "Scene.txt" });

	// Deleting it is no change of what it holds.
	CHECK(FileSystem::Remove(scene));
	CHECK_FALSE(FileSystem::Exists(scene));
}
#endif

TEST_CASE("FileSystem gives up on a change that another program keeps from being made, where the system needs that", "[core][filesystem]")
{
	const std::filesystem::path directory = Tests::CreateCleanDirectory("FileSystem-KeptInUse");
	REQUIRE(FileSystem::WriteFileText(directory / "Game" / "level.txt", "level"));
	const Tests::HeldFile held(directory / "Game" / "level.txt", Tests::HeldFile::Sharing::Everything);

	const Tests::ScopedErrorCounter errors;
	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
#ifdef ST_PLATFORM_WINDOWS
	// Windows renames no directory that holds a file in use, however long the change waits.
	CHECK_FALSE(FileSystem::Move(directory / "Game", directory / "Moved"));
	CHECK(std::chrono::steady_clock::now() - start >= FileSystem::RetryTime);
	CHECK(errors.GetErrorCount() == 1);
	CHECK(FileSystem::IsFile(directory / "Game" / "level.txt"));
#else
	// Other systems rename it at once.
	CHECK(FileSystem::Move(directory / "Game", directory / "Moved"));
	CHECK(std::chrono::steady_clock::now() - start < FileSystem::RetryTime / 2);
	CHECK(errors.GetErrorCount() == 0);
	CHECK(FileSystem::IsFile(directory / "Moved" / "level.txt"));
#endif
}
