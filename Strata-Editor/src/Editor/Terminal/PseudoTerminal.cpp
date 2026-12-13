#include "Editor/Terminal/PseudoTerminal.h"

#include <Strata/Core/Assert.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Debug/CrashHandler.h>
#include <Strata/Core/Log.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <system_error>
#include <thread>

#ifdef ST_PLATFORM_WINDOWS
	#include <cwctype>

	#include <Windows.h>
#else
	#include <cerrno>
	#include <csignal>
	#include <cstdlib>
	#include <cstring>
	#include <fcntl.h>
	#include <poll.h>
	#include <pwd.h>
	#include <sys/ioctl.h>
	#include <sys/resource.h>
	#include <sys/stat.h>
	#include <sys/wait.h>
	#include <termios.h>
	#include <unistd.h>
	#if defined(ST_PLATFORM_LINUX) && __has_include(<linux/close_range.h>)
		#include <linux/close_range.h>
		#include <sys/syscall.h>
	#endif

	extern char** environ;
#endif

namespace Strata {

	namespace {

		// Everything that the threads share with the object.
		struct TerminalState
		{
			std::mutex Mutex;
			// The reader waits on it while MaxPendingOutput bytes are not read, and the writer
			// until there is input.
			std::condition_variable OutputTaken;
			std::condition_variable InputGiven;
			std::string Output;
			std::string Input;
			bool OutputEnded = false;
			bool InputFailed = false;
			bool Stopping = false;
			std::optional<int> ExitCode;
			std::thread Reader;
			std::thread Writer;
#ifdef ST_PLATFORM_WINDOWS
			// Closes the pseudo console once the program has ended, which ends its output once
			// the reader has taken what it wrote: closing waits for that.
			std::thread Closer;
			HPCON Console = nullptr;
			HANDLE Process = nullptr;
			HANDLE Job = nullptr;
			HANDLE InputPipe = nullptr;
			HANDLE OutputPipe = nullptr;
#else
			pid_t Process = -1;
			int Master = -1;
			// Written to once the object ends, which wakes the threads from their waits.
			int Wake[2] = { -1, -1 };
#endif
		};

		// How long a program on Linux or macOS has to end after the hangup of its terminal
		// before it is killed.
		constexpr std::chrono::milliseconds c_HangupTime{ 1000 };

		std::string DescribeCommand(const std::vector<std::string>& command)
		{
			std::string description;
			for (const std::string& argument : command)
			{
				if (!description.empty())
					description += ' ';
				description += argument;
			}
			return description;
		}

		// Takes what the program wrote, waiting while MaxPendingOutput bytes are not read.
		// Returns false once the object ends.
		bool AddOutput(TerminalState& state, const char* data, size_t size)
		{
			std::unique_lock lock(state.Mutex);
			state.OutputTaken.wait(lock, [&state, size] { return state.Stopping || state.Output.size() + size <= PseudoTerminal::MaxPendingOutput; });
			if (state.Stopping)
				return false;

			state.Output.append(data, size);
			return true;
		}

		// The input that waits for the writer, or none once the object ends.
		std::optional<std::string> TakeInput(TerminalState& state)
		{
			std::unique_lock lock(state.Mutex);
			state.InputGiven.wait(lock, [&state] { return state.Stopping || !state.Input.empty(); });
			if (state.Stopping)
				return std::nullopt;

			return std::exchange(state.Input, {});
		}

		void FailInput(TerminalState& state)
		{
			std::scoped_lock lock(state.Mutex);
			state.InputFailed = true;
			state.Input.clear();
		}

#ifdef ST_PLATFORM_WINDOWS
		std::wstring Widen(std::string_view text)
		{
			return FileSystem::ToPath(text).wstring();
		}

		std::string DescribeError(DWORD error)
		{
			return std::system_category().message((int)error);
		}

		// The argument as CommandLineToArgvW and the C runtime read it back.
		std::wstring QuoteArgument(const std::wstring& argument)
		{
			if (!argument.empty() && argument.find_first_of(L" \t\n\v\"") == std::wstring::npos)
				return argument;

			std::wstring quoted = L"\"";
			size_t backslashes = 0;
			for (const wchar_t character : argument)
			{
				if (character == L'\\')
				{
					backslashes++;
					continue;
				}

				// Backslashes double before a quote, which takes one more of its own.
				if (character == L'"')
					quoted.append(backslashes * 2 + 1, L'\\');
				else
					quoted.append(backslashes, L'\\');
				quoted += character;
				backslashes = 0;
			}
			quoted.append(backslashes * 2, L'\\');
			quoted += L'"';
			return quoted;
		}

