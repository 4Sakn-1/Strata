#include "stpch.h"
#include "Strata/Core/Log.h"

#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/null_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <deque>
#include <mutex>

namespace Strata {

	namespace {

		constexpr const char* c_CoreLoggerName = "STRATA";
		constexpr const char* c_ClientLoggerName = "APP";
		constexpr const char* c_ConsolePattern = "%^[%T] %n: %v%$";
		constexpr const char* c_FilePattern = "[%Y-%m-%d %T.%e] [%l] %n: %v";

		LogLevel ToLogLevel(spdlog::level::level_enum level)
		{
			switch (level)
			{
				case spdlog::level::trace:
				case spdlog::level::debug:    return LogLevel::Trace;
				case spdlog::level::info:     return LogLevel::Info;
				case spdlog::level::warn:     return LogLevel::Warn;
				case spdlog::level::err:      return LogLevel::Error;
				case spdlog::level::critical: return LogLevel::Critical;
				default:                      return LogLevel::Info;
			}
		}

		spdlog::level::level_enum ToSpdlogLevel(LogLevel level)
		{
			switch (level)
			{
				case LogLevel::Trace:    return spdlog::level::trace;
				case LogLevel::Info:     return spdlog::level::info;
				case LogLevel::Warn:     return spdlog::level::warn;
				case LogLevel::Error:    return spdlog::level::err;
				case LogLevel::Critical: return spdlog::level::critical;
			}

			return spdlog::level::trace;
		}

		// Records every message in a bounded in-memory history and keeps per-level counters.
		// It also writes the messages into the files of LogFile: the history and the files
		// see the messages in the same order, which lets a file start with the history.
		class HistorySink : public spdlog::sinks::base_sink<std::mutex>
		{
		public:
			explicit HistorySink(size_t capacity)
				: m_Capacity(capacity)
			{
			}

			void AttachFile(const spdlog::sink_ptr& file)
			{
				std::scoped_lock<std::mutex> lock(mutex_);
				for (const LogMessage& message : m_Messages)
				{
					const spdlog::details::log_msg msg(message.Time, spdlog::source_loc(), message.Logger, ToSpdlogLevel(message.Level), message.Message);
					file->log(msg);
				}

				m_Files.push_back(file);
			}

			void DetachFile(const spdlog::sink_ptr& file)
			{
				std::scoped_lock<std::mutex> lock(mutex_);
				std::erase(m_Files, file);
			}

			std::vector<LogMessage> GetMessages()
			{
				std::scoped_lock<std::mutex> lock(mutex_);
				return std::vector<LogMessage>(m_Messages.begin(), m_Messages.end());
			}

			void Clear()
			{
				std::scoped_lock<std::mutex> lock(mutex_);
				m_Messages.clear();
			}

			uint64_t GetCount(LogLevel level) const
			{
				return m_Counts[(size_t)level];
			}

			uint64_t GetTotal()
			{
				std::scoped_lock<std::mutex> lock(mutex_);
				return m_Total;
			}

			LogExcerpt GetMessagesSince(uint64_t count)
			{
				std::scoped_lock<std::mutex> lock(mutex_);
				const uint64_t newer = m_Total - std::min(count, m_Total);
				const size_t taken = (size_t)std::min<uint64_t>(newer, m_Messages.size());

				LogExcerpt excerpt;
				excerpt.Messages.assign(m_Messages.end() - (std::ptrdiff_t)taken, m_Messages.end());
				excerpt.End = m_Total;
				excerpt.Missing = newer - taken;
				return excerpt;
			}
		protected:
			void sink_it_(const spdlog::details::log_msg& msg) override
			{
				LogMessage message;
				message.Level = ToLogLevel(msg.level);
				message.Logger.assign(msg.logger_name.data(), msg.logger_name.size());
				message.Message.assign(msg.payload.data(), msg.payload.size());
				message.Time = msg.time;

				m_Counts[(size_t)message.Level]++;
				m_Total++;

				for (const spdlog::sink_ptr& file : m_Files)
					file->log(msg);

				if (m_Capacity == 0)
					return;

				if (m_Messages.size() >= m_Capacity)
					m_Messages.pop_front();
				m_Messages.push_back(std::move(message));
			}

			void flush_() override
			{
				for (const spdlog::sink_ptr& file : m_Files)
					file->flush();
			}
		private:
			size_t m_Capacity;
			std::deque<LogMessage> m_Messages;
			std::vector<spdlog::sink_ptr> m_Files;
			std::array<std::atomic<uint64_t>, 5> m_Counts = {};
			// Every message, under the lock of the sink, with the history.
			uint64_t m_Total = 0;
		};

		Ref<HistorySink> s_HistorySink;
		std::mutex s_Mutex;
		bool s_Initialized = false;

		Ref<spdlog::logger> CreateLogger(const char* name, const std::vector<spdlog::sink_ptr>& sinks, LogLevel level = LogLevel::Trace)
		{
			auto logger = std::make_shared<spdlog::logger>(name, begin(sinks), end(sinks));
			logger->set_level(ToSpdlogLevel(level));
			logger->flush_on(spdlog::level::warn);
			return logger;
		}

	}

	Ref<spdlog::logger> Log::s_CoreLogger;
	Ref<spdlog::logger> Log::s_ClientLogger;

