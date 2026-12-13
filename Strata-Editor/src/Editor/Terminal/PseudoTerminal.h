#pragma once

#include <Strata/Core/Base.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata {

	/// What PseudoTerminal::Start runs.
	struct PseudoTerminalSpecification
	{
		/// The program, found on the PATH of its environment unless it names a path, and its
		/// arguments. Empty runs the shell of the user (PseudoTerminal::GetDefaultShell). On
		/// Windows, a name without an extension is that of a program, or else of a batch file,
		/// which runs in cmd and takes no arguments with quotes, percent signs or line breaks.
		std::vector<std::string> Command;
		/// The directory that the program starts in. Empty leaves it that of the editor.
		std::filesystem::path WorkingDirectory;
		/// Variables that the program has besides the environment of the editor, in place of
		/// those of the same name.
		std::vector<std::pair<std::string, std::string>> Environment;
		/// The size of the terminal in characters, from 1 to PseudoTerminal::MaxSize.
		uint32_t Columns = 80;
		uint32_t Rows = 24;
	};

	/// A program that runs on a terminal of the editor, such as a shell: it writes text and
	/// the escape sequences of a terminal, which a TerminalScreen shows, and reads what the
	/// user types as a terminal would send it. The program and everything it starts are ended
	/// with the object, and when the editor ends, also when it crashes.
	///
	/// Windows runs the program on a pseudo console (ConPTY), which needs Windows 10 1809 or
	/// newer; Linux and macOS on a pseudo-terminal device. Threads of the object read and
	/// write meanwhile, so that a program that writes much or reads nothing never holds up the
	/// editor. The functions belong to the thread that started the program.
	class PseudoTerminal
	{
	public:
		/// The largest number of columns and rows.
		static constexpr uint32_t MaxSize = 1024;
		/// How much of what the program wrote is kept until it is read, in bytes. A program
		/// that writes more waits until it is read.
		static constexpr size_t MaxPendingOutput = 4 * 1024 * 1024;

		/// Starts the program. Returns null, after an error that says why, when it cannot be
		/// started, as when it is not found or the working directory is not there. A size
		/// out of range is a mistake of the caller.
		static Scope<PseudoTerminal> Start(const PseudoTerminalSpecification& specification);
		/// Ends the program and everything it started, unless they ended already.
		~PseudoTerminal();

		PseudoTerminal(const PseudoTerminal&) = delete;
		PseudoTerminal& operator=(const PseudoTerminal&) = delete;

		/// What the program wrote since the last call, UTF-8 with the escape sequences of a
		/// terminal; empty when it wrote nothing.
		std::string Read();
		/// Gives @p input to the program, as if typed. Returns false when the program has
		/// ended, and drops the input then.
		bool Write(std::string_view input);
		/// Changes the size of the terminal, which the program learns of: on Windows a moment
		/// later, as the pseudo console takes it on in its own time, possibly after input that
		/// was written before. A size out of range is a mistake of the caller.
		void Resize(uint32_t columns, uint32_t rows);

		/// Whether the program still runs. Programs that it started may run on, until the
		/// object ends; on Windows without the terminal, which closes with the program.
		bool IsRunning();
		/// The exit code of the program once it has ended. A program on Linux or macOS that a
		/// signal ended has 128 and the number of the signal, as shells say.
		std::optional<int> GetExitCode();
		/// Whether the program has ended and everything that was written to the terminal was
		/// read. On Linux and macOS programs that it started and that still have the terminal
		/// open keep it from ending.
		bool HasEnded();

		/// The size of the terminal.
		uint32_t GetColumns() const { return m_Columns; }
		uint32_t GetRows() const { return m_Rows; }

		/// The shell that terminals run when nothing else is asked for, with its arguments:
		/// on Windows PowerShell 7 when it is on the PATH, or else Windows PowerShell; on
		/// Linux and macOS the shell that SHELL names, or else the login shell of the user,
		/// or /bin/sh.
		static std::vector<std::string> GetDefaultShell();
	private:
		struct State;

		PseudoTerminal(Ref<State> state, uint32_t columns, uint32_t rows);
	private:
		Ref<State> m_State;
		uint32_t m_Columns = 0;
		uint32_t m_Rows = 0;
	};

}