		bool EqualNames(std::wstring_view a, std::wstring_view b)
		{
			return CompareStringOrdinal(a.data(), (int)a.size(), b.data(), (int)b.size(), TRUE) == CSTR_EQUAL;
		}

		std::wstring ReadVariable(const wchar_t* name)
		{
			const DWORD size = GetEnvironmentVariableW(name, nullptr, 0);
			if (size == 0)
				return {};
			std::wstring value(size, L'\0');
			const DWORD written = GetEnvironmentVariableW(name, value.data(), size);
			value.resize(written < size ? written : 0);
			return value;
		}

		// The directories of @p path that are absolute, without the quotes that may surround
		// them. An empty or relative entry would be found in the current directory.
		std::wstring GetAbsoluteDirectories(const std::wstring& path)
		{
			std::wstring directories;
			size_t start = 0;
			while (start <= path.size())
			{
				const size_t end = std::min(path.find(L';', start), path.size());
				std::wstring entry = path.substr(start, end - start);
				if (entry.size() >= 2 && entry.front() == L'"' && entry.back() == L'"')
					entry = entry.substr(1, entry.size() - 2);
				if (!entry.empty() && std::filesystem::path(entry).is_absolute())
				{
					if (!directories.empty())
						directories += L';';
					directories += entry;
				}
				start = end + 1;
			}
			return directories;
		}

		// The executable that @p name is, along the absolute directories of @p path when it
		// names no directory itself, with ".exe", or else ".cmd" or ".bat", when it has no
		// extension; empty when there is none. The search of Windows itself would look in the
		// current directory first, which may be that of a project, and so would an empty entry
		// of the PATH.
		std::wstring FindProgram(const std::wstring& name, const std::wstring& path)
		{
			if (name.find_first_of(L"\\/:") != std::wstring::npos)
				return FileSystem::IsFile(name) ? name : std::wstring();

			const std::wstring directories = GetAbsoluteDirectories(path);
			if (directories.empty())
				return {};
			std::vector<wchar_t> found(32768);
			for (const wchar_t* extension : { L".exe", L".cmd", L".bat" })
			{
				const DWORD length = SearchPathW(directories.c_str(), name.c_str(), extension, (DWORD)found.size(), found.data(), nullptr);
				if (length != 0 && length < found.size())
					return std::wstring(found.data(), length);
			}
			return {};
		}

		// Whether @p program is a batch file, which only cmd runs.
		bool IsBatchFile(const std::wstring& program)
		{
			std::wstring extension = std::filesystem::path(program).extension().wstring();
			for (wchar_t& character : extension)
				character = (wchar_t)towlower(character);
			return extension == L".cmd" || extension == L".bat";
		}

		// The command line of cmd that runs the batch file @p program with the arguments of
		// @p command after the first, or no value after saying in @p error why it cannot: cmd
		// reads arguments with rules of its own, in which no escape keeps a quote or a percent
		// sign from meaning something else, and neither does any for a line break.
		std::optional<std::wstring> MakeBatchCommandLine(const std::wstring& program, const std::vector<std::string>& command, std::string& error)
		{
			// Within quotes, cmd takes every other character as it is, and with /s it drops
			// only the quotes around the whole command. The programs that batch files pass
			// the arguments on to read them as CommandLineToArgvW does, where backslashes
			// before the closing quote would escape it: they double.
			const auto quote = [](const std::wstring& argument)
			{
				const size_t last = argument.find_last_not_of(L'\\');
				const size_t backslashes = argument.size() - (last == std::wstring::npos ? 0 : last + 1);
				return L"\"" + argument + std::wstring(backslashes, L'\\') + L"\"";
			};

			std::wstring line = L"/d /v:off /s /c \"" + quote(program);
			for (size_t i = 1; i < command.size(); i++)
			{
				const std::string& argument = command[i];
				if (argument.find_first_of(std::string("\"%\r\n\0", 5)) != std::string::npos)
				{
					error = "the argument '" + argument + "' of a batch file cannot hold quotes, percent signs or line breaks, which cmd reads differently";
					return std::nullopt;
				}
				line += L' ' + quote(Widen(argument));
			}
			return line + L'"';
		}

