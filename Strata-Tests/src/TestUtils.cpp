#include "TestUtils.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Debug/CrashHandler.h>
#include <Strata/Utils/Hash.h>
#include <Strata/Utils/PlatformUtils.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <span>
#include <system_error>

#ifdef ST_PLATFORM_WINDOWS
	#include <Windows.h>
	#include <process.h>
#else
	#include <fcntl.h>
	#include <pthread.h>
	#include <sys/wait.h>
	#include <unistd.h>
#endif

namespace Strata::Tests {

	namespace {

		// Room for the calls of ordinary code many times over, and so little that a function
		// which calls itself some thousand times has used it up.
		constexpr size_t c_SmallStackSize = 256 * 1024;

		struct SmallStackCall
		{
			const std::function<void()>* Function = nullptr;
			std::exception_ptr Exception;
		};

		void RunSmallStackCall(SmallStackCall& call)
		{
			// As every thread of the engine, so that an overflow is reported.
			CrashHandler::PrepareThread();
			try
			{
				(*call.Function)();
			}
			catch (...)
			{
				call.Exception = std::current_exception();
			}
		}

#ifdef ST_PLATFORM_WINDOWS
		unsigned __stdcall SmallStackThread(void* argument)
		{
			RunSmallStackCall(*(SmallStackCall*)argument);
			return 0;
		}
#else
		void* SmallStackThread(void* argument)
		{
			RunSmallStackCall(*(SmallStackCall*)argument);
			return nullptr;
		}
#endif

	}

	void InstallAssertionHandler()
	{
		Assert::SetFailureHandler([](const AssertionFailure& failure)
		{
			std::string message = std::string("Assertion '") + failure.Expression + "' failed";
			if (!failure.Message.empty())
				message += ": " + failure.Message;
			throw AssertionException(message);
		});
	}

	std::filesystem::path GetOutputDirectory()
	{
		const std::string named = PlatformUtils::GetEnvironment("STRATA_TEST_OUTPUT_DIRECTORY");
		const std::filesystem::path directory = FileSystem::ToPath(named.empty() ? std::string_view(STRATA_TEST_OUTPUT_DIR) : std::string_view(named));
		std::error_code error;
		std::filesystem::create_directories(directory, error);
		return directory;
	}

	std::string GetLogFileName(std::string_view testName)
	{
		std::string name;
		name.reserve(testName.size());
		for (const char character : testName)
		{
			const bool kept = (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || (character >= '0' && character <= '9') || std::string_view(" -_.,").find(character) != std::string_view::npos;
			name += kept ? character : '_';
		}

		while (!name.empty() && (name.back() == '.' || name.back() == ' '))
			name.pop_back();

		constexpr std::string_view extension = ".log";
		if (name.size() + extension.size() > LongestLogFileName)
		{
			// Names that begin alike stay apart by the rest of them.
			char hash[16];
			std::snprintf(hash, sizeof(hash), "-%08x", (unsigned)Hash::Crc32(std::span((const uint8_t*)testName.data(), testName.size())));
			name.resize(LongestLogFileName - extension.size() - std::strlen(hash));
			name += hash;
		}
		return name + std::string(extension);
	}

	std::filesystem::path CreateCleanDirectory(const std::string& name)
	{
		const std::filesystem::path directory = GetOutputDirectory() / name;
		std::error_code error;
		FileSystem::RemoveTree(directory, error);
		if (!error)
			std::filesystem::create_directories(directory, error);

		// What an earlier run left behind would make the test fail for a reason of its own.
		if (error)
			FAIL("Could not empty '" << FileSystem::ToString(directory) << "': " << error.message());
		return directory;
	}

	HeldFile::HeldFile(const std::filesystem::path& file, [[maybe_unused]] Sharing sharing)
	{
#ifdef ST_PLATFORM_WINDOWS
		DWORD share = 0;
		switch (sharing)
		{
			case Sharing::Everything:     share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE; break;
			case Sharing::AllButDeletion: share = FILE_SHARE_READ | FILE_SHARE_WRITE; break;
			case Sharing::Nothing:        share = 0; break;
		}
		// A program that looks into new files may have this one open for a moment, which keeps
		// it from being opened without sharing until the program lets go.
		const auto open = [&]() { return ::CreateFileW(file.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr); };
		const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
		HANDLE handle = open();
		DWORD error = ::GetLastError();
		while (handle == INVALID_HANDLE_VALUE && error == ERROR_SHARING_VIOLATION && std::chrono::steady_clock::now() - start < FileSystem::RetryTime)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
			handle = open();
			error = ::GetLastError();
		}
		INFO("Windows refused to open '" << FileSystem::ToString(file) << "' with error " << error);
		REQUIRE(handle != INVALID_HANDLE_VALUE);
		m_Handle = handle;
#else
		m_Descriptor = ::open(file.c_str(), O_RDONLY);
		REQUIRE(m_Descriptor >= 0);
#endif
	}

