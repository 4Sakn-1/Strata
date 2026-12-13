#include "stpch.h"
#include "Strata/Debug/CrashHandler.h"

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <exception>

#ifdef ST_PLATFORM_WINDOWS
	#include <Windows.h>
	#include <DbgHelp.h>
#else
	#include <cxxabi.h>
	#include <signal.h>
	#include <unistd.h>
	#if __has_include(<execinfo.h>)
		#include <execinfo.h>
		#define ST_HAS_BACKTRACE 1
	#else
		#define ST_HAS_BACKTRACE 0
	#endif
#endif

// Crash reporting runs in a process that is already broken, and it favours a useful report over
// strict async-signal safety: it formats text, allocates and logs. Two things keep that from
// making matters worse: only one report is ever attempted, and a watchdog ends the process if
// the report does not finish (for example because the crash happened while a lock was held).

namespace Strata {

	namespace {

		constexpr size_t c_MaxFrames = 64; // Lines of a stack trace
		constexpr size_t c_MaxActivityLength = 256;
		constexpr unsigned int c_ReportTimeoutSeconds = 10;

		// How deep a crash report looks into the stack: deep enough to get past a runaway
		// recursion and show what started it.
		constexpr size_t c_MaxWalkedFrames = 16384;

		std::atomic<bool> s_Installed = false;
		std::atomic_flag s_Reported = ATOMIC_FLAG_INIT;

		// A fixed buffer: the report must not depend on a std::string that another thread may
		// be in the middle of changing.
		char s_Activity[c_MaxActivityLength] = {};

		bool BeginReport();
		void WriteReport(const char* reason, const std::vector<void*>& addresses, bool firstIsReturnAddress);

#ifdef ST_PLATFORM_WINDOWS

		constexpr DWORD c_CppExceptionCode = 0xE06D7363;
		constexpr UINT c_AbortExitCode = 3; // What abort() ends the process with
		constexpr size_t c_MaxSymbolLength = 512;

		HANDLE s_ReportFinished = nullptr;
		LPTOP_LEVEL_EXCEPTION_FILTER s_PreviousExceptionFilter = nullptr;

		std::mutex s_SymbolMutex; // dbghelp is single-threaded
		bool s_SymbolsInitialized = false;

		DWORD WINAPI ReportWatchdog(LPVOID)
		{
			if (::WaitForSingleObject(s_ReportFinished, c_ReportTimeoutSeconds * 1000) == WAIT_TIMEOUT)
				::TerminateProcess(::GetCurrentProcess(), c_AbortExitCode);

			return 0;
		}

		void StartReportWatchdog()
		{
			if (!s_ReportFinished)
				return;

			const HANDLE thread = ::CreateThread(nullptr, 0, ReportWatchdog, nullptr, 0, nullptr);
			if (thread)
				::CloseHandle(thread);
		}

		void StopReportWatchdog()
		{
			if (s_ReportFinished)
				::SetEvent(s_ReportFinished);
		}

