#pragma once

#include "Strata/Core/Base.h"

#include <glm/glm.hpp>
#include <glm/gtx/string_cast.hpp>

#include <spdlog/spdlog.h>
#include <spdlog/fmt/fmt.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

namespace Strata {

	/// Severity of a log message, ordered from least to most severe.
	enum class LogLevel
	{
		Trace = 0, Info, Warn, Error, Critical
	};

	/// A message captured in the in-memory log history.
	struct LogMessage
	{
		LogLevel Level = LogLevel::Info;
		std::string Logger;   ///< "STRATA" for engine messages, "APP" for client and script messages.
		std::string Message;
		std::chrono::system_clock::time_point Time;
	};

	/// What the history holds of the messages that were logged after a point: see
	/// Log::GetHistorySince.
	struct LogExcerpt
	{
		/// The messages, oldest first.
		std::vector<LogMessage> Messages = {};
		/// How many messages had been logged since Init when the excerpt was taken (see
		/// Log::GetMessageCount): the point that the next excerpt goes on from.
		uint64_t End = 0;
		/// How many messages after the point the history no longer held: those that came
		/// before the first of Messages.
		uint64_t Missing = 0;
	};

	/// Options for Log::Init.
	struct LogSpecification
	{
		/// File the log is written to. Leave empty to disable file logging.
		std::filesystem::path FilePath = "Strata.log";
		/// Mirror messages to the console, through the standard error stream: what a program
		/// writes to its standard output is its own, such as the text of --help or the
		/// messages of a protocol (see StdioChannel).
		bool Console = true;
		/// Maximum number of messages kept in the in-memory history.
		size_t HistoryCapacity = 4096;
		/// Messages below this level are discarded. Distribution builds default to Info so
		/// shipped games do not pay for diagnostic chatter.
#ifdef ST_DIST
		LogLevel Level = LogLevel::Info;
#else
		LogLevel Level = LogLevel::Trace;
#endif
	};

	/// Engine-wide logging built on spdlog.
	///
	/// Two loggers exist: the core logger for engine code (ST_CORE_* macros) and the client
	/// logger for applications and scripts (ST_* macros). Every message is also recorded in a
	/// bounded in-memory history that the editor console and automation tools read.
	class Log
	{
	public:
		/// Creates the loggers. Safe to call more than once; later calls are ignored.
		static void Init(const LogSpecification& specification = LogSpecification());
		/// Flushes the loggers and detaches every sink. Messages logged afterwards are discarded.
		static void Shutdown();
		/// Writes buffered messages to all sinks.
		static void Flush();

		/// Discards messages below @p level from now on. Init() starts with the level of its
		/// specification.
		static void SetLevel(LogLevel level);
		/// The lowest level that is currently logged.
		static LogLevel GetLevel();

		/// Logger for engine code. Never null: before Init() it is a console-only logger.
		static Ref<spdlog::logger>& GetCoreLogger()
		{
			if (!s_CoreLogger)
				CreateFallbackLoggers();
			return s_CoreLogger;
		}

		/// Logger for application and script code. Never null: before Init() it is a console-only logger.
		static Ref<spdlog::logger>& GetClientLogger()
		{
			if (!s_ClientLogger)
				CreateFallbackLoggers();
			return s_ClientLogger;
		}

		/// Returns a copy of the in-memory history, oldest message first.
		static std::vector<LogMessage> GetHistory();
		/// Removes every message from the in-memory history.
		static void ClearHistory();
		/// Number of messages logged at exactly @p level since Init (not affected by ClearHistory).
		static uint64_t GetMessageCount(LogLevel level);
		/// Number of messages logged since Init, at every level (not affected by ClearHistory).
		static uint64_t GetMessageCount();
		/// The messages that were logged after the first @p count messages since Init (see
		/// GetMessageCount), those logged since the count was taken, as far as the history
		/// reaches back. A count beyond the messages logged so far has none after it.
		static LogExcerpt GetHistorySince(uint64_t count);
	private:
		static void CreateFallbackLoggers();
		// What LogFile is made of: a file that the log writes the messages of its history
		// into, and then every message that follows, until it is detached. Returns null
		// after logging a warning when the file cannot be opened.
		static spdlog::sink_ptr AttachFile(const std::filesystem::path& file);
		static void DetachFile(const spdlog::sink_ptr& sink);
	private:
		static Ref<spdlog::logger> s_CoreLogger;
		static Ref<spdlog::logger> s_ClientLogger;

		friend class LogFile;
	};

}

// How messages show vectors, matrices and paths. The reference leaves these out: Doxygen
// cannot place a specialization of a template that it has not read.
/// @cond
template<glm::length_t L, typename T, glm::qualifier Q>
struct fmt::formatter<glm::vec<L, T, Q>> : fmt::formatter<std::string>
{
	template<typename FormatContext>
	auto format(const glm::vec<L, T, Q>& vector, FormatContext& context) const
	{
		return fmt::formatter<std::string>::format(glm::to_string(vector), context);
	}
};

template<glm::length_t C, glm::length_t R, typename T, glm::qualifier Q>
struct fmt::formatter<glm::mat<C, R, T, Q>> : fmt::formatter<std::string>
{
	template<typename FormatContext>
	auto format(const glm::mat<C, R, T, Q>& matrix, FormatContext& context) const
	{
		return fmt::formatter<std::string>::format(glm::to_string(matrix), context);
	}
};

template<>
struct fmt::formatter<std::filesystem::path> : fmt::formatter<std::string>
{
	template<typename FormatContext>
	auto format(const std::filesystem::path& path, FormatContext& context) const
	{
		// Always UTF-8 with forward slashes; path::string() would use the ANSI code page on
		// Windows and throws for characters it cannot represent.
		const std::u8string utf8 = path.generic_u8string();
		return fmt::formatter<std::string>::format(std::string(utf8.begin(), utf8.end()), context);
	}
};
/// @endcond

// Core log macros
#define ST_CORE_TRACE(...)    ::Strata::Log::GetCoreLogger()->trace(__VA_ARGS__)
#define ST_CORE_INFO(...)     ::Strata::Log::GetCoreLogger()->info(__VA_ARGS__)
#define ST_CORE_WARN(...)     ::Strata::Log::GetCoreLogger()->warn(__VA_ARGS__)
#define ST_CORE_ERROR(...)    ::Strata::Log::GetCoreLogger()->error(__VA_ARGS__)
#define ST_CORE_CRITICAL(...) ::Strata::Log::GetCoreLogger()->critical(__VA_ARGS__)

// Client log macros
#define ST_TRACE(...)         ::Strata::Log::GetClientLogger()->trace(__VA_ARGS__)
#define ST_INFO(...)          ::Strata::Log::GetClientLogger()->info(__VA_ARGS__)
#define ST_WARN(...)          ::Strata::Log::GetClientLogger()->warn(__VA_ARGS__)
#define ST_ERROR(...)         ::Strata::Log::GetClientLogger()->error(__VA_ARGS__)
#define ST_CRITICAL(...)      ::Strata::Log::GetClientLogger()->critical(__VA_ARGS__)
