#include "TestUtils.h"

#include <Editor/Terminal/PseudoTerminal.h>

#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Log.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <chrono>
#include <sstream>
#include <string>
#include <thread>

#ifdef ST_PLATFORM_WINDOWS
	#include <Windows.h>
#else
	#include <cerrno>
	#include <csignal>
#endif

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;

namespace {

	// Far longer than programs take to answer, also in Debug builds and on busy machines.
	constexpr std::chrono::seconds c_Patience{ 30 };

	PseudoTerminalSpecification Scenario(const std::string& scenario)
	{
		PseudoTerminalSpecification specification;
		specification.Command = { FileSystem::ToString(FileSystem::GetExecutablePath()), "--terminal", scenario };
		return specification;
	}

	// Reads what the program writes into @p output until it holds @p text after the first
	// @p from bytes. Returns false when it does not in time.
	bool ReadUntil(PseudoTerminal& terminal, std::string& output, const std::string& text, size_t from = 0)
	{
		const auto deadline = std::chrono::steady_clock::now() + c_Patience;
		while (output.find(text, from) == std::string::npos)
		{
			if (std::chrono::steady_clock::now() > deadline)
			{
				UNSCOPED_INFO("The terminal did not show '" << text << "' in: " << output);
				return false;
			}
			const std::string read = terminal.Read();
			if (read.empty())
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			output += read;
		}
		return true;
	}

	// Reads what the program writes into @p output until the terminal has ended. Returns
	// false when it does not in time.
	bool ReadUntilEnded(PseudoTerminal& terminal, std::string& output)
	{
		const auto deadline = std::chrono::steady_clock::now() + c_Patience;
		while (!terminal.HasEnded())
		{
			if (std::chrono::steady_clock::now() > deadline)
			{
				UNSCOPED_INFO("The terminal did not end after: " << output);
				return false;
			}
			const std::string read = terminal.Read();
			if (read.empty())
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			output += read;
		}
		output += terminal.Read();
		return true;
	}

	bool IsProcessRunning(uint64_t id)
	{
#ifdef ST_PLATFORM_WINDOWS
		const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)id);
		if (!process)
			return false;
		const bool running = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
		CloseHandle(process);
		return running;
#else
		return kill((pid_t)id, 0) == 0 || errno == EPERM;
#endif
	}

	// Waits for the process to be gone. Returns false when it is not in time.
	bool WaitUntilGone(uint64_t id)
	{
		const auto deadline = std::chrono::steady_clock::now() + c_Patience;
		while (IsProcessRunning(id))
		{
			if (std::chrono::steady_clock::now() > deadline)
				return false;
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
		return true;
	}

}

