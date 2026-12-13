#include "TestUtils.h"
#include "Core/StdioEcho.h"
#include "Debug/CrashScenarios.h"
#include "Editor/Terminal/TerminalScenarios.h"

#include <Strata/Core/CommandLine.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Log.h>
#include <Strata/Debug/CrashHandler.h>
#include <Strata/Utils/PlatformUtils.h>

#include <catch2/catch_config.hpp>
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_case_info.hpp>
#include <catch2/interfaces/catch_interfaces_registry_hub.hpp>
#include <catch2/interfaces/catch_interfaces_testcase.hpp>
#include <catch2/internal/catch_test_case_registry_impl.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

	// Tells the engine's crash handler which test runs, for its reports. Catch2 leaves crashes
	// to it (see cmake/StrataDependencies.cmake).
	class CrashReportListener : public Catch::EventListenerBase
	{
	public:
		using Catch::EventListenerBase::EventListenerBase;

		void testCaseStarting(const Catch::TestCaseInfo& testInfo) override
		{
			Strata::CrashHandler::SetActivity("test case '" + testInfo.name + "'");
		}

		void testCaseEnded(const Catch::TestCaseStats&) override
		{
			Strata::CrashHandler::SetActivity({});
		}
	};

	CATCH_REGISTER_LISTENER(CrashReportListener)

}

int main(int argc, char* argv[])
{
	Strata::PlatformUtils::DisableErrorDialogs();
	Strata::CrashHandler::Install();

	// "StrataTests --crash <scenario>" is how the crash handler tests run this executable as a
	// child process that dies on purpose.
	if (argc == 3 && std::string_view(argv[1]) == "--crash")
		return Strata::Tests::RunCrashScenario(argv[2]);

	// "StrataTests --stdio <mode>" answers the lines of its standard input through a
	// StdioChannel, for the tests of StdioChannel (see RunStdioEcho).
	if (argc == 3 && std::string_view(argv[1]) == "--stdio")
		return Strata::Tests::RunStdioEcho(argv[2]);

	// "StrataTests --terminal <scenario>" is the program on the other end of a terminal, for
	// the tests of PseudoTerminal (see RunTerminalScenario). Arguments after the scenario are
	// those that the editor adds to the programs it runs, which the scenarios leave alone.
	if (argc >= 3 && std::string_view(argv[1]) == "--terminal")
		return Strata::Tests::RunTerminalScenario(argv[2]);

	// "StrataTests --arguments ..." prints the arguments as CommandLine reads them, one to a
	// line in angle brackets, for the tests of CommandLine.
	if (argc >= 2 && std::string_view(argv[1]) == "--arguments")
	{
		for (const std::string& argument : Strata::CommandLine::GetArguments(argc, argv))
			std::printf("<%s>\n", argument.c_str());
		return 0;
	}

	Catch::Session session;
	const int commandLine = session.applyCommandLine(argc, argv);
	if (commandLine != 0)
		return commandLine;

	// The console belongs to Catch2's report; engine output goes to a log file next to the
	// results. A run of one test alone, as every run that CTest starts is, logs into a file of
	// that test, so that runs at once keep apart, and a run that only lists logs nothing.
	Strata::LogSpecification logSpecification;
	logSpecification.FilePath.clear();
	const Catch::ConfigData& options = session.configData();
	if (!options.listTests && !options.listTags && !options.listReporters && !options.listListeners && !options.showHelp && !options.libIdentify)
	{
		// Catch2 settles the tests of shards, and of runs that take tags from the names of
		// files, once it has checked what it was given: such runs log as runs of several tests.
		std::vector<Catch::TestCaseHandle> tests;
		if (options.shardCount == 1 && options.shardIndex == 0 && !options.filenamesAsTags)
		{
			const Catch::Config& config = session.config();
			tests = Catch::filterTests(Catch::getRegistryHub().getTestCaseRegistry().getAllTests(), config.testSpec(), config);
		}

		const std::filesystem::path output = Strata::Tests::GetOutputDirectory();
		if (tests.size() == 1)
			logSpecification.FilePath = output / "Logs" / Strata::FileSystem::ToPath(Strata::Tests::GetLogFileName(tests.front().getTestCaseInfo().name));
		else
			logSpecification.FilePath = output / "StrataTests.log";

		std::error_code error;
		std::filesystem::create_directories(logSpecification.FilePath.parent_path(), error);
	}
	logSpecification.Console = false;
	// Everything is logged, so tests behave the same in every build configuration.
	logSpecification.Level = Strata::LogLevel::Trace;
	Strata::Log::Init(logSpecification);

	// A failed engine assertion fails the current test instead of aborting the whole run.
	Strata::Tests::InstallAssertionHandler();

	const int result = session.run();

	Strata::Log::Shutdown();
	return result;
}