	void Log::Init(const LogSpecification& specification)
	{
		std::scoped_lock<std::mutex> lock(s_Mutex);

		if (s_Initialized)
			return;

		std::vector<spdlog::sink_ptr> logSinks;

		if (specification.Console)
		{
			auto consoleSink = std::make_shared<spdlog::sinks::stderr_color_sink_mt>();
			consoleSink->set_pattern(c_ConsolePattern);
			logSinks.emplace_back(std::move(consoleSink));
		}

		if (!specification.FilePath.empty())
		{
			try
			{
				// spdlog is built with wide file names on Windows, so native() is right everywhere.
				auto fileSink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(specification.FilePath.native(), true);
				fileSink->set_pattern(c_FilePattern);
				logSinks.emplace_back(std::move(fileSink));
			}
			catch (const spdlog::spdlog_ex&)
			{
				// A read-only working directory must not prevent the application from starting.
			}
		}

		s_HistorySink = std::make_shared<HistorySink>(specification.HistoryCapacity);
		logSinks.emplace_back(s_HistorySink);

		s_CoreLogger = CreateLogger(c_CoreLoggerName, logSinks, specification.Level);
		s_ClientLogger = CreateLogger(c_ClientLoggerName, logSinks, specification.Level);
		s_Initialized = true;
	}

	void Log::Shutdown()
	{
		std::scoped_lock<std::mutex> lock(s_Mutex);

		if (s_CoreLogger)
			s_CoreLogger->flush();
		if (s_ClientLogger)
			s_ClientLogger->flush();

		// Anything logged after shutdown (for example from static destructors) is discarded
		// instead of dereferencing a dead logger.
		std::vector<spdlog::sink_ptr> logSinks = { std::make_shared<spdlog::sinks::null_sink_mt>() };
		s_CoreLogger = CreateLogger(c_CoreLoggerName, logSinks);
		s_ClientLogger = CreateLogger(c_ClientLoggerName, logSinks);

		s_HistorySink.reset();
		s_Initialized = false;
	}

	void Log::Flush()
	{
		if (s_CoreLogger)
			s_CoreLogger->flush();
		if (s_ClientLogger)
			s_ClientLogger->flush();
	}

	void Log::SetLevel(LogLevel level)
	{
		// No lock: the loggers store their level atomically.
		GetCoreLogger()->set_level(ToSpdlogLevel(level));
		GetClientLogger()->set_level(ToSpdlogLevel(level));
	}

	LogLevel Log::GetLevel()
	{
		return ToLogLevel(GetCoreLogger()->level());
	}

	std::vector<LogMessage> Log::GetHistory()
	{
		std::scoped_lock<std::mutex> lock(s_Mutex);

		if (!s_HistorySink)
			return {};

		return s_HistorySink->GetMessages();
	}

	void Log::ClearHistory()
	{
		std::scoped_lock<std::mutex> lock(s_Mutex);

		if (s_HistorySink)
			s_HistorySink->Clear();
	}

	uint64_t Log::GetMessageCount(LogLevel level)
	{
		std::scoped_lock<std::mutex> lock(s_Mutex);

		if (!s_HistorySink)
			return 0;

		return s_HistorySink->GetCount(level);
	}

	uint64_t Log::GetMessageCount()
	{
		std::scoped_lock<std::mutex> lock(s_Mutex);

		if (!s_HistorySink)
			return 0;

		return s_HistorySink->GetTotal();
	}

	LogExcerpt Log::GetHistorySince(uint64_t count)
	{
		std::scoped_lock<std::mutex> lock(s_Mutex);

		if (!s_HistorySink)
			return {};

		return s_HistorySink->GetMessagesSince(count);
	}

	spdlog::sink_ptr Log::AttachFile(const std::filesystem::path& file)
	{
		Ref<HistorySink> history;
		{
			std::scoped_lock<std::mutex> lock(s_Mutex);
			history = s_HistorySink;
		}
		ST_CORE_VERIFY(history, "The log has to be initialized before it is written into a file");

		spdlog::sink_ptr sink;
		try
		{
			sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(file.native(), true);
		}
		catch (const spdlog::spdlog_ex& exception)
		{
			ST_CORE_WARN("The log cannot be written to '{0}': {1}", file, exception.what());
			return nullptr;
		}

		sink->set_pattern(c_FilePattern);
		history->AttachFile(sink);
		return sink;
	}

	void Log::DetachFile(const spdlog::sink_ptr& sink)
	{
		Ref<HistorySink> history;
		{
			std::scoped_lock<std::mutex> lock(s_Mutex);
			history = s_HistorySink;
		}

		if (history)
			history->DetachFile(sink);
		sink->flush();
	}

	void Log::CreateFallbackLoggers()
	{
		std::scoped_lock<std::mutex> lock(s_Mutex);

		if (s_CoreLogger && s_ClientLogger)
			return;

		// Logging was used before Log::Init(): fall back to the console so nothing is lost.
		auto consoleSink = std::make_shared<spdlog::sinks::stderr_color_sink_mt>();
		consoleSink->set_pattern(c_ConsolePattern);
		std::vector<spdlog::sink_ptr> logSinks = { consoleSink };

		if (!s_CoreLogger)
			s_CoreLogger = CreateLogger(c_CoreLoggerName, logSinks);
		if (!s_ClientLogger)
			s_ClientLogger = CreateLogger(c_ClientLoggerName, logSinks);
	}

}