	HeldFile::~HeldFile()
	{
		if (m_Closer.joinable())
			m_Closer.join();
		Close();
	}

	void HeldFile::LetGoAfter(std::chrono::milliseconds time)
	{
		REQUIRE_FALSE(m_Closer.joinable());
		m_Closer = std::thread([this, time]()
		{
			std::this_thread::sleep_for(time);
			Close();
		});
	}

	void HeldFile::Close()
	{
#ifdef ST_PLATFORM_WINDOWS
		if (m_Handle)
			::CloseHandle(m_Handle);
		m_Handle = nullptr;
#else
		if (m_Descriptor >= 0)
			::close(m_Descriptor);
		m_Descriptor = -1;
#endif
	}

	std::filesystem::path GetDataDirectory()
	{
		return FileSystem::ToPath(STRATA_TEST_DATA_DIR);
	}

	std::filesystem::path GetTestProjectDirectory()
	{
		return FileSystem::ToPath(STRATA_TEST_PROJECT_DIR);
	}

	std::filesystem::path GetSourceDirectory()
	{
		return FileSystem::ToPath(STRATA_SOURCE_DIR);
	}

	std::filesystem::path GetPythonExecutable()
	{
		return FileSystem::ToPath(STRATA_PYTHON_EXECUTABLE);
	}

	bool CreateDirectoryLink(const std::filesystem::path& target, const std::filesystem::path& link)
	{
		std::error_code error;
		std::filesystem::create_directory_symlink(target, link, error);
		if (!error)
			return true;

#ifdef ST_PLATFORM_WINDOWS
		// Symbolic links are reserved for privileged accounts. Junctions link directories
		// just as well and anyone may create them, though only the command interpreter
		// offers a simple way to do it.
		std::filesystem::path nativeTarget = target;
		std::filesystem::path nativeLink = link;
		const std::wstring command = L"mklink /J \"" + nativeLink.make_preferred().wstring() + L"\" \"" + nativeTarget.make_preferred().wstring() + L"\" >nul 2>&1";
		return _wsystem(command.c_str()) == 0;
#else
		return false;
#endif
	}

	ProcessResult RunProcess(const std::filesystem::path& executable, const std::vector<std::string>& arguments, const ProcessOptions& options)
	{
		ProcessResult result;

#ifdef ST_PLATFORM_WINDOWS
		// The command line is run by cmd.exe, which strips the outermost pair of quotes.
		std::wstring command = L"\"\"" + executable.wstring() + L"\"";
		for (const std::string& argument : arguments)
			command += L" \"" + FileSystem::ToPath(argument).wstring() + L"\"";
		if (!options.Input.empty())
			command += L" < \"" + options.Input.wstring() + L"\"";
		command += options.CaptureErrors ? L" 2>&1\"" : L" 2>NUL\"";

		FILE* pipe = _wpopen(command.c_str(), L"rt");
#else
		std::string command = "\"" + FileSystem::ToString(executable) + "\"";
		for (const std::string& argument : arguments)
			command += " \"" + argument + "\"";
		if (!options.Input.empty())
			command += " < \"" + FileSystem::ToString(options.Input) + "\"";
		command += options.CaptureErrors ? " 2>&1" : " 2>/dev/null";

		FILE* pipe = popen(command.c_str(), "r");
#endif
		if (!pipe)
			return result;

		result.Started = true;

		char buffer[4096];
		size_t size = 0;
		while ((size = std::fread(buffer, 1, sizeof(buffer), pipe)) > 0)
			result.Output.append(buffer, size);

#ifdef ST_PLATFORM_WINDOWS
		result.ExitCode = _pclose(pipe);
#else
		// A process killed by a signal has no exit code of its own.
		const int status = pclose(pipe);
		result.ExitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif

		return result;
	}

	std::vector<std::string> SplitLines(std::string_view text)
	{
		std::vector<std::string> lines;
		size_t start = 0;
		while (start <= text.size())
		{
			const size_t end = std::min(text.find('\n', start), text.size());
			std::string_view line = text.substr(start, end - start);
			if (line.ends_with('\r'))
				line.remove_suffix(1);
			lines.emplace_back(line);
			start = end + 1;
		}
		return lines;
	}