		// The environment of the editor with the variables of the specification in place of
		// those of the same name, as CreateProcessW takes it: sorted by name without regard to
		// case, each variable ending in a null character and the block in one more.
		std::wstring MakeEnvironmentBlock(const std::vector<std::pair<std::string, std::string>>& variables)
		{
			std::vector<std::wstring> entries;
			if (wchar_t* strings = GetEnvironmentStringsW())
			{
				for (const wchar_t* entry = strings; *entry; entry += wcslen(entry) + 1)
					entries.emplace_back(entry);
				FreeEnvironmentStringsW(strings);
			}

			// Names start after the first character: those of the current directories of
			// drives begin with '='.
			const auto nameOf = [](const std::wstring& entry)
			{
				const size_t equals = entry.find(L'=', 1);
				return std::wstring_view(entry).substr(0, equals == std::wstring::npos ? entry.size() : equals);
			};

			for (const auto& [name, value] : variables)
			{
				const std::wstring wideName = Widen(name);
				std::erase_if(entries, [&](const std::wstring& entry) { return EqualNames(nameOf(entry), wideName); });
				entries.push_back(wideName + L"=" + Widen(value));
			}

			std::stable_sort(entries.begin(), entries.end(), [&](const std::wstring& a, const std::wstring& b)
			{
				const std::wstring_view nameA = nameOf(a);
				const std::wstring_view nameB = nameOf(b);
				return CompareStringOrdinal(nameA.data(), (int)nameA.size(), nameB.data(), (int)nameB.size(), TRUE) == CSTR_LESS_THAN;
			});

			std::wstring block;
			for (const std::wstring& entry : entries)
			{
				block += entry;
				block += L'\0';
			}
			block += L'\0';
			return block;
		}

		void ReadOutput(TerminalState& state)
		{
			char buffer[16 * 1024];
			bool taking = true;
			for (;;)
			{
				DWORD read = 0;
				if (!ReadFile(state.OutputPipe, buffer, sizeof(buffer), &read, nullptr) || read == 0)
					break;

				// The pseudo console closes only once what it wrote is read: the rest is
				// dropped once the object ends.
				if (taking)
					taking = AddOutput(state, buffer, read);
			}

			std::scoped_lock lock(state.Mutex);
			state.OutputEnded = true;
		}

		void WriteInput(TerminalState& state)
		{
			while (const std::optional<std::string> input = TakeInput(state))
			{
				size_t written = 0;
				while (written < input->size())
				{
					DWORD count = 0;
					if (!WriteFile(state.InputPipe, input->data() + written, (DWORD)(input->size() - written), &count, nullptr))
					{
						FailInput(state);
						return;
					}
					written += count;
				}
			}
		}

		void CloseHandles(TerminalState& state)
		{
			if (state.Console)
				ClosePseudoConsole(state.Console);
			for (HANDLE* handle : { &state.Process, &state.Job, &state.InputPipe, &state.OutputPipe })
			{
				if (*handle)
					CloseHandle(*handle);
				*handle = nullptr;
			}
			state.Console = nullptr;
		}
#else
		std::string DescribeError(int error)
		{
			return std::generic_category().message(error);
		}

		void SetCloseOnExec(int descriptor)
		{
			fcntl(descriptor, F_SETFD, fcntl(descriptor, F_GETFD) | FD_CLOEXEC);
		}

		// The executable that @p name is, along the directories of @p path when it names no
		// directory itself; empty when there is none.
		std::string FindProgram(const std::string& name, const std::string& path)
		{
			const auto isProgram = [](const std::string& file)
			{
				struct stat status = {};
				return stat(file.c_str(), &status) == 0 && S_ISREG(status.st_mode) && access(file.c_str(), X_OK) == 0;
			};

			if (name.find('/') != std::string::npos)
				return isProgram(name) ? name : std::string();

			size_t start = 0;
			while (start <= path.size())
			{
				const size_t end = std::min(path.find(':', start), path.size());
				// An empty entry is the current directory.
				const std::string directory = end == start ? std::string(".") : path.substr(start, end - start);
				const std::string candidate = directory + "/" + name;
				if (isProgram(candidate))
					return candidate;
				start = end + 1;
			}
			return {};
		}

