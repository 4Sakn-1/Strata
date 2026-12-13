#pragma once

#include "Strata/Core/Base.h"

#include <chrono>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>

namespace Strata {

	using FloatingPointMicroseconds = std::chrono::duration<double, std::micro>;

	/// One timed scope, as written to the profile.
	struct ProfileResult
	{
		std::string Name;

		FloatingPointMicroseconds Start;
		std::chrono::microseconds ElapsedTime;
		std::thread::id ThreadID;
	};

	/// Records timing scopes to a JSON file that can be opened in chrome://tracing or Perfetto.
	///
	/// Profiling is only compiled in when ST_PROFILE is 1 (the STRATA_ENABLE_PROFILING build
	/// option) and only records while a session is active.
	class Instrumentor
	{
	public:
		Instrumentor(const Instrumentor&) = delete;
		Instrumentor(Instrumentor&&) = delete;

		/// Starts writing a trace to @p filepath, ending any session already in progress.
		void BeginSession(const std::string& name, const std::string& filepath = "results.json");
		/// Finishes the trace file.
		void EndSession();

		/// True between a BeginSession that could open its file and the EndSession after it.
		bool IsSessionActive() const { return m_SessionActive; }

		/// Appends @p result to the trace. Does nothing while no session is active. Safe to call
		/// from any thread.
		void WriteProfile(const ProfileResult& result);

		/// The one instrumentor of the process, made the first time it is asked for.
		static Instrumentor& Get()
		{
			static Instrumentor instance;
			return instance;
		}
	private:
		Instrumentor() = default;
		~Instrumentor();

		void WriteHeader();
		void WriteFooter();

		// Note: you must already own lock on m_Mutex before
		// calling InternalEndSession()
		void InternalEndSession();
	private:
		std::mutex m_Mutex;
		std::string m_SessionName;
		std::ofstream m_OutputStream;
		bool m_SessionActive = false;
	};

	/// Measures the lifetime of a scope and reports it to the Instrumentor.
	class InstrumentationTimer
	{
	public:
		InstrumentationTimer(const char* name);
		~InstrumentationTimer();

		/// Reports the time since construction now rather than at the end of the scope; the
		/// destructor then reports nothing. Call it once at most.
		void Stop();
	private:
		const char* m_Name;
		std::chrono::time_point<std::chrono::steady_clock> m_StartTimepoint;
		bool m_Stopped;
	};

}

// Defined to 1 by the build system when STRATA_ENABLE_PROFILING is ON.
#ifndef ST_PROFILE
	#define ST_PROFILE 0
#endif

#if ST_PROFILE
	// Resolve which function signature macro will be used. Note that this only
	// is resolved when the (pre)compiler starts, so the syntax highlighting
	// could mark the wrong one in your editor!
	#if defined(__GNUC__) || (defined(__MWERKS__) && (__MWERKS__ >= 0x3000)) || (defined(__ICC) && (__ICC >= 600)) || defined(__ghs__)
		#define ST_FUNC_SIG __PRETTY_FUNCTION__
	#elif defined(__FUNCSIG__) || defined(_MSC_VER)
		#define ST_FUNC_SIG __FUNCSIG__
	#else
		#define ST_FUNC_SIG __func__
	#endif

	#define ST_PROFILE_BEGIN_SESSION(name, filepath) ::Strata::Instrumentor::Get().BeginSession(name, filepath)
	#define ST_PROFILE_END_SESSION() ::Strata::Instrumentor::Get().EndSession()
	#define ST_PROFILE_SCOPE_LINE2(name, line) ::Strata::InstrumentationTimer timer##line(name)
	#define ST_PROFILE_SCOPE_LINE(name, line) ST_PROFILE_SCOPE_LINE2(name, line)
	#define ST_PROFILE_SCOPE(name) ST_PROFILE_SCOPE_LINE(name, __LINE__)
	#define ST_PROFILE_FUNCTION() ST_PROFILE_SCOPE(ST_FUNC_SIG)
#else
	#define ST_PROFILE_BEGIN_SESSION(name, filepath)
	#define ST_PROFILE_END_SESSION()
	#define ST_PROFILE_SCOPE(name)
	#define ST_PROFILE_FUNCTION()
#endif