	void RunWithSmallStack(const std::function<void()>& function)
	{
		SmallStackCall call;
		call.Function = &function;

#ifdef ST_PLATFORM_WINDOWS
		// Without the flag the size would be that of the part of the stack that is in use
		// from the start, and the stack itself as large as that of any thread.
		const uintptr_t thread = _beginthreadex(nullptr, (unsigned)c_SmallStackSize, &SmallStackThread, &call, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
		if (thread == 0)
			throw std::runtime_error("Could not start a thread with a small stack");

		WaitForSingleObject((HANDLE)thread, INFINITE);
		CloseHandle((HANDLE)thread);
#else
		pthread_attr_t attributes;
		pthread_attr_init(&attributes);
		pthread_attr_setstacksize(&attributes, c_SmallStackSize);

		pthread_t thread;
		const int result = pthread_create(&thread, &attributes, &SmallStackThread, &call);
		pthread_attr_destroy(&attributes);
		if (result != 0)
			throw std::runtime_error("Could not start a thread with a small stack");

		pthread_join(thread, nullptr);
#endif

		if (call.Exception)
			std::rethrow_exception(call.Exception);
	}

	namespace {

		bool SetEnvironmentValue(const std::string& name, const std::string& value)
		{
#ifdef ST_PLATFORM_WINDOWS
			return _putenv_s(name.c_str(), value.c_str()) == 0;
#else
			return setenv(name.c_str(), value.c_str(), 1) == 0;
#endif
		}

		void RemoveEnvironmentValue(const std::string& name)
		{
#ifdef ST_PLATFORM_WINDOWS
			_putenv_s(name.c_str(), "");
#else
			unsetenv(name.c_str());
#endif
		}

	}

	ScopedEnvironmentValue::ScopedEnvironmentValue(const std::string& name, const std::string& value)
		: m_Name(name)
	{
		if (const char* previous = std::getenv(name.c_str()))
			m_Previous = previous;

		if (!SetEnvironmentValue(name, value))
			throw std::runtime_error("Could not set the environment variable '" + name + "'");
	}

	ScopedEnvironmentValue::~ScopedEnvironmentValue()
	{
		if (m_Previous)
			SetEnvironmentValue(m_Name, *m_Previous);
		else
			RemoveEnvironmentValue(m_Name);
	}

	ScopedAssetDirectory::ScopedAssetDirectory(const std::string& name)
		: m_Directory(CreateCleanDirectory(name))
	{
		const Ref<AssetSource> source = AssetSource::OpenDirectory(m_Directory);
		if (!source)
			throw std::runtime_error("Could not open the asset directory '" + FileSystem::ToString(m_Directory) + "'");

		AssetManager::SetSource(source);
	}

	ScopedAssetDirectory::~ScopedAssetDirectory()
	{
		AssetManager::Shutdown();
	}

	void ScopedAssetDirectory::WriteFile(const std::string& path, std::string_view contents) const
	{
		if (!FileSystem::WriteFileText(m_Directory / FileSystem::ToPath(path), contents))
			throw std::runtime_error("Could not write the asset '" + path + "'");

		AssetManager::Refresh();
	}

	void ScopedAssetDirectory::WriteFile(const std::string& path, std::span<const uint8_t> contents) const
	{
		if (!FileSystem::WriteFileBinary(m_Directory / FileSystem::ToPath(path), contents))
			throw std::runtime_error("Could not write the asset '" + path + "'");

		AssetManager::Refresh();
	}

	void ScopedAssetDirectory::WriteImage(const std::string& path, const Image& image) const
	{
		if (!image.SavePNG(m_Directory / FileSystem::ToPath(path)))
			throw std::runtime_error("Could not write the image '" + path + "'");

		AssetManager::Refresh();
	}

	ScopedErrorCounter::ScopedErrorCounter()
		: m_InitialCount(Log::GetMessageCount(LogLevel::Error) + Log::GetMessageCount(LogLevel::Critical))
	{
	}

	uint64_t ScopedErrorCounter::GetErrorCount() const
	{
		return Log::GetMessageCount(LogLevel::Error) + Log::GetMessageCount(LogLevel::Critical) - m_InitialCount;
	}

	ScopedWarningCounter::ScopedWarningCounter()
		: m_InitialCount(Log::GetMessageCount(LogLevel::Warn))
	{
	}

	uint64_t ScopedWarningCounter::GetWarningCount() const
	{
		return Log::GetMessageCount(LogLevel::Warn) - m_InitialCount;
	}

	std::string ScopedWarningCounter::GetLastWarning() const
	{
		const std::vector<LogMessage> history = Log::GetHistory();
		for (auto it = history.rbegin(); it != history.rend(); ++it)
		{
			if (it->Level == LogLevel::Warn)
				return it->Message;
		}

		return {};
	}

}