		// Waits until @p descriptor can be read or written, or the object ends. Returns
		// false once it ends.
		bool WaitFor(TerminalState& state, short events)
		{
			for (;;)
			{
				pollfd descriptors[2] = { { state.Master, events, 0 }, { state.Wake[0], POLLIN, 0 } };
				if (poll(descriptors, 2, -1) < 0)
				{
					if (errno == EINTR)
						continue;
					return false;
				}
				if (descriptors[1].revents != 0)
					return false;
				return true;
			}
		}

		void ReadOutput(TerminalState& state)
		{
			char buffer[16 * 1024];
			while (WaitFor(state, POLLIN))
			{
				const ssize_t read = ::read(state.Master, buffer, sizeof(buffer));
				if (read < 0 && (errno == EINTR || errno == EAGAIN))
					continue;
				// Linux fails with EIO once no program has the terminal open any more.
				if (read <= 0 || !AddOutput(state, buffer, (size_t)read))
					break;
			}

			std::scoped_lock lock(state.Mutex);
			state.OutputEnded = true;
		}

		void WriteInput(TerminalState& state)
		{
			while (const std::optional<std::string> input = TakeInput(state))
			{
				size_t written = 0;
				while (written < input->size())
				{
					const ssize_t count = ::write(state.Master, input->data() + written, input->size() - written);
					if (count >= 0)
					{
						written += (size_t)count;
						continue;
					}
					if (errno == EINTR)
						continue;
					if (errno == EAGAIN && WaitFor(state, POLLOUT))
						continue;

					FailInput(state);
					return;
				}
			}
		}

		// Takes on the exit status of @p process, when it has one.
		void TakeStatus(TerminalState& state, bool wait)
		{
			if (state.ExitCode || state.Process < 0)
				return;

			int status = 0;
			pid_t result = 0;
			do
				result = waitpid(state.Process, &status, wait ? 0 : WNOHANG);
			while (result < 0 && errno == EINTR);

			if (result == state.Process)
				state.ExitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
			else if (result < 0)
				state.ExitCode = -1;
		}

		void CloseDescriptors(TerminalState& state)
		{
			for (int* descriptor : { &state.Master, &state.Wake[0], &state.Wake[1] })
			{
				if (*descriptor >= 0)
					close(*descriptor);
				*descriptor = -1;
			}
		}
#endif

	}

	struct PseudoTerminal::State : TerminalState
	{
	};

	PseudoTerminal::PseudoTerminal(Ref<State> state, uint32_t columns, uint32_t rows)
		: m_State(std::move(state)), m_Columns(columns), m_Rows(rows)
	{
	}

