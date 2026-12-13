#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Core/Log.h"

#include <filesystem>

namespace Strata {

	/// A file the log is written into while the object lives, next to the console and any
	/// other file. It starts with the messages that the history of the log holds (see
	/// Log::GetHistory), so that it also tells what happened before it was opened.
	class LogFile
	{
	public:
		/// Opens @p file in place of what it held, and the directories it is in. Returns null
		/// and logs a warning when the file cannot be opened; the log goes on without it.
		/// Opening a file before Log::Init is a mistake of the caller.
		static Scope<LogFile> Open(const std::filesystem::path& file);

		/// Writes what is left and closes the file.
		~LogFile();

		LogFile(const LogFile&) = delete;
		LogFile& operator=(const LogFile&) = delete;

		/// The file the log is written into, as Open was given it.
		const std::filesystem::path& GetPath() const { return m_Path; }
	private:
		LogFile(const std::filesystem::path& path, const spdlog::sink_ptr& sink);
	private:
		std::filesystem::path m_Path;
		spdlog::sink_ptr m_Sink;
	};

}