TEST_CASE("Programs run on terminals and what they write is read", "[editor][terminal]")
{
	ScopedErrorCounter errors;
	const Scope<PseudoTerminal> terminal = PseudoTerminal::Start(Scenario("hello"));
	REQUIRE(terminal);
	CHECK(terminal->GetColumns() == 80);
	CHECK(terminal->GetRows() == 24);

	std::string output;
	CHECK(ReadUntil(*terminal, output, "hello in:1 out:1"));
	CHECK(ReadUntilEnded(*terminal, output));
	CHECK_FALSE(terminal->IsRunning());
	CHECK(terminal->GetExitCode() == 0);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Programs on terminals read what is typed and learn of the size of the terminal", "[editor][terminal]")
{
	const Scope<PseudoTerminal> terminal = PseudoTerminal::Start(Scenario("lines"));
	REQUIRE(terminal);
	CHECK(terminal->IsRunning());
	CHECK_FALSE(terminal->GetExitCode());

	std::string output;
	CHECK(terminal->Write("size\r"));
	CHECK(ReadUntil(*terminal, output, "reported 80x24"));

	// The size that the terminal has already changes nothing.
	terminal->Resize(80, 24);
	terminal->Resize(100, 30);
	CHECK(terminal->GetColumns() == 100);
	CHECK(terminal->GetRows() == 30);
	// The pseudo console of Windows takes the size on in its own time, which may come after
	// the input: the program is asked until it knows.
	const auto deadline = std::chrono::steady_clock::now() + c_Patience;
	while (output.find("reported 100x30") == std::string::npos && std::chrono::steady_clock::now() < deadline)
	{
		const size_t from = output.size();
		CHECK(terminal->Write("size\r"));
		CHECK(ReadUntil(*terminal, output, "reported", from));
		CHECK(ReadUntil(*terminal, output, "\n", output.find("reported", from)));
	}
	CHECK_THAT(output, ContainsSubstring("reported 100x30"));

	CHECK(terminal->Write("exit 7\r"));
	CHECK(ReadUntilEnded(*terminal, output));
	CHECK(terminal->GetExitCode() == 7);
	CHECK_FALSE(terminal->Write("size\r"));
	// A terminal whose program has ended can still be resized, which changes nothing more.
	terminal->Resize(90, 20);
	CHECK(terminal->GetColumns() == 90);
}

TEST_CASE("Programs that read their terminal raw read every byte that is typed", "[editor][terminal]")
{
	const Scope<PseudoTerminal> terminal = PseudoTerminal::Start(Scenario("bytes"));
	REQUIRE(terminal);
	std::string output;
	REQUIRE(ReadUntil(*terminal, output, "bytes ready"));

	const size_t ready = output.size();
	terminal->Write("a");
	REQUIRE(ReadUntil(*terminal, output, "bytes 61", ready));
	const size_t typed = output.size();
	terminal->Write("\x1b[A");
	CHECK(ReadUntil(*terminal, output, "bytes 1b5b41", typed));
}

TEST_CASE("Programs on terminals start in the directory and with the variables that they are given", "[editor][terminal]")
{
	const std::filesystem::path directory = CreateCleanDirectory("Terminal-Environment-\xC3\xBC");
	PseudoTerminalSpecification specification = Scenario("environment");
	specification.WorkingDirectory = directory;
	specification.Environment = { { "STRATA_TERMINAL_TEST", "a value \xC3\xA9" } };
	// Wide enough that no line of the program wraps.
	specification.Columns = PseudoTerminal::MaxSize;
	const Scope<PseudoTerminal> terminal = PseudoTerminal::Start(specification);
	REQUIRE(terminal);

	std::string output;
	CHECK(ReadUntilEnded(*terminal, output));
	CHECK(terminal->GetExitCode() == 0);
	CHECK_THAT(output, ContainsSubstring("variable:a value \xC3\xA9"));
	CHECK_THAT(output, ContainsSubstring("term:xterm-256color"));
	CHECK_THAT(output, ContainsSubstring("directory:" + FileSystem::ToString(directory)));
}

TEST_CASE("Programs that cannot be started on terminals are reported", "[editor][terminal]")
{
	{
		ScopedErrorCounter errors;
		PseudoTerminalSpecification specification;
		specification.Command = { "strata-program-that-is-not-there" };
		CHECK_FALSE(PseudoTerminal::Start(specification));
		CHECK(errors.GetErrorCount() == 1);
	}

	{
		ScopedErrorCounter errors;
		PseudoTerminalSpecification specification;
		specification.Command = { "" };
		CHECK_FALSE(PseudoTerminal::Start(specification));
		CHECK(errors.GetErrorCount() == 1);
	}

	{
		ScopedErrorCounter errors;
		PseudoTerminalSpecification specification = Scenario("hello");
		specification.WorkingDirectory = GetOutputDirectory() / "Terminal-Directory-That-Is-Not-There";
		CHECK_FALSE(PseudoTerminal::Start(specification));
		CHECK(errors.GetErrorCount() == 1);
	}
}

TEST_CASE("Terminals look for programs along the PATH and not in the current directory", "[editor][terminal]")
{
	// A program of that name in the current directory, which may be that of a project.
	const std::filesystem::path directory = CreateCleanDirectory("Terminal-Planted-Program");
	REQUIRE(FileSystem::WriteFileText(directory / "strata-planted-program.exe", ""));
	REQUIRE(FileSystem::WriteFileText(directory / "strata-planted-program", ""));
	const std::filesystem::path previous = std::filesystem::current_path();
	std::filesystem::current_path(directory);

	ScopedErrorCounter errors;
	const uint64_t logged = Log::GetMessageCount();
	PseudoTerminalSpecification specification;
	specification.Command = { "strata-planted-program" };
	const Scope<PseudoTerminal> terminal = PseudoTerminal::Start(specification);
	std::filesystem::current_path(previous);

	CHECK_FALSE(terminal);
	CHECK(errors.GetErrorCount() == 1);
	const LogExcerpt excerpt = Log::GetHistorySince(logged);
	REQUIRE_FALSE(excerpt.Messages.empty());
	CHECK_THAT(excerpt.Messages.back().Message, ContainsSubstring("the program 'strata-planted-program' is not found"));

#ifdef ST_PLATFORM_WINDOWS
	// Entries of the PATH that are empty or relative would lead to the current directory too.
	// Elsewhere an empty entry means the current directory, as it does to the shells there.
	SECTION("Windows leaves out the entries of the PATH that name no directory of their own")
	{
		wchar_t system[MAX_PATH];
		const UINT length = GetSystemDirectoryW(system, MAX_PATH);
		REQUIRE(length > 0);
		REQUIRE(length < MAX_PATH);
		PseudoTerminalSpecification relative;
		relative.Command = { "strata-planted-program" };
		relative.Environment = { { "PATH", FileSystem::ToString(std::filesystem::path(system)) + ";;.;\"\";Relative" } };

		std::filesystem::current_path(directory);
		ScopedErrorCounter relativeErrors;
		const uint64_t before = Log::GetMessageCount();
		const Scope<PseudoTerminal> found = PseudoTerminal::Start(relative);
		std::filesystem::current_path(previous);

		CHECK_FALSE(found);
		CHECK(relativeErrors.GetErrorCount() == 1);
		const LogExcerpt relativeExcerpt = Log::GetHistorySince(before);
		REQUIRE_FALSE(relativeExcerpt.Messages.empty());
		CHECK_THAT(relativeExcerpt.Messages.back().Message, ContainsSubstring("the program 'strata-planted-program' is not found"));

		// The absolute ones are searched, quoted or not.
		relative.Command = { "cmd", "/c", "exit 3" };
		relative.Environment = { { "PATH", ";\"" + FileSystem::ToString(std::filesystem::path(system)) + "\"" } };
		std::filesystem::current_path(directory);
		const Scope<PseudoTerminal> command = PseudoTerminal::Start(relative);
		std::filesystem::current_path(previous);
		CHECK(command);
	}
#endif
}

#ifdef ST_PLATFORM_WINDOWS
TEST_CASE("Terminals on Windows run batch files in cmd, with the arguments as they are or not at all", "[editor][terminal]")
{
	// Batch files pass their arguments on to programs, as those of npm do.
	const std::filesystem::path directory = CreateCleanDirectory("Terminal-Batch-Files");
	const std::string tests = FileSystem::ToString(FileSystem::GetExecutablePath());
	REQUIRE(FileSystem::WriteFileText(directory / "strata-batch.cmd", "@\"" + tests + "\" --arguments %*\r\n"));
	REQUIRE(FileSystem::WriteFileText(directory / "strata-other.bat", "@\"" + tests + "\" --arguments %*\r\n"));

	PseudoTerminalSpecification specification;
	specification.Environment = { { "PATH", FileSystem::ToString(directory) } };
	specification.Columns = 200;
	const auto run = [&](const std::vector<std::string>& command)
	{
		specification.Command = command;
		const Scope<PseudoTerminal> terminal = PseudoTerminal::Start(specification);
		REQUIRE(terminal);
		std::string output;
		REQUIRE(ReadUntilEnded(*terminal, output));
		CHECK(terminal->GetExitCode() == 0);
		return output;
	};

	// Spaces, the characters of cmd and a backslash before the closing quote reach the program.
	const std::string output = run({ "strata-batch", "a b", "C:\\A & B\\", "^!<>|()", "" });
	CHECK_THAT(output, ContainsSubstring("<--arguments>"));
	CHECK_THAT(output, ContainsSubstring("<a b>"));
	CHECK_THAT(output, ContainsSubstring("<C:\\A & B\\>"));
	CHECK_THAT(output, ContainsSubstring("<^!<>|()>"));
	CHECK_THAT(output, ContainsSubstring("<>"));
	CHECK_THAT(run({ "strata-other", "x" }), ContainsSubstring("<x>"));
	CHECK_THAT(run({ FileSystem::ToString(directory / "strata-batch.cmd"), "y" }), ContainsSubstring("<y>"));

	// What cmd would read differently is refused.
	for (const std::string& argument : { std::string("50%"), std::string("%PATH%"), std::string("say \"hi\""), std::string("two\nlines") })
	{
		INFO("The argument is " << argument);
		ScopedErrorCounter errors;
		const uint64_t logged = Log::GetMessageCount();
		specification.Command = { "strata-batch", argument };
		CHECK_FALSE(PseudoTerminal::Start(specification));
		CHECK(errors.GetErrorCount() == 1);
		const LogExcerpt excerpt = Log::GetHistorySince(logged);
		REQUIRE_FALSE(excerpt.Messages.empty());
		CHECK_THAT(excerpt.Messages.back().Message, ContainsSubstring("cannot hold quotes, percent signs or line breaks"));
	}
}
#endif

TEST_CASE("Sizes of terminals out of range are refused", "[editor][terminal]")
{
	for (const auto& [columns, rows] : { std::pair<uint32_t, uint32_t>{ 0, 24 }, { 80, 0 }, { PseudoTerminal::MaxSize + 1, 24 }, { 80, PseudoTerminal::MaxSize + 1 } })
	{
		PseudoTerminalSpecification specification = Scenario("hello");
		specification.Columns = columns;
		specification.Rows = rows;
		CHECK_THROWS_AS(PseudoTerminal::Start(specification), AssertionException);
	}

	const Scope<PseudoTerminal> terminal = PseudoTerminal::Start(Scenario("lines"));
	REQUIRE(terminal);
	CHECK_THROWS_AS(terminal->Resize(0, 24), AssertionException);
	CHECK_THROWS_AS(terminal->Resize(80, PseudoTerminal::MaxSize + 1), AssertionException);
	terminal->Resize(PseudoTerminal::MaxSize, PseudoTerminal::MaxSize);
	CHECK(terminal->GetColumns() == PseudoTerminal::MaxSize);
}

TEST_CASE("Terminals end the programs that they run and those that the programs started", "[editor][terminal]")
{
	Scope<PseudoTerminal> terminal = PseudoTerminal::Start(Scenario("family"));
	REQUIRE(terminal);

	std::string output;
	REQUIRE(ReadUntil(*terminal, output, "family "));
	REQUIRE(ReadUntil(*terminal, output, "\n"));
	std::istringstream line(output.substr(output.find("family ") + 7));
	uint64_t program = 0;
	uint64_t child = 0;
	line >> program >> child;
	REQUIRE(program != 0);
	REQUIRE(child != 0);
	CHECK(IsProcessRunning(program));
	CHECK(IsProcessRunning(child));

	terminal.reset();
	CHECK(WaitUntilGone(program));
	CHECK(WaitUntilGone(child));
}

TEST_CASE("Programs that write much do not hold up terminals that are not read", "[editor][terminal]")
{
	const Scope<PseudoTerminal> terminal = PseudoTerminal::Start(Scenario("flood"));
	REQUIRE(terminal);

	// What comes meanwhile waits for the program, which waits for it to be read.
	std::this_thread::sleep_for(std::chrono::milliseconds(500));
	std::string output = terminal->Read();
	CHECK(output.size() <= PseudoTerminal::MaxPendingOutput);

	CHECK(ReadUntil(*terminal, output, "flood-end"));
	CHECK(ReadUntilEnded(*terminal, output));
	CHECK(terminal->GetExitCode() == 0);
}

TEST_CASE("Terminals run the shell of the user when they are given no program", "[editor][terminal]")
{
	const std::vector<std::string> shell = PseudoTerminal::GetDefaultShell();
	REQUIRE_FALSE(shell.empty());
	CHECK_FALSE(shell.front().empty());

	const Scope<PseudoTerminal> terminal = PseudoTerminal::Start({});
	REQUIRE(terminal);
	CHECK(terminal->IsRunning());

	// Every shell runs the command line, and exits with the code that it names.
	std::string output;
	CHECK(terminal->Write("exit 5\r"));
	CHECK(ReadUntilEnded(*terminal, output));
	CHECK(terminal->GetExitCode() == 5);
}