		std::string ToUtf8(const std::wstring& text)
		{
			const int size = ::WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
			if (size <= 0)
				return {};

			std::string result((size_t)size, '\0');
			::WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), result.data(), size, nullptr, nullptr);
			return result;
		}

		// Must be called with s_SymbolMutex held.
		void PrepareSymbols()
		{
			const HANDLE process = ::GetCurrentProcess();
			if (!s_SymbolsInitialized)
			{
				::SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_NO_PROMPTS);
				::SymInitializeW(process, nullptr, TRUE);
				s_SymbolsInitialized = true;
			}
			else
			{
				// Pick up modules loaded since the last stack trace.
				::SymRefreshModuleList(process);
			}
		}

		// Formats a code address the way debuggers do: "Module.exe!Namespace::Function (File.cpp:42)".
		// Must be called with s_SymbolMutex held, after PrepareSymbols.
		std::string DescribeAddress(void* codeAddress, bool isReturnAddress)
		{
			// A return address points behind the call instruction, which may already belong to
			// the next source line or even the next function: look up the call itself.
			const DWORD64 address = (DWORD64)codeAddress;
			const DWORD64 lookupAddress = isReturnAddress && address > 0 ? address - 1 : address;
			const HANDLE process = ::GetCurrentProcess();

			std::wstring text = L"?";
			DWORD64 moduleBase = 0;
			HMODULE module = nullptr;
			wchar_t modulePath[1024];
			if (::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)lookupAddress, &module)
				&& ::GetModuleFileNameW(module, modulePath, (DWORD)std::size(modulePath)) > 0)
			{
				const wchar_t* fileName = std::wcsrchr(modulePath, L'\\');
				text = fileName ? fileName + 1 : modulePath;
				moduleBase = (DWORD64)module;
			}

			alignas(SYMBOL_INFOW) char symbolStorage[sizeof(SYMBOL_INFOW) + c_MaxSymbolLength * sizeof(wchar_t)] = {};
			SYMBOL_INFOW* symbol = (SYMBOL_INFOW*)symbolStorage;
			symbol->SizeOfStruct = sizeof(SYMBOL_INFOW);
			symbol->MaxNameLen = (ULONG)c_MaxSymbolLength;

			wchar_t suffix[64];
			DWORD64 symbolOffset = 0;
			if (::SymFromAddrW(process, lookupAddress, &symbolOffset, symbol))
			{
				text += L'!';
				text += symbol->Name;

				IMAGEHLP_LINEW64 line = {};
				line.SizeOfStruct = sizeof(line);
				DWORD lineOffset = 0;
				if (::SymGetLineFromAddrW64(process, lookupAddress, &lineOffset, &line))
				{
					const wchar_t* fileName = std::wcsrchr(line.FileName, L'\\');
					text += L" (";
					text += fileName ? fileName + 1 : line.FileName;
					std::swprintf(suffix, std::size(suffix), L":%lu)", line.LineNumber);
				}
				else
				{
					std::swprintf(suffix, std::size(suffix), L" + 0x%llx", (unsigned long long)(address - symbol->Address));
				}
			}
			else
			{
				// No symbols: the offset into the module is enough to resolve the address later.
				std::swprintf(suffix, std::size(suffix), L" + 0x%llx", (unsigned long long)(address - moduleBase));
			}

			text += suffix;
			return ToUtf8(text);
		}

		// Code addresses on the calling thread's stack, innermost first, starting
		// @p skipFrames frames above the caller.
		ST_NOINLINE std::vector<void*> CaptureAddresses(size_t skipFrames, size_t maxAddresses)
		{
			std::vector<void*> addresses(maxAddresses);

			// + 1 leaves out this function.
			const USHORT count = ::CaptureStackBackTrace((DWORD)skipFrames + 1, (DWORD)addresses.size(), addresses.data(), nullptr);
			addresses.resize(count);
			return addresses;
		}

		// Code addresses on a thread's stack, starting from the register state it had when it
		// faulted. The first one is the faulting instruction itself.
		std::vector<void*> WalkStack(const CONTEXT& faultContext, HANDLE thread)
		{
			std::scoped_lock<std::mutex> lock(s_SymbolMutex);
			PrepareSymbols();

			CONTEXT context = faultContext; // StackWalk64 updates it while unwinding
			STACKFRAME64 frame = {};
	#if defined(_M_X64)
			const DWORD machine = IMAGE_FILE_MACHINE_AMD64;
			frame.AddrPC.Offset = context.Rip;
			frame.AddrFrame.Offset = context.Rbp;
			frame.AddrStack.Offset = context.Rsp;
	#elif defined(_M_ARM64)
			const DWORD machine = IMAGE_FILE_MACHINE_ARM64;
			frame.AddrPC.Offset = context.Pc;
			frame.AddrFrame.Offset = context.Fp;
			frame.AddrStack.Offset = context.Sp;
	#else
			#error "Unsupported processor architecture!"
	#endif
			frame.AddrPC.Mode = AddrModeFlat;
			frame.AddrFrame.Mode = AddrModeFlat;
			frame.AddrStack.Mode = AddrModeFlat;

			std::vector<void*> addresses;
			const HANDLE process = ::GetCurrentProcess();
			while (addresses.size() < c_MaxWalkedFrames
				&& ::StackWalk64(machine, process, thread, &frame, &context, nullptr, ::SymFunctionTableAccess64, ::SymGetModuleBase64, nullptr)
				&& frame.AddrPC.Offset != 0)
			{
				addresses.push_back((void*)frame.AddrPC.Offset);
			}

			return addresses;
		}

		const char* DescribeException(DWORD code)
		{
			switch (code)
			{
				case EXCEPTION_ACCESS_VIOLATION:      return "Access violation";
				case EXCEPTION_STACK_OVERFLOW:        return "Stack overflow";
				case EXCEPTION_ILLEGAL_INSTRUCTION:   return "Illegal instruction";
				case EXCEPTION_PRIV_INSTRUCTION:      return "Privileged instruction";
				case EXCEPTION_INT_DIVIDE_BY_ZERO:    return "Integer division by zero";
				case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "Array bounds exceeded";
				case EXCEPTION_IN_PAGE_ERROR:         return "Memory page could not be loaded";
				case EXCEPTION_DATATYPE_MISALIGNMENT: return "Misaligned data access";
				case EXCEPTION_BREAKPOINT:            return "Breakpoint reached without a debugger";
				case c_CppExceptionCode:              return "Unhandled C++ exception";
			}

			return nullptr;
		}

		void ReportException(const EXCEPTION_POINTERS* info, HANDLE thread)
		{
			if (!BeginReport())
				return;

			const EXCEPTION_RECORD& record = *info->ExceptionRecord;

			char reason[128];
			if (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record.NumberParameters >= 2)
			{
				const char* operation = "reading";
				if (record.ExceptionInformation[0] == 1)
					operation = "writing";
				else if (record.ExceptionInformation[0] == 8)
					operation = "executing";

				std::snprintf(reason, sizeof(reason), "Access violation %s address 0x%016llx", operation, (unsigned long long)record.ExceptionInformation[1]);
			}
			else if (const char* description = DescribeException(record.ExceptionCode))
			{
				std::snprintf(reason, sizeof(reason), "%s (0x%08lX)", description, record.ExceptionCode);
			}
			else
			{
				std::snprintf(reason, sizeof(reason), "Unhandled structured exception 0x%08lX", record.ExceptionCode);
			}

			WriteReport(reason, WalkStack(*info->ContextRecord, thread), false);
		}

		struct ExceptionReportRequest
		{
			const EXCEPTION_POINTERS* Info = nullptr;
			HANDLE Thread = nullptr;
		};

		DWORD WINAPI ReportExceptionThread(LPVOID parameter)
		{
			const ExceptionReportRequest* request = (const ExceptionReportRequest*)parameter;
			ReportException(request->Info, request->Thread);
			return 0;
		}

		// A thread that overflowed its stack has no room left to produce a report: another
		// thread writes it while the faulting one waits.
		void ReportStackOverflow(const EXCEPTION_POINTERS* info)
		{
			ExceptionReportRequest request;
			request.Info = info;
			if (!::DuplicateHandle(::GetCurrentProcess(), ::GetCurrentThread(), ::GetCurrentProcess(), &request.Thread, 0, FALSE, DUPLICATE_SAME_ACCESS))
				return;

			const HANDLE reporter = ::CreateThread(nullptr, 0, ReportExceptionThread, &request, 0, nullptr);
			if (reporter)
			{
				::WaitForSingleObject(reporter, 2 * c_ReportTimeoutSeconds * 1000);
				::CloseHandle(reporter);
			}

			::CloseHandle(request.Thread);
		}

		LONG WINAPI OnUnhandledException(EXCEPTION_POINTERS* info)
		{
			const DWORD code = info->ExceptionRecord->ExceptionCode;

			// The C++ runtime's own filter turns an unhandled C++ exception into std::terminate.
			// Reporting from there (see OnTerminate) can include the exception's message.
			if (code == c_CppExceptionCode && s_PreviousExceptionFilter)
				return s_PreviousExceptionFilter(info);

			if (code == EXCEPTION_STACK_OVERFLOW)
				ReportStackOverflow(info);
			else
				ReportException(info, ::GetCurrentThread());

			return s_PreviousExceptionFilter ? s_PreviousExceptionFilter(info) : EXCEPTION_CONTINUE_SEARCH;
		}

		void OnAbort(int)
		{
			CrashHandler::Report("abort() was called");
		}

		void OnPureCall()
		{
			CrashHandler::Report("Pure virtual function call");
			std::abort();
		}

		void OnInvalidParameter(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
		{
			CrashHandler::Report("Invalid argument passed to a C runtime function");
			std::abort();
		}

		void InstallPlatformHandlers()
		{
			s_ReportFinished = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
			s_PreviousExceptionFilter = ::SetUnhandledExceptionFilter(OnUnhandledException);

			std::signal(SIGABRT, OnAbort);
			_set_purecall_handler(OnPureCall);
			_set_invalid_parameter_handler(OnInvalidParameter);
		}

#else

		constexpr int c_FatalSignals[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT };
		constexpr size_t c_SignalStackSize = 128 * 1024;

		void StartReportWatchdog()
		{
			// The default action of SIGALRM ends the process.
			::alarm(c_ReportTimeoutSeconds);
		}

		void StopReportWatchdog()
		{
			::alarm(0);
		}

	#if ST_HAS_BACKTRACE
		// backtrace_symbols prints mangled names: "./App(_ZN6Strata3FooEv+0x1c) [0x55d5c0a0b1c2]"
		// on Linux and "0   App   0x0000000100003f2c _ZN6Strata3FooEv + 28" on macOS.
		std::string DemangleFrame(const char* frame)
		{
			std::string text = frame;

		#ifdef ST_PLATFORM_MACOS
			const size_t end = text.rfind(" + ");
			const size_t begin = end == std::string::npos || end == 0 ? std::string::npos : text.rfind(' ', end - 1);
		#else
			const size_t begin = text.find('(');
			const size_t end = begin == std::string::npos ? std::string::npos : text.find_first_of("+)", begin);
		#endif
			if (begin == std::string::npos || end == std::string::npos || end <= begin + 1)
				return text;

			const std::string mangled = text.substr(begin + 1, end - begin - 1);
			int status = 0;
			char* demangled = abi::__cxa_demangle(mangled.c_str(), nullptr, nullptr, &status);
			if (status == 0 && demangled)
				text.replace(begin + 1, end - begin - 1, demangled);
			std::free(demangled);
			return text;
		}
	#endif

		std::string DescribeAddress(void* codeAddress, bool)
		{
	#if ST_HAS_BACKTRACE
			char** symbols = ::backtrace_symbols(&codeAddress, 1);
			std::string text = symbols ? DemangleFrame(symbols[0]) : std::string("?");
			std::free(symbols);
			return text;
	#else
			return "?";
	#endif
		}

		// Code addresses on the calling thread's stack, innermost first, starting
		// @p skipFrames frames above the caller.
		ST_NOINLINE std::vector<void*> CaptureAddresses(size_t skipFrames, size_t maxAddresses)
		{
			std::vector<void*> addresses;

	#if ST_HAS_BACKTRACE
			// backtrace always starts at the innermost frame: capture the frames to skip as
			// well and drop them afterwards. + 1 leaves out this function.
			const size_t skipped = skipFrames + 1;
			addresses.resize(skipped + maxAddresses);
			const int count = ::backtrace(addresses.data(), (int)addresses.size());
			addresses.resize((size_t)std::max(count, 0));
			addresses.erase(addresses.begin(), addresses.begin() + (std::ptrdiff_t)std::min(skipped, addresses.size()));
	#endif

			return addresses;
		}

		const char* DescribeSignal(int signalNumber)
		{
			switch (signalNumber)
			{
				case SIGSEGV: return "Segmentation fault (invalid memory access)";
				case SIGBUS:  return "Bus error (invalid memory access)";
				case SIGFPE:  return "Arithmetic error";
				case SIGILL:  return "Illegal instruction";
				case SIGABRT: return "abort() was called";
			}

			return "Fatal signal";
		}

		void OnFatalSignal(int signalNumber)
		{
			CrashHandler::Report(DescribeSignal(signalNumber));

			// SA_RESETHAND restored the default action before this handler ran: raising the
			// signal again ends the process exactly as it would have ended without the handler.
			::raise(signalNumber);
		}

		// The signal stack of a thread, given back when the thread ends.
		struct ThreadSignalStack
		{
			std::unique_ptr<char[]> Memory;

			~ThreadSignalStack()
			{
				if (!Memory)
					return;
				stack_t disabled = {};
				disabled.ss_flags = SS_DISABLE;
				::sigaltstack(&disabled, nullptr);
			}
		};
		thread_local ThreadSignalStack s_ThreadSignalStack;

		void InstallPlatformHandlers()
		{
	#if ST_HAS_BACKTRACE
			// The first call loads the unwinder; do that now rather than inside a signal handler.
			void* address = nullptr;
			::backtrace(&address, 1);
	#endif

			struct sigaction action = {};
			action.sa_handler = OnFatalSignal;
			action.sa_flags = SA_ONSTACK | SA_RESETHAND;
			sigemptyset(&action.sa_mask);
			for (const int signalNumber : c_FatalSignals)
				::sigaction(signalNumber, &action, nullptr);
		}

#endif

		// Returns false when this process has already reported a crash.
		bool BeginReport()
		{
			if (s_Reported.test_and_set())
				return false;

			StartReportWatchdog();
			return true;
		}

		// Turns code addresses, innermost first, into the lines of a stack trace. A function
		// that keeps calling itself is folded into a single line: a stack overflow is thousands
		// of identical frames deep, and what matters is where the recursion came from.
		std::vector<std::string> DescribeFrames(const std::vector<void*>& addresses, bool firstIsReturnAddress, size_t maxLines)
		{
#ifdef ST_PLATFORM_WINDOWS
			std::scoped_lock<std::mutex> lock(s_SymbolMutex);
			PrepareSymbols();
#endif

			std::vector<std::string> lines;
			size_t index = 0;
			while (index < addresses.size() && lines.size() < maxLines)
			{
				size_t count = 1;
				while (index + count < addresses.size() && addresses[index + count] == addresses[index])
					count++;

				std::string line = DescribeAddress(addresses[index], index > 0 || firstIsReturnAddress);
				if (count > 1)
					line += ", repeated " + std::to_string(count) + " times";

				lines.push_back(std::move(line));
				index += count;
			}

			return lines;
		}

		void WriteReport(const char* reason, const std::vector<void*>& addresses, bool firstIsReturnAddress)
		{
			const std::vector<std::string> stackTrace = DescribeFrames(addresses, firstIsReturnAddress, c_MaxFrames);
			const char* stackTraceHeader = stackTrace.empty() ? "Stack trace: not available" : "Stack trace:";

			// stderr first: it works even when the crash happened inside the logger.
			std::fprintf(stderr, "\nFatal error: %s\n", reason);
			if (s_Activity[0] != '\0')
				std::fprintf(stderr, "While: %s\n", s_Activity);
			std::fprintf(stderr, "%s\n", stackTraceHeader);
			for (const std::string& frame : stackTrace)
				std::fprintf(stderr, "    %s\n", frame.c_str());
			std::fflush(stderr);

			ST_CORE_CRITICAL("Fatal error: {0}", reason);
			if (s_Activity[0] != '\0')
				ST_CORE_CRITICAL("While: {0}", s_Activity);
			ST_CORE_CRITICAL("{0}", stackTraceHeader);
			for (const std::string& frame : stackTrace)
				ST_CORE_CRITICAL("    {0}", frame);
			Log::Flush();

			StopReportWatchdog();
		}

		// Runs for an exception nothing caught, and for anything else that calls std::terminate.
		// (On Windows the terminate handler is per thread: threads other than the one that
		// installed the crash handler end up in abort() and are reported from there.)
		void OnTerminate()
		{
			std::string reason = "std::terminate was called";
			if (const std::exception_ptr exception = std::current_exception())
			{
				try
				{
					std::rethrow_exception(exception);
				}
				catch (const std::exception& e)
				{
					reason = std::string("Unhandled C++ exception: ") + e.what();
				}
				catch (...)
				{
					reason = "Unhandled C++ exception of unknown type";
				}
			}

			CrashHandler::Report(reason.c_str());
			std::abort();
		}

	}

	void CrashHandler::Install()
	{
		if (s_Installed.exchange(true))
			return;

		std::set_terminate(OnTerminate);
		InstallPlatformHandlers();
		PrepareThread();
	}

	void CrashHandler::PrepareThread()
	{
#ifdef ST_PLATFORM_WINDOWS
		// Enough stack in reserve for the exception filter to report an overflow of the stack.
		ULONG stackGuarantee = 64 * 1024;
		::SetThreadStackGuarantee(&stackGuarantee);
#else
		// A stack of their own lets the signal handlers run after the thread overflowed its own.
		if (s_ThreadSignalStack.Memory)
			return;
		s_ThreadSignalStack.Memory = std::make_unique<char[]>(c_SignalStackSize);
		stack_t signalStack = {};
		signalStack.ss_sp = s_ThreadSignalStack.Memory.get();
		signalStack.ss_size = c_SignalStackSize;
		if (::sigaltstack(&signalStack, nullptr) != 0)
			s_ThreadSignalStack.Memory.reset();
#endif
	}

	void CrashHandler::SetActivity(const std::string& activity)
	{
		// Never cut a UTF-8 sequence in half when the text has to be shortened.
		size_t length = std::min(activity.size(), c_MaxActivityLength - 1);
		while (length > 0 && length < activity.size() && ((unsigned char)activity[length] & 0xC0) == 0x80)
			length--;

		std::memcpy(s_Activity, activity.data(), length);
		s_Activity[length] = '\0';
	}

	ST_NOINLINE std::vector<std::string> CrashHandler::CaptureStackTrace(size_t skipFrames, size_t maxFrames)
	{
		maxFrames = std::min(maxFrames, c_MaxFrames);
		if (maxFrames == 0)
			return {};

		// + 1 leaves out this function.
		const std::vector<void*> addresses = CaptureAddresses(std::min(skipFrames, c_MaxWalkedFrames) + 1, maxFrames);
		return DescribeFrames(addresses, true, maxFrames);
	}

	ST_NOINLINE void CrashHandler::Report(const char* reason)
	{
		if (!BeginReport())
			return;

		// The trace starts at this function: it shows which handler the crash came through.
		const std::vector<void*> addresses = CaptureAddresses(0, c_MaxWalkedFrames);
		WriteReport(reason ? reason : "Unknown fatal error", addresses, true);
	}

}