	Scope<PseudoTerminal> PseudoTerminal::Start(const PseudoTerminalSpecification& specification)
	{
		ST_VERIFY(specification.Columns >= 1 && specification.Columns <= MaxSize && specification.Rows >= 1 && specification.Rows <= MaxSize,
			"A terminal of {0} by {1} characters is out of range", specification.Columns, specification.Rows);

		const std::vector<std::string> command = specification.Command.empty() ? GetDefaultShell() : specification.Command;
		const std::string description = DescribeCommand(command);
		if (command.front().empty())
		{
			ST_ERROR("Could not start a program on a terminal: it has no name");
			return nullptr;
		}

		if (!specification.WorkingDirectory.empty() && !FileSystem::IsDirectory(specification.WorkingDirectory))
		{
			ST_ERROR("Could not start '{0}' on a terminal: the directory '{1}' is not there", description, FileSystem::ToString(specification.WorkingDirectory));
			return nullptr;
		}

		const Ref<State> state = CreateRef<State>();

#ifdef ST_PLATFORM_WINDOWS
		HANDLE consoleInput = nullptr;
		HANDLE consoleOutput = nullptr;
		if (!CreatePipe(&consoleInput, &state->InputPipe, nullptr, 0) || !CreatePipe(&state->OutputPipe, &consoleOutput, nullptr, 0))
		{
			ST_ERROR("Could not start '{0}' on a terminal: {1}", description, DescribeError(GetLastError()));
			if (consoleInput)
				CloseHandle(consoleInput);
			CloseHandles(*state);
			return nullptr;
		}

		const COORD size = { (SHORT)specification.Columns, (SHORT)specification.Rows };
		const HRESULT created = CreatePseudoConsole(size, consoleInput, consoleOutput, 0, &state->Console);
		// The pseudo console has handles of its own now.
		CloseHandle(consoleInput);
		CloseHandle(consoleOutput);
		if (FAILED(created))
		{
			state->Console = nullptr;
			ST_ERROR("Could not start '{0}' on a terminal: {1}", description, DescribeError((DWORD)HRESULT_CODE(created)));
			CloseHandles(*state);
			return nullptr;
		}

		// Everything the program starts is in the job, which ends it all once its last handle
		// is closed: with the object, and when the editor ends in whatever way.
		state->Job = CreateJobObjectW(nullptr, nullptr);
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
		limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		if (!state->Job || !SetInformationJobObject(state->Job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
		{
			ST_ERROR("Could not start '{0}' on a terminal: {1}", description, DescribeError(GetLastError()));
			CloseHandles(*state);
			return nullptr;
		}

		SIZE_T attributesSize = 0;
		InitializeProcThreadAttributeList(nullptr, 1, 0, &attributesSize);
		std::vector<uint8_t> attributes(attributesSize);
		const LPPROC_THREAD_ATTRIBUTE_LIST attributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)attributes.data();
		if (!InitializeProcThreadAttributeList(attributeList, 1, 0, &attributesSize)
			|| !UpdateProcThreadAttribute(attributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, state->Console, sizeof(state->Console), nullptr, nullptr))
		{
			ST_ERROR("Could not start '{0}' on a terminal: {1}", description, DescribeError(GetLastError()));
			CloseHandles(*state);
			return nullptr;
		}

		STARTUPINFOEXW startup = {};
		startup.StartupInfo.cb = sizeof(startup);
		// Without standard handles of its own the program would take those of the editor
		// where they are files or pipes, and write past the terminal.
		startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
		startup.lpAttributeList = attributeList;

		std::wstring path = ReadVariable(L"PATH");
		for (const auto& [name, value] : specification.Environment)
		{
			if (EqualNames(Widen(name), L"PATH"))
				path = Widen(value);
		}
		std::wstring program = FindProgram(Widen(command.front()), path);
		if (program.empty())
		{
			ST_ERROR("Could not start '{0}' on a terminal: the program '{1}' is not found", description, command.front());
			CloseHandles(*state);
			return nullptr;
		}

		std::wstring commandLine;
		if (IsBatchFile(program))
		{
			// Batch files run in cmd, which CreateProcessW would start itself, without the
			// care that arguments need there.
			std::string error;
			const std::optional<std::wstring> batchLine = MakeBatchCommandLine(program, command, error);
			if (!batchLine)
			{
				ST_ERROR("Could not start '{0}' on a terminal: {1}", description, error);
				CloseHandles(*state);
				return nullptr;
			}
			wchar_t system[MAX_PATH] = {};
			const UINT length = GetSystemDirectoryW(system, MAX_PATH);
			program = (length > 0 && length < MAX_PATH) ? (std::filesystem::path(system) / L"cmd.exe").wstring() : std::wstring(L"cmd.exe");
			commandLine = QuoteArgument(program) + L' ' + *batchLine;
		}
		else
		{
			for (const std::string& argument : command)
			{
				if (!commandLine.empty())
					commandLine += L' ';
				commandLine += QuoteArgument(Widen(argument));
			}
		}

		std::vector<std::pair<std::string, std::string>> variables = { { "TERM", "xterm-256color" }, { "COLORTERM", "truecolor" } };
		variables.insert(variables.end(), specification.Environment.begin(), specification.Environment.end());
		std::wstring environment = MakeEnvironmentBlock(variables);
		const std::wstring workingDirectory = specification.WorkingDirectory.wstring();

		PROCESS_INFORMATION process = {};
		const BOOL started = CreateProcessW(program.c_str(), commandLine.data(), nullptr, nullptr, FALSE,
			EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED,
			environment.data(), workingDirectory.empty() ? nullptr : workingDirectory.c_str(), &startup.StartupInfo, &process);
		const DWORD startError = GetLastError();
		DeleteProcThreadAttributeList(attributeList);
		if (!started)
		{
			ST_ERROR("Could not start '{0}' on a terminal: {1}", description, DescribeError(startError));
			CloseHandles(*state);
			return nullptr;
		}

		// The program joins the job before it runs, and so does everything it starts.
		if (!AssignProcessToJobObject(state->Job, process.hProcess))
		{
			ST_ERROR("Could not start '{0}' on a terminal: {1}", description, DescribeError(GetLastError()));
			TerminateProcess(process.hProcess, 1);
			CloseHandle(process.hThread);
			CloseHandle(process.hProcess);
			CloseHandles(*state);
			return nullptr;
		}
		state->Process = process.hProcess;
		ResumeThread(process.hThread);
		CloseHandle(process.hThread);
#else
		// Everything the child needs is made before it is forked: between fork and exec only
		// functions that are safe in signal handlers may run.
		std::vector<std::string> environment;
		for (char** entry = environ; *entry; entry++)
			environment.emplace_back(*entry);
		std::vector<std::pair<std::string, std::string>> variables = { { "TERM", "xterm-256color" }, { "COLORTERM", "truecolor" } };
		variables.insert(variables.end(), specification.Environment.begin(), specification.Environment.end());
		for (const auto& [name, value] : variables)
		{
			std::erase_if(environment, [&](const std::string& entry) { return entry.size() > name.size() && entry.starts_with(name) && entry[name.size()] == '='; });
			environment.push_back(name + "=" + value);
		}

		std::string path = "/usr/bin:/bin";
		for (const std::string& entry : environment)
		{
			if (entry.starts_with("PATH="))
				path = entry.substr(5);
		}
		const std::string program = FindProgram(command.front(), path);
		if (program.empty())
		{
			ST_ERROR("Could not start '{0}' on a terminal: the program '{1}' is not found", description, command.front());
			return nullptr;
		}

		std::vector<char*> argumentPointers;
		for (const std::string& argument : command)
			argumentPointers.push_back(const_cast<char*>(argument.c_str()));
		argumentPointers.push_back(nullptr);
		std::vector<char*> environmentPointers;
		for (const std::string& entry : environment)
			environmentPointers.push_back(const_cast<char*>(entry.c_str()));
		environmentPointers.push_back(nullptr);
		const std::string workingDirectory = FileSystem::ToString(specification.WorkingDirectory);

		state->Master = posix_openpt(O_RDWR | O_NOCTTY);
		if (state->Master < 0 || grantpt(state->Master) != 0 || unlockpt(state->Master) != 0)
		{
			ST_ERROR("Could not start '{0}' on a terminal: {1}", description, DescribeError(errno));
			CloseDescriptors(*state);
			return nullptr;
		}
		SetCloseOnExec(state->Master);
		fcntl(state->Master, F_SETFL, fcntl(state->Master, F_GETFL) | O_NONBLOCK);

		// The terminal is opened and sized as openpty does it, through the slave, which Darwin
		// requires: it refuses the size on a master whose slave nobody has opened. The child
		// takes this descriptor as its terminal.
		const char* slaveName = ptsname(state->Master);
		const int slave = slaveName ? open(slaveName, O_RDWR | O_NOCTTY) : -1;
		winsize size = {};
		size.ws_col = (unsigned short)specification.Columns;
		size.ws_row = (unsigned short)specification.Rows;
		if (slave < 0 || ioctl(slave, TIOCSWINSZ, &size) != 0)
		{
			ST_ERROR("Could not start '{0}' on a terminal: {1}", description, DescribeError(errno));
			if (slave >= 0)
				close(slave);
			CloseDescriptors(*state);
			return nullptr;
		}
		SetCloseOnExec(slave);

		// The child reports through the pipe why it could not start the program; the pipe
		// closes without a word once the program runs.
		int report[2] = { -1, -1 };
		if (pipe(state->Wake) != 0 || pipe(report) != 0)
		{
			ST_ERROR("Could not start '{0}' on a terminal: {1}", description, DescribeError(errno));
			close(slave);
			CloseDescriptors(*state);
			return nullptr;
		}
		for (const int descriptor : { state->Wake[0], state->Wake[1], report[0], report[1] })
			SetCloseOnExec(descriptor);

		rlimit descriptorLimit = {};
		const int maxDescriptor = getrlimit(RLIMIT_NOFILE, &descriptorLimit) == 0 && descriptorLimit.rlim_cur != RLIM_INFINITY
			? (int)std::min<rlim_t>(descriptorLimit.rlim_cur, 1 << 20) : 1024;

		const pid_t child = fork();
		if (child == 0)
		{
			const auto fail = [&report]()
			{
				const int error = errno;
				[[maybe_unused]] const ssize_t written = ::write(report[1], &error, sizeof(error));
				_exit(127);
			};

			// A session of its own, whose controlling terminal is the new one, as login_tty
			// makes it. The standard descriptors stay open for the program.
			setsid();
			if (ioctl(slave, TIOCSCTTY, 0) != 0)
				fail();
			if (dup2(slave, 0) < 0 || dup2(slave, 1) < 0 || dup2(slave, 2) < 0)
				fail();
			if (slave > 2)
				close(slave);
			for (int descriptor = 0; descriptor <= 2; descriptor++)
				fcntl(descriptor, F_SETFD, 0);

			// What the editor ignores or blocks, such as SIGPIPE, would stay so for the program.
			struct sigaction action = {};
			action.sa_handler = SIG_DFL;
			for (int signal = 1; signal < NSIG; signal++)
			{
				if (signal != SIGKILL && signal != SIGSTOP)
					sigaction(signal, &action, nullptr);
			}
			sigset_t signals;
			sigemptyset(&signals);
			sigprocmask(SIG_SETMASK, &signals, nullptr);

			// Files of the editor that are not marked so close for the program.
#if defined(ST_PLATFORM_LINUX) && defined(CLOSE_RANGE_CLOEXEC) && defined(SYS_close_range)
			if (syscall(SYS_close_range, 3u, ~0u, CLOSE_RANGE_CLOEXEC) != 0)
#endif
			{
				for (int descriptor = 3; descriptor < maxDescriptor; descriptor++)
					fcntl(descriptor, F_SETFD, FD_CLOEXEC);
			}

			if (!workingDirectory.empty() && chdir(workingDirectory.c_str()) != 0)
				fail();

			execve(program.c_str(), argumentPointers.data(), environmentPointers.data());
			fail();
		}

		close(report[1]);
		close(slave);
		if (child < 0)
		{
			ST_ERROR("Could not start '{0}' on a terminal: {1}", description, DescribeError(errno));
			close(report[0]);
			CloseDescriptors(*state);
			return nullptr;
		}
		state->Process = child;

		int childError = 0;
		ssize_t reported = 0;
		do
			reported = ::read(report[0], &childError, sizeof(childError));
		while (reported < 0 && errno == EINTR);
		close(report[0]);
		if (reported == (ssize_t)sizeof(childError))
		{
			ST_ERROR("Could not start '{0}' on a terminal: {1}", description, DescribeError(childError));
			TakeStatus(*state, true);
			CloseDescriptors(*state);
			return nullptr;
		}
#endif

		State& shared = *state;
		state->Reader = std::thread([&shared]
		{
			CrashHandler::PrepareThread();
			ReadOutput(shared);
		});
		state->Writer = std::thread([&shared]
		{
			CrashHandler::PrepareThread();
			WriteInput(shared);
		});
		return Scope<PseudoTerminal>(new PseudoTerminal(state, specification.Columns, specification.Rows));
	}

	PseudoTerminal::~PseudoTerminal()
	{
		State& state = *m_State;
		{
			std::scoped_lock lock(state.Mutex);
			state.Stopping = true;
		}
		state.OutputTaken.notify_all();
		state.InputGiven.notify_all();

#ifdef ST_PLATFORM_WINDOWS
		TerminateJobObject(state.Job, 1);
		// The writer may wait for the pseudo console to take its input, and the pseudo
		// console closes only once the reader has taken what it wrote: both threads end with
		// it.
		if (state.Closer.joinable())
			state.Closer.join();
		else
			ClosePseudoConsole(state.Console);
		state.Console = nullptr;
		state.Writer.join();
		state.Reader.join();
		CloseHandles(state);
#else
		[[maybe_unused]] const ssize_t written = ::write(state.Wake[1], "", 1);
		state.Writer.join();
		state.Reader.join();

		// The program hears of the hangup of its terminal as from a terminal that closes, and
		// is killed with its process group when it does not end in time.
		TakeStatus(state, false);
		if (!state.ExitCode)
		{
			kill(-state.Process, SIGHUP);
			const auto deadline = std::chrono::steady_clock::now() + c_HangupTime;
			while (!state.ExitCode && std::chrono::steady_clock::now() < deadline)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
				TakeStatus(state, false);
			}
			if (!state.ExitCode)
			{
				kill(-state.Process, SIGKILL);
				TakeStatus(state, true);
			}
		}
		CloseDescriptors(state);
#endif
	}

