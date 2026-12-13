#include "stpch.h"
#include "Strata/Core/Assert.h"

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <mutex>

#ifdef ST_PLATFORM_WINDOWS
	#include <Windows.h>
#else
	#include <signal.h>
#endif

namespace Strata {

	namespace {

		std::mutex s_HandlerMutex;
		Assert::FailureHandler s_FailureHandler;
		std::atomic<uint64_t> s_FailureCount = 0;

		bool IsDebuggerAttached()
		{
#ifdef ST_PLATFORM_WINDOWS
			return ::IsDebuggerPresent() != 0;
#else
			return false;
#endif
		}

		void DefaultFailureHandler(const AssertionFailure&)
		{
			// The failure has already been logged; make sure it reaches the log file before stopping.
			Log::Flush();

			if (IsDebuggerAttached())
			{
#ifdef ST_PLATFORM_WINDOWS
				__debugbreak();
#else
				raise(SIGTRAP);
#endif
				return;
			}

			std::abort();
		}

	}

	void Assert::SetFailureHandler(FailureHandler handler)
	{
		std::scoped_lock<std::mutex> lock(s_HandlerMutex);
		s_FailureHandler = std::move(handler);
	}

	void Assert::ReportFailure(bool core, const char* expression, const char* file, int line, std::string message)
	{
		s_FailureCount++;

		AssertionFailure failure;
		failure.Expression = expression;
		failure.File = file;
		failure.Line = line;
		failure.Message = std::move(message);
		failure.Core = core;

		const std::string fileName = std::filesystem::path(file).filename().string();
		const Ref<spdlog::logger>& logger = core ? Log::GetCoreLogger() : Log::GetClientLogger();
		if (logger)
		{
			if (failure.Message.empty())
				logger->critical("Assertion '{0}' failed at {1}:{2}", expression, fileName, line);
			else
				logger->critical("Assertion '{0}' failed at {1}:{2}: {3}", expression, fileName, line, failure.Message);
		}

		FailureHandler handler;
		{
			std::scoped_lock<std::mutex> lock(s_HandlerMutex);
			handler = s_FailureHandler;
		}

		if (handler)
			handler(failure);
		else
			DefaultFailureHandler(failure);
	}

	uint64_t Assert::GetFailureCount()
	{
		return s_FailureCount;
	}

}
