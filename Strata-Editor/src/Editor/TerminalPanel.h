#pragma once

#include "Editor/Terminal/PseudoTerminal.h"
#include "Editor/Terminal/TerminalScreen.h"

#include <Strata/Core/Base.h>

#include <imgui.h>

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata {

	/// What a TerminalPanel runs, and in which window.
	struct TerminalPanelSpecification
	{
		/// The title of the window, which names it.
		std::string Title = "Terminal";
		/// The program and its arguments; empty runs the shell of the user (see
		/// PseudoTerminal::GetDefaultShell).
		std::vector<std::string> Command;
		/// Variables that the program has besides the environment of the editor.
		std::vector<std::pair<std::string, std::string>> Environment;
	};

	/// A window of the editor that is a terminal, as those of the system are: the window
	/// Terminal, which runs the shell of the user, and the window Claude Code. It runs its
	/// program from the first time that it shows, or from Start, in the directory that
	/// SetWorkingDirectory named by then. Whatever runs shows in it and hears the keys while
	/// the window has the focus, the shortcuts of the editor included; only Ctrl+Tab still goes
	/// from window to window.
	///
	/// The mouse selects text. Ctrl+Shift+C copies it and Ctrl+Shift+V pastes, and so do
	/// Ctrl+C while text is selected and Ctrl+V on Windows, and Cmd+C and Cmd+V on macOS,
	/// where Control is the Control of the terminal. The wheel and Shift+PageUp and
	/// Shift+PageDown go through the lines that scrolled off. Programs that ask for the mouse
	/// get it, unless Shift is held. The menu under the right mouse button copies, pastes,
	/// selects everything, clears the terminal and starts the program again. A program that
	/// ends says so, and Enter starts it again.
	class TerminalPanel
	{
	public:
		/// The title of the window of the shell.
		static constexpr const char* Title = "Terminal";
		/// The size of the text of the terminal at a content scale of 1, in pixels.
		static constexpr float FontSize = 15.0f;
		/// How much of what the program wrote the terminal takes on in a frame: more waits for
		/// the next frames, so that a flood of output does not hold up the editor.
		static constexpr size_t MaxOutputPerFrame = 256 * 1024;

		explicit TerminalPanel(TerminalPanelSpecification specification = {});

		/// Takes on what the program wrote and gives it what the screen answered. Called every
		/// frame, also while the window is hidden, so that programs never wait for it.
		void OnUpdate();
		/// Draws the window while @p open is true; its close button sets it to false. A window
		/// that has no place of its own yet docks into @p dock, unless that is 0.
		void OnImGuiRender(bool& open, ImGuiID dock = 0);

		/// Whether the window had the focus in the last frame: then the terminal has the keys.
		bool HasFocus() const { return m_Focused; }
		/// Gives the window the focus in the next frame that draws it, which puts it in front
		/// of the windows it is docked with.
		void Focus() { m_WantFocus = true; }
		/// The directory that the program starts in from now on. Empty leaves it that of the
		/// editor.
		void SetWorkingDirectory(const std::filesystem::path& directory) { m_WorkingDirectory = directory; }

		/// The title of the window.
		const std::string& GetTitle() const { return m_Specification.Title; }
		/// The program and the arguments that Start runs from now on; empty runs the shell of
		/// the user.
		void SetCommand(std::vector<std::string> command) { m_Specification.Command = std::move(command); }
		/// Whether the program has started: also when it has ended since, or could not start.
		bool HasStarted() const { return m_Screen != nullptr; }

		/// Starts the program, ending the one that runs, on a terminal as a new one is: what
		/// the last program changed of the terminal goes back to how it was, and what it
		/// showed goes among the lines that scrolled off. Returns false, after an error that
		/// says why and a line in the terminal, when it cannot be started.
		bool Start();
		/// Whether a program runs.
		bool IsRunning() const;
		/// Clears the screen and the lines that scrolled off, as the program left them.
		void Clear();
		/// Has @p drawItems draw items at the top of the menu of the window, such as those of the
		/// editor, between ImGui::BeginPopup and EndPopup.
		void SetMenuItems(std::function<void()> drawItems) { m_DrawMenuItems = std::move(drawItems); }

		/// The size of a cell of the terminal in pixels of the user interface, as the window
		/// last drew it. The item "##Screen" of the window covers every line of the terminal,
		/// from the first (TerminalScreen::GetFirstLine) at its top, in cells of this size, and
		/// the room of less than a row that the window has below the last line.
		ImVec2 GetCellSize() const { return m_CellSize; }
		/// What the window shows: null until the program first starts.
		const TerminalScreen* GetScreen() const { return m_Screen.get(); }
		/// The program that the terminal runs, or null.
		PseudoTerminal* GetProgram() { return m_Program.get(); }

		/// The text that is selected, or empty.
		std::string GetSelectedText() const;
		/// Selects every line that the terminal has.
		void SelectAll();
		/// Gives the program the text of the clipboard as a paste.
		void Paste();
	private:
		void LoadFonts();
		void UpdateSize(const ImVec2& area);
		void UpdateFocus(bool focused);
		int HandleKeyboard();
		void HandleTyping(bool control);
		void HandleMouse(const ImVec2& origin, bool hovered);
		void DrawLines(const ImVec2& origin, uint64_t firstLine, uint64_t lastLine);
		void DrawMenu();
		void Send(const std::string& input);
		void ClearSelection() { m_SelectionStart = m_SelectionEnd = {}; }
		bool HasSelection() const { return m_SelectionStart != m_SelectionEnd; }
		std::pair<TerminalPosition, TerminalPosition> GetSelection() const;
		TerminalPosition GetPosition(const ImVec2& origin, const ImVec2& point) const;
	private:
		TerminalPanelSpecification m_Specification;
		std::filesystem::path m_WorkingDirectory;
		std::function<void()> m_DrawMenuItems;
		Scope<TerminalScreen> m_Screen;
		Scope<PseudoTerminal> m_Program;
		// What the program wrote that the screen has not taken on yet.
		std::string m_PendingOutput;
		// When the program was found to have stopped, whose terminal can stay open meanwhile
		// on POSIX systems, as programs that it started can keep it.
		std::optional<std::chrono::steady_clock::time_point> m_StoppedAt;
		// Whether the end of the program was shown, and whether a program could not start.
		bool m_EndShown = false;
		bool m_StartFailed = false;
		bool m_Focused = false;
		bool m_ScreenFocused = false;
		bool m_WantFocus = false;
		bool m_VisibleBefore = false;
		bool m_Following = true;
		// The first line of the terminal in the last frame, which moves on as lines are
		// dropped from those that scrolled off.
		uint64_t m_FirstLineBefore = 0;
		// The part of a turn of the wheel that did not make a whole line yet.
		float m_Wheel = 0.0f;
		ImFont* m_Font = nullptr;
		ImFont* m_BoldFont = nullptr;
		ImVec2 m_CellSize = { 0.0f, 0.0f };
		TerminalPosition m_SelectionStart;
		TerminalPosition m_SelectionEnd;
		bool m_Selecting = false;
		// Buttons pressed on the program, which hears of their release wherever it happens.
		bool m_ProgramButtons[3] = { false, false, false };
		double m_LastInputTime = 0.0;
	};

}