	std::string PseudoTerminal::Read()
	{
		std::string output;
		{
			std::scoped_lock lock(m_State->Mutex);
			output.swap(m_State->Output);
		}
		m_State->OutputTaken.notify_all();
		return output;
	}

	bool PseudoTerminal::Write(std::string_view input)
	{
		{
			std::scoped_lock lock(m_State->Mutex);
			if (m_State->InputFailed)
				return false;
		}
		if (!IsRunning())
			return false;

		{
			std::scoped_lock lock(m_State->Mutex);
			m_State->Input.append(input);
		}
		m_State->InputGiven.notify_all();
		return true;
	}

	void PseudoTerminal::Resize(uint32_t columns, uint32_t rows)
	{
		ST_VERIFY(columns >= 1 && columns <= MaxSize && rows >= 1 && rows <= MaxSize, "A terminal of {0} by {1} characters is out of range", columns, rows);
		if (columns == m_Columns && rows == m_Rows)
			return;

		m_Columns = columns;
		m_Rows = rows;
#ifdef ST_PLATFORM_WINDOWS
		if (!m_State->Closer.joinable())
			ResizePseudoConsole(m_State->Console, { (SHORT)columns, (SHORT)rows });
#else
		winsize size = {};
		size.ws_col = (unsigned short)columns;
		size.ws_row = (unsigned short)rows;
		ioctl(m_State->Master, TIOCSWINSZ, &size);
#endif
	}

