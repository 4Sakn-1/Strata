#include "TestUtils.h"

#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Log.h>
#include <Strata/Core/LogFile.h>

#include <catch2/catch_test_macros.hpp>

#include <glm/glm.hpp>

#include <filesystem>
#include <optional>
#include <string>

using namespace Strata;

namespace {

	const LogMessage* FindMessage(const std::vector<LogMessage>& history, const std::string& text)
	{
		for (const LogMessage& message : history)
		{
			if (message.Message == text)
				return &message;
		}
		return nullptr;
	}

}

TEST_CASE("Log records messages in the history", "[core][log]")
{
	Log::ClearHistory();
	CHECK(Log::GetHistory().empty());

	ST_CORE_INFO("core message {0}", 42);
	ST_WARN("client message {0}", "hello");
	ST_TRACE("trace message");

	const std::vector<LogMessage> history = Log::GetHistory();
	REQUIRE(history.size() == 3);

	CHECK(history[0].Level == LogLevel::Info);
	CHECK(history[0].Logger == "STRATA");
	CHECK(history[0].Message == "core message 42");

	CHECK(history[1].Level == LogLevel::Warn);
	CHECK(history[1].Logger == "APP");
	CHECK(history[1].Message == "client message hello");

	CHECK(history[2].Level == LogLevel::Trace);
	CHECK(history[2].Time.time_since_epoch().count() > 0);

	Log::ClearHistory();
	CHECK(Log::GetHistory().empty());
}

TEST_CASE("Log discards messages below its level", "[core][log]")
{
	// The test runner logs everything, whatever the build configuration.
	REQUIRE(Log::GetLevel() == LogLevel::Trace);

	Log::ClearHistory();
	const uint64_t infos = Log::GetMessageCount(LogLevel::Info);

	Log::SetLevel(LogLevel::Warn);
	CHECK(Log::GetLevel() == LogLevel::Warn);

	ST_CORE_TRACE("discarded trace message");
	ST_INFO("discarded info message");
	ST_CORE_WARN("kept warning");

	Log::SetLevel(LogLevel::Trace);
	CHECK(Log::GetLevel() == LogLevel::Trace);

	ST_TRACE("kept trace message");

	const std::vector<LogMessage> history = Log::GetHistory();
	REQUIRE(history.size() == 2);
	CHECK(history[0].Message == "kept warning");
	CHECK(history[1].Message == "kept trace message");

	// Discarded messages are not counted either.
	CHECK(Log::GetMessageCount(LogLevel::Info) == infos);

	Log::ClearHistory();
}

TEST_CASE("Log level defaults follow the build configuration", "[core][log]")
{
	// Shipped games do not pay for diagnostic chatter.
#ifdef ST_DIST
	CHECK(LogSpecification().Level == LogLevel::Info);
#else
	CHECK(LogSpecification().Level == LogLevel::Trace);
#endif
}

TEST_CASE("Log counts messages per level", "[core][log]")
{
	const uint64_t warnings = Log::GetMessageCount(LogLevel::Warn);
	const uint64_t infos = Log::GetMessageCount(LogLevel::Info);

	ST_CORE_WARN("counted warning");
	ST_WARN("another counted warning");
	ST_INFO("counted info");

	CHECK(Log::GetMessageCount(LogLevel::Warn) == warnings + 2);
	CHECK(Log::GetMessageCount(LogLevel::Info) == infos + 1);

	// Counters are not affected by clearing the history.
	Log::ClearHistory();
	CHECK(Log::GetMessageCount(LogLevel::Warn) == warnings + 2);
}

TEST_CASE("Log gives the messages logged since a count", "[core][log]")
{
	const uint64_t before = Log::GetMessageCount();
	LogExcerpt excerpt = Log::GetHistorySince(before);
	CHECK(excerpt.Messages.empty());
	CHECK(excerpt.End == before);
	CHECK(excerpt.Missing == 0);

	ST_CORE_TRACE("since trace");
	ST_INFO("since info");
	ST_CORE_ERROR("deliberate test error since");
	CHECK(Log::GetMessageCount() == before + 3);

	excerpt = Log::GetHistorySince(before);
	REQUIRE(excerpt.Messages.size() == 3);
	CHECK(excerpt.Messages[0].Message == "since trace");
	CHECK(excerpt.Messages[0].Level == LogLevel::Trace);
	CHECK(excerpt.Messages[1].Message == "since info");
	CHECK(excerpt.Messages[1].Logger == "APP");
	CHECK(excerpt.Messages[2].Message == "deliberate test error since");
	CHECK(excerpt.Messages[2].Level == LogLevel::Error);
	CHECK(excerpt.End == before + 3);
	CHECK(excerpt.Missing == 0);

	excerpt = Log::GetHistorySince(before + 2);
	REQUIRE(excerpt.Messages.size() == 1);
	CHECK(excerpt.Messages[0].Message == "deliberate test error since");
	CHECK(Log::GetHistorySince(before + 3).Messages.empty());

	// A count from the future has nothing after it.
	excerpt = Log::GetHistorySince(before + 100);
	CHECK(excerpt.Messages.empty());
	CHECK(excerpt.End == before + 3);
	CHECK(excerpt.Missing == 0);

	// The messages go as far back as the history does, and the rest are missing.
	Log::ClearHistory();
	CHECK(Log::GetMessageCount() == before + 3);
	excerpt = Log::GetHistorySince(before);
	CHECK(excerpt.Messages.empty());
	CHECK(excerpt.Missing == 3);
	ST_INFO("after the clear");
	excerpt = Log::GetHistorySince(before);
	REQUIRE(excerpt.Messages.size() == 1);
	CHECK(excerpt.Messages[0].Message == "after the clear");
	CHECK(excerpt.End == before + 4);
	CHECK(excerpt.Missing == 3);

	const size_t capacity = LogSpecification().HistoryCapacity;
	const uint64_t full = Log::GetMessageCount();
	for (size_t i = 0; i < capacity + 5; i++)
		ST_TRACE("since bounded {0}", i);
	excerpt = Log::GetHistorySince(full);
	REQUIRE(excerpt.Messages.size() == capacity);
	CHECK(excerpt.Messages.front().Message == "since bounded 5");
	CHECK(excerpt.End == full + capacity + 5);
	CHECK(excerpt.Missing == 5);

	Log::ClearHistory();
}

