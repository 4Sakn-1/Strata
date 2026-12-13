#pragma once

#include <Strata/Core/Base.h>

#include <glm/glm.hpp>

#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	/// What a cell of a TerminalScreen shows.
	struct TerminalCell
	{
		/// The most characters that a cell holds: one, and the combining characters after it.
		static constexpr size_t MaxCharacters = 6;

		/// The characters of the cell, zero after the last. None for a cell that shows nothing,
		/// and for the second cell of a wide character.
		std::array<char32_t, MaxCharacters> Characters = {};
		/// How many cells the character takes: 2 for a wide character, whose second cell has
		/// 0; 1 otherwise.
		uint8_t Width = 1;
		/// The colors of the text and of the cell, reversed already where the program asks for
		/// it.
		glm::u8vec3 Foreground = { 0, 0, 0 };
		glm::u8vec3 Background = { 0, 0, 0 };
		/// Whether the cell has the background of the terminal, which needs no drawing.
		bool DefaultBackground = true;
		bool Bold = false;
		bool Italic = false;
		bool Underline = false;
		bool Strikethrough = false;
	};

	/// A place on a TerminalScreen: a line, counted from the first that the screen ever had
	/// (see TerminalScreen::GetFirstLine), and a column.
	struct TerminalPosition
	{
		uint64_t Line = 0;
		uint32_t Column = 0;

		auto operator<=>(const TerminalPosition&) const = default;
	};

	/// The keys besides those of text that a terminal sends to its program.
	enum class TerminalKey
	{
		Enter, Tab, Backspace, Escape,
		Up, Down, Left, Right,
		Insert, Delete, Home, End, PageUp, PageDown,
		F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12
	};

	/// The keys held with a key, a character or a button.
	struct TerminalModifiers
	{
		bool Shift = false;
		bool Control = false;
		bool Alt = false;
	};

	/// The buttons of the mouse that a terminal reports to its program, and the turns of the
	/// wheel, which it reports as buttons.
	enum class TerminalMouseButton
	{
		Left, Middle, Right, WheelUp, WheelDown
	};

	/// What the mouse does that the program wants to hear of.
	enum class TerminalMouseMode
	{
		/// Nothing: the mouse selects text.
		None,
		/// Presses and releases of buttons.
		Click,
		/// Those, and moves while a button is held.
		Drag,
		/// Those, and every move.
		Move
	};

	/// How the program asks for the cursor to look.
	enum class TerminalCursorShape
	{
		Block, Underline, Bar
	};

	/// The screen of a terminal, as an xterm shows it: the text and the escape sequences that
	/// a program writes (see PseudoTerminal) become cells with colors, a cursor, a title and
	/// lines that scrolled off the top, and the keys, text and mouse of the user become what
	/// the program reads. libvterm interprets them.
	///
	/// Lines are counted from the first that the screen ever had: the lines that scrolled off
	/// come first, then the rows of the screen. The oldest are dropped once there are more
	/// than the screen keeps; the numbers of the others stay, so that what is selected stays
	/// where it is while the program writes.
	class TerminalScreen
	{
	public:
		/// The largest number of columns and rows.
		static constexpr uint32_t MaxSize = 1024;
		/// How many lines that scrolled off the top a screen keeps unless it is told otherwise.
		static constexpr size_t DefaultScrollback = 5000;

		/// A screen of @p columns by @p rows cells, from 1 to MaxSize, that keeps up to
		/// @p scrollback lines that scrolled off the top. A size out of range is a mistake of
		/// the caller.
		TerminalScreen(uint32_t columns, uint32_t rows, size_t scrollback = DefaultScrollback);
		~TerminalScreen();

		TerminalScreen(const TerminalScreen&) = delete;
		TerminalScreen& operator=(const TerminalScreen&) = delete;

		/// Shows what the program wrote: UTF-8 with escape sequences, which may be cut
		/// anywhere between two calls. The bytes of a character that is not whole yet wait
		/// for the next call.
		void Write(std::string_view output);
		/// What the program is to read since the last call: the keys, text and mouse of the
		/// user, and the answers to what the program asked of the terminal.
		std::string TakeInput();

		/// Changes the size of the screen, which wraps the lines anew. A size out of range is
		/// a mistake of the caller.
		void Resize(uint32_t columns, uint32_t rows);
		uint32_t GetColumns() const { return m_Columns; }
		uint32_t GetRows() const { return m_Rows; }

		/// The number of the oldest line that the screen still has.
		uint64_t GetFirstLine() const;
		/// How many lines the screen has: those that scrolled off the top, and its rows.
		uint64_t GetLineCount() const;
		/// The number of the line that the first row of the screen shows.
		uint64_t GetFirstRowLine() const { return GetFirstLine() + GetLineCount() - m_Rows; }
		/// The cells of @p line, one for every column. A line that the screen does not have
		/// is a mistake of the caller.
		std::vector<TerminalCell> GetLine(uint64_t line) const;
		/// Whether @p line goes on in the next line, as a line that was too long for the
		/// screen does. A line that the screen does not have is a mistake of the caller.
		bool IsWrapped(uint64_t line) const;
		/// The text from @p from up to @p to, without it: the lines without the spaces at
		/// their end, joined by "\n" unless one goes on in the next. Positions out of the
		/// lines that the screen has are moved to the nearest that it has.
		std::string GetText(TerminalPosition from, TerminalPosition to) const;

		/// Where the cursor is.
		TerminalPosition GetCursor() const;
		bool IsCursorVisible() const { return m_CursorVisible; }
		bool IsCursorBlinking() const { return m_CursorBlinking; }
		TerminalCursorShape GetCursorShape() const { return m_CursorShape; }
		/// The title that the program gave the terminal, or empty.
		const std::string& GetTitle() const { return m_Title; }
		/// Whether the program shows a screen of its own, as full-screen programs do: lines do
		/// not scroll off it into those that the screen keeps.
		bool IsAlternateScreen() const { return m_AlternateScreen; }
		/// What the program wants to hear of the mouse.
		TerminalMouseMode GetMouseMode() const { return m_MouseMode; }
		/// How many times the program rang the bell.
		uint64_t GetBellCount() const { return m_Bells; }

		/// The colors of text and cells that the program does not color, and the first 16
		/// colors that it can name.
		void SetColors(const glm::u8vec3& foreground, const glm::u8vec3& background, const std::array<glm::u8vec3, 16>& palette);

		/// Sends @p key to the program as xterm does by default: the keys of the cursor, of
		/// editing and the function keys with what is held named in their sequence, Enter,
		/// Escape and Backspace as their characters whatever is held (Backspace as ^H with
		/// Control), Tab with Shift as a back tab; Alt puts an escape before all of them.
		void SendKey(TerminalKey key, TerminalModifiers modifiers = {});
		/// Sends a character to the program, as typed, the character that Shift makes
		/// included: with Control the control character that terminals make of it (^A for
		/// "a", ESC for "[", NUL for "2" or space, ^_ for "-" or "/", DEL for "8" or "?"),
		/// or the character itself for those that make none, and with Alt after an escape.
		void SendCharacter(char32_t character, TerminalModifiers modifiers = {});
		/// Sends @p text to the program as a paste: its line breaks as the Enter key, and
		/// marked as a paste where the program asks for that.
		void Paste(std::string_view text);
		/// Tells the program that the mouse moved to @p column and @p row of the screen, or
		/// that a button was pressed or released there, where it wants to hear of that (see
		/// GetMouseMode); nothing otherwise. Places out of the screen are moved to its edge.
		void SendMouseMove(uint32_t column, uint32_t row, TerminalModifiers modifiers = {});
		void SendMouseButton(TerminalMouseButton button, bool pressed, uint32_t column, uint32_t row, TerminalModifiers modifiers = {});
		/// Tells the program that the terminal got or lost the focus, where it wants to hear
		/// of that.
		void SetFocused(bool focused);

		/// The colors that a screen has unless it is told otherwise: those of the scheme
		/// Campbell of Windows Terminal, light gray on black and 16 colors to name.
		static glm::u8vec3 GetDefaultForeground();
		static glm::u8vec3 GetDefaultBackground();
		static const std::array<glm::u8vec3, 16>& GetDefaultPalette();
	private:
		struct Impl;
		friend struct Impl;
	private:
		Scope<Impl> m_Impl;
		uint32_t m_Columns = 0;
		uint32_t m_Rows = 0;
		std::string m_Title;
		std::string m_TitleBeingSet;
		bool m_CursorVisible = true;
		bool m_CursorBlinking = true;
		TerminalCursorShape m_CursorShape = TerminalCursorShape::Block;
		bool m_AlternateScreen = false;
		TerminalMouseMode m_MouseMode = TerminalMouseMode::None;
		uint64_t m_Bells = 0;
	};

}