	bool PseudoTerminal::IsRunning()
	{
		return !GetExitCode().has_value();
	}

	std::optional<int> PseudoTerminal::GetExitCode()
	{
		State& state = *m_State;
#ifdef ST_PLATFORM_WINDOWS
		if (!state.ExitCode && WaitForSingleObject(state.Process, 0) == WAIT_OBJECT_0)
		{
			DWORD exitCode = 0;
			state.ExitCode = GetExitCodeProcess(state.Process, &exitCode) ? (int)exitCode : -1;
			state.Closer = std::thread([&state]
			{
				CrashHandler::PrepareThread();
				ClosePseudoConsole(state.Console);
			});
		}
#else
		TakeStatus(state, false);
#endif
		return state.ExitCode;
	}

	bool PseudoTerminal::HasEnded()
	{
		if (IsRunning())
			return false;

		std::scoped_lock lock(m_State->Mutex);
		return m_State->OutputEnded && m_State->Output.empty();
	}

	std::vector<std::string> PseudoTerminal::GetDefaultShell()
	{
#ifdef ST_PLATFORM_WINDOWS
		if (const std::wstring found = FindProgram(L"pwsh.exe", ReadVariable(L"PATH")); !found.empty())
			return { FileSystem::ToString(found), "-NoLogo" };

		wchar_t system[MAX_PATH];
		const UINT length = GetSystemDirectoryW(system, MAX_PATH);
		if (length > 0 && length < MAX_PATH)
		{
			const std::filesystem::path powershell = std::filesystem::path(system) / L"WindowsPowerShell" / L"v1.0" / L"powershell.exe";
			if (FileSystem::IsFile(powershell))
				return { FileSystem::ToString(powershell), "-NoLogo" };
			return { FileSystem::ToString(std::filesystem::path(system) / L"cmd.exe") };
		}
		return { "cmd.exe" };
#else
		std::string shell;
		if (const char* variable = std::getenv("SHELL"); variable && *variable)
			shell = variable;
		else if (const passwd* user = getpwuid(getuid()); user && user->pw_shell && *user->pw_shell)
			shell = user->pw_shell;
		else
			shell = "/bin/sh";

	#ifdef ST_PLATFORM_MACOS
		// Terminals of macOS start login shells, which read the profile that sets the PATH.
		return { shell, "-l" };
	#else
		return { shell };
	#endif
#endif
	}

}
