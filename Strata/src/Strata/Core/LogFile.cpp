#include "stpch.h"
#include "Strata/Core/LogFile.h"

namespace Strata {

	Scope<LogFile> LogFile::Open(const std::filesystem::path& file)
	{
		const spdlog::sink_ptr sink = Log::AttachFile(file);
		if (!sink)
			return nullptr;

		return Scope<LogFile>(new LogFile(file, sink));
	}

	LogFile::LogFile(const std::filesystem::path& path, const spdlog::sink_ptr& sink)
		: m_Path(path), m_Sink(sink)
	{
	}

	LogFile::~LogFile()
	{
		Log::DetachFile(m_Sink);
	}

}
