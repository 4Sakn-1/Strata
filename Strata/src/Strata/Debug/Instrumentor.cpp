#include "stpch.h"
#include "Strata/Debug/Instrumentor.h"

#include <iomanip>

namespace Strata {

	namespace {

		// Function signatures contain quotes and backslashes that must not break the JSON output.
		std::string EscapeJson(const std::string& text)
		{
			std::string result;
			result.reserve(text.size());
			for (const char c : text)
			{
				switch (c)
				{
					case '"':  result += '\''; break;
					case '\\': result += '/'; break;
					case '\n':
					case '\r':
					case '\t': result += ' '; break;
					default:   result += c; break;
				}
			}
			return result;
		}

	}

	Instrumentor::~Instrumentor()
	{
		EndSession();
	}

	void Instrumentor::BeginSession(const std::string& name, const std::string& filepath)
	{
		std::lock_guard<std::mutex> lock(m_Mutex);

		if (m_SessionActive)
		{
			// If there is already a current session, then close it before beginning new one.
			// Subsequent profiling output meant for the original session will end up in the
			// newly opened session instead. That's better than having badly formatted
			// profiling output.
			ST_CORE_ERROR("Instrumentor::BeginSession('{0}') when session '{1}' already open.", name, m_SessionName);
			InternalEndSession();
		}

		m_OutputStream.open(filepath);

		if (m_OutputStream.is_open())
		{
			m_SessionName = name;
			m_SessionActive = true;
			WriteHeader();
		}
		else
		{
			ST_CORE_ERROR("Instrumentor could not open results file '{0}'.", filepath);
		}
	}

	void Instrumentor::EndSession()
	{
		std::lock_guard<std::mutex> lock(m_Mutex);
		InternalEndSession();
	}

	void Instrumentor::WriteProfile(const ProfileResult& result)
	{
		std::stringstream json;

		json << std::setprecision(3) << std::fixed;
		json << ",{";
		json << "\"cat\":\"function\",";
		json << "\"dur\":" << (result.ElapsedTime.count()) << ',';
		json << "\"name\":\"" << EscapeJson(result.Name) << "\",";
		json << "\"ph\":\"X\",";
		json << "\"pid\":0,";
		json << "\"tid\":\"" << result.ThreadID << "\",";
		json << "\"ts\":" << result.Start.count();
		json << "}";

		std::lock_guard<std::mutex> lock(m_Mutex);
		if (m_SessionActive)
		{
			m_OutputStream << json.str();
			m_OutputStream.flush();
		}
	}

	void Instrumentor::WriteHeader()
	{
		m_OutputStream << "{\"otherData\": {},\"traceEvents\":[{}";
		m_OutputStream.flush();
	}

	void Instrumentor::WriteFooter()
	{
		m_OutputStream << "]}";
		m_OutputStream.flush();
	}

	void Instrumentor::InternalEndSession()
	{
		if (m_SessionActive)
		{
			WriteFooter();
			m_OutputStream.close();
			m_SessionActive = false;
			m_SessionName.clear();
		}
	}

	InstrumentationTimer::InstrumentationTimer(const char* name)
		: m_Name(name), m_Stopped(false)
	{
		// Reading the clock is skipped entirely when nothing is being recorded.
		if (Instrumentor::Get().IsSessionActive())
			m_StartTimepoint = std::chrono::steady_clock::now();
		else
			m_Stopped = true;
	}

	InstrumentationTimer::~InstrumentationTimer()
	{
		if (!m_Stopped)
			Stop();
	}

	void InstrumentationTimer::Stop()
	{
		auto endTimepoint = std::chrono::steady_clock::now();
		auto highResStart = FloatingPointMicroseconds{ m_StartTimepoint.time_since_epoch() };
		auto elapsedTime = std::chrono::time_point_cast<std::chrono::microseconds>(endTimepoint).time_since_epoch() - std::chrono::time_point_cast<std::chrono::microseconds>(m_StartTimepoint).time_since_epoch();

		Instrumentor::Get().WriteProfile({ m_Name, highResStart, elapsedTime, std::this_thread::get_id() });

		m_Stopped = true;
	}

}