TEST_CASE("ScopedErrorCounter sees errors and critical messages", "[core][log]")
{
	const Tests::ScopedErrorCounter counter;
	CHECK(counter.GetErrorCount() == 0);

	ST_CORE_WARN("a warning is not an error");
	CHECK(counter.GetErrorCount() == 0);

	ST_CORE_ERROR("deliberate test error");
	ST_CRITICAL("deliberate test critical");
	CHECK(counter.GetErrorCount() == 2);
}

TEST_CASE("Log formats engine types", "[core][log]")
{
	Log::ClearHistory();

	ST_INFO("{0}", glm::vec2(1.0f, 2.0f));
	ST_INFO("{0}", glm::vec4(1.0f, 2.0f, 3.0f, 4.0f));
	ST_INFO("{0}", glm::mat4(1.0f));
	ST_INFO("{0}", std::filesystem::path("Assets") / "Scenes" / "Main.stscene");

	const std::vector<LogMessage> history = Log::GetHistory();
	REQUIRE(history.size() == 4);
	CHECK(history[0].Message.find("1.0") != std::string::npos);
	CHECK(history[0].Message.find("2.0") != std::string::npos);
	CHECK(history[1].Message.find("4.0") != std::string::npos);
	CHECK(history[2].Message.find("mat4") != std::string::npos);
	CHECK(history[3].Message == "Assets/Scenes/Main.stscene");

	Log::ClearHistory();
}

TEST_CASE("Log history is bounded", "[core][log]")
{
	Log::ClearHistory();

	// The test runner initializes the log with the default capacity.
	const size_t capacity = LogSpecification().HistoryCapacity;
	for (size_t i = 0; i < capacity + 10; i++)
		ST_TRACE("bounded {0}", i);

	const std::vector<LogMessage> history = Log::GetHistory();
	REQUIRE(history.size() == capacity);
	// The oldest messages were dropped.
	CHECK(FindMessage(history, "bounded 0") == nullptr);
	CHECK(FindMessage(history, "bounded 9") == nullptr);
	CHECK(history.front().Message == "bounded 10");
	CHECK(history.back().Message == "bounded " + std::to_string(capacity + 9));

	Log::ClearHistory();
}

TEST_CASE("Log files hold what the log held when they were opened, and what follows", "[core][log]")
{
	const std::filesystem::path directory = Tests::CreateCleanDirectory("Log-Files");
	const std::filesystem::path first = directory / "Logs" / "Game.log";
	// The second file goes into directories that do not exist yet.
	const std::filesystem::path second = directory / "Deeper" / "Still deeper" / "Second.log";
	REQUIRE(FileSystem::WriteFileText(first, "What an earlier run wrote\n"));

	Log::ClearHistory();
	ST_CORE_INFO("Logged before the files were opened");
	{
		const Scope<LogFile> firstFile = LogFile::Open(first);
		REQUIRE(firstFile);
		CHECK(firstFile->GetPath() == first);
		ST_CORE_WARN("Logged while one file was open: {0}", 1);

		const Scope<LogFile> secondFile = LogFile::Open(second);
		REQUIRE(secondFile);
		ST_INFO("Logged by the application while both files were open");
	}
	ST_CORE_INFO("Logged after the files were closed");

	const std::optional<std::string> firstText = FileSystem::ReadFileText(first);
	REQUIRE(firstText);
	const size_t before = firstText->find("] [info] STRATA: Logged before the files were opened");
	const size_t during = firstText->find("] [warning] STRATA: Logged while one file was open: 1");
	const size_t application = firstText->find("] [info] APP: Logged by the application while both files were open");
	CHECK(before != std::string::npos);
	CHECK(during != std::string::npos);
	CHECK(application != std::string::npos);
	CHECK(before < during);
	CHECK(during < application);
	CHECK(firstText->find("What an earlier run wrote") == std::string::npos);
	CHECK(firstText->find("Logged after the files were closed") == std::string::npos);

	// A file that is opened later starts with all of that too.
	const std::optional<std::string> secondText = FileSystem::ReadFileText(second);
	REQUIRE(secondText);
	CHECK(secondText->find("Logged before the files were opened") != std::string::npos);
	CHECK(secondText->find("Logged while one file was open: 1") != std::string::npos);
	CHECK(secondText->find("Logged by the application while both files were open") != std::string::npos);
	CHECK(secondText->find("Logged after the files were closed") == std::string::npos);

	Log::ClearHistory();
}

TEST_CASE("Log files that cannot be opened leave the log as it was", "[core][log]")
{
	const std::filesystem::path directory = Tests::CreateCleanDirectory("Log-FileRefused");
	REQUIRE(FileSystem::WriteFileText(directory / "File", "Not a directory"));

	const Tests::ScopedWarningCounter warnings;
	const Tests::ScopedErrorCounter errors;
	CHECK(LogFile::Open(directory / "File" / "Game.log") == nullptr);
	CHECK(warnings.GetWarningCount() == 1);
	CHECK(errors.GetErrorCount() == 0);
	CHECK(FileSystem::ReadFileText(directory / "File") == "Not a directory");
}
