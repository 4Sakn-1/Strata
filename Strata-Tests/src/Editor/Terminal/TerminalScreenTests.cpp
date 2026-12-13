#include "TestUtils.h"

#include <Editor/Terminal/TerminalScreen.h>

#include <Strata/Utils/Utf8.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// The text of a line as the screen shows it, a space for every empty cell, without the
	// second cells of wide characters.
	std::string LineText(const TerminalScreen& screen, uint64_t line)
	{
		std::string text;
		for (const TerminalCell& cell : screen.GetLine(line))
		{
			if (cell.Width == 0)
				continue;
			if (cell.Characters[0] == 0)
				text += ' ';
			for (const char32_t character : cell.Characters)
			{
				if (character == 0)
					break;
				Utf8::Append(text, character);
			}
		}
		return text;
	}

	// The text of a row of the screen.
	std::string RowText(const TerminalScreen& screen, uint32_t row)
	{
		return LineText(screen, screen.GetFirstRowLine() + row);
	}

	TerminalCell CellAt(const TerminalScreen& screen, uint32_t row, uint32_t column)
	{
		return screen.GetLine(screen.GetFirstRowLine() + row).at(column);
	}

}

TEST_CASE("Terminal screens show text where the cursor writes it", "[editor][terminal]")
{
	TerminalScreen screen(10, 4);
	CHECK(screen.GetColumns() == 10);
	CHECK(screen.GetRows() == 4);
	CHECK(screen.GetFirstLine() == 0);
	CHECK(screen.GetLineCount() == 4);
	CHECK(screen.GetCursor() == TerminalPosition{ 0, 0 });

	screen.Write("hello\r\nworld");
	CHECK(RowText(screen, 0) == "hello     ");
	CHECK(RowText(screen, 1) == "world     ");
	CHECK(screen.GetCursor() == TerminalPosition{ 1, 5 });

	// Escape sequences move the cursor and erase.
	screen.Write("\x1b[1;3HXY\x1b[2;1H\x1b[K");
	CHECK(RowText(screen, 0) == "heXYo     ");
	CHECK(RowText(screen, 1) == "          ");
	CHECK(screen.GetCursor() == TerminalPosition{ 1, 0 });

	// Text and sequences may be cut anywhere between two writes.
	screen.Write("\x1b[");
	screen.Write("3;2Ha\xC3");
	screen.Write("\xA9");
	CHECK(RowText(screen, 2) == " a\xC3\xA9       ");
	screen.Write("\r\n\xF0\x9F");
	screen.Write("\x98");
	screen.Write("\x80!");
	CHECK(CellAt(screen, 3, 0).Characters[0] == U'\U0001F600');
	CHECK(CellAt(screen, 3, 2).Characters[0] == U'!');
}

TEST_CASE("Terminal screens wrap long lines and know which lines go on", "[editor][terminal]")
{
	TerminalScreen screen(5, 4);
	screen.Write("abcdefgh\r\nij");
	CHECK(RowText(screen, 0) == "abcde");
	CHECK(RowText(screen, 1) == "fgh  ");
	CHECK(RowText(screen, 2) == "ij   ");
	const uint64_t first = screen.GetFirstRowLine();
	CHECK(screen.IsWrapped(first));
	CHECK_FALSE(screen.IsWrapped(first + 1));
	CHECK_FALSE(screen.IsWrapped(first + 3));

	// The text of lines that go on is joined; others end in a line break, without the
	// spaces at their end.
	CHECK(screen.GetText({ first, 0 }, { first + 2, 5 }) == "abcdefgh\nij");
	CHECK(screen.GetText({ first, 2 }, { first + 1, 1 }) == "cdef");
	CHECK(screen.GetText({ first + 1, 0 }, { first + 1, 5 }) == "fgh");
	CHECK(screen.GetText({ first + 2, 0 }, { first + 2, 0 }).empty());
	CHECK(screen.GetText({ first + 2, 1 }, { first, 0 }).empty());
	// Positions out of the screen are moved into it: the last row, which is empty, is a line
	// of its own.
	CHECK(screen.GetText({ 0, 0 }, { 1000, 1000 }) == "abcdefgh\nij\n");
}

TEST_CASE("Terminal screens show the colors and the looks of text", "[editor][terminal]")
{
	TerminalScreen screen(20, 2);
	const std::array<glm::u8vec3, 16>& palette = TerminalScreen::GetDefaultPalette();

	screen.Write("a\x1b[31mb\x1b[1;4;3;9mc\x1b[0m\x1b[38;2;10;20;30;48;5;4md\x1b[0m\x1b[7me\x1b[0m\x1b[8mf\x1b[0m");
	const TerminalCell plain = CellAt(screen, 0, 0);
	CHECK(plain.Foreground == TerminalScreen::GetDefaultForeground());
	CHECK(plain.DefaultBackground);
	CHECK_FALSE(plain.Bold);

	const TerminalCell red = CellAt(screen, 0, 1);
	CHECK(red.Foreground == palette[1]);

	// Bold makes the first 8 colors bright.
	const TerminalCell styled = CellAt(screen, 0, 2);
	CHECK(styled.Foreground == palette[9]);
	CHECK(styled.Bold);
	CHECK(styled.Underline);
	CHECK(styled.Italic);
	CHECK(styled.Strikethrough);

	const TerminalCell colored = CellAt(screen, 0, 3);
	CHECK(colored.Foreground == glm::u8vec3(10, 20, 30));
	CHECK(colored.Background == palette[4]);
	CHECK_FALSE(colored.DefaultBackground);

	const TerminalCell reversed = CellAt(screen, 0, 4);
	CHECK(reversed.Foreground == TerminalScreen::GetDefaultBackground());
	CHECK(reversed.Background == TerminalScreen::GetDefaultForeground());
	CHECK_FALSE(reversed.DefaultBackground);

	const TerminalCell concealed = CellAt(screen, 0, 5);
	CHECK(concealed.Characters[0] == 0);

	// Colors of the user's choosing.
	std::array<glm::u8vec3, 16> custom = palette;
	custom[1] = { 200, 100, 50 };
	screen.SetColors({ 1, 2, 3 }, { 4, 5, 6 }, custom);
	CHECK(CellAt(screen, 0, 0).Foreground == glm::u8vec3(1, 2, 3));
	CHECK(CellAt(screen, 0, 1).Foreground == glm::u8vec3(200, 100, 50));
	CHECK(CellAt(screen, 1, 0).Background == glm::u8vec3(4, 5, 6));
}

TEST_CASE("Terminal screens give wide characters two cells and keep combining characters", "[editor][terminal]")
{
	TerminalScreen screen(10, 2);
	screen.Write("\xE6\xBC\xA2x" "e\xCC\x81");
	const TerminalCell wide = CellAt(screen, 0, 0);
	CHECK(wide.Width == 2);
	CHECK(wide.Characters[0] == U'漢');
	CHECK(CellAt(screen, 0, 1).Width == 0);
	CHECK(CellAt(screen, 0, 1).Characters[0] == 0);
	CHECK(CellAt(screen, 0, 2).Characters[0] == U'x');

	const TerminalCell combined = CellAt(screen, 0, 3);
	CHECK(combined.Characters[0] == U'e');
	CHECK(combined.Characters[1] == U'́');
	CHECK(combined.Characters[2] == 0);

	const uint64_t line = screen.GetFirstRowLine();
	CHECK(screen.GetText({ line, 0 }, { line, 10 }) == "\xE6\xBC\xA2x" "e\xCC\x81");
}

TEST_CASE("Terminal screens keep the lines that scroll off the top", "[editor][terminal]")
{
	TerminalScreen screen(8, 3, 4);
	for (int i = 0; i < 5; i++)
		screen.Write("line " + std::to_string(i) + "\r\n");

	// Five lines and the empty one of the cursor: three scrolled off.
	CHECK(screen.GetFirstLine() == 0);
	CHECK(screen.GetLineCount() == 6);
	CHECK(screen.GetFirstRowLine() == 3);
	CHECK(LineText(screen, 0) == "line 0  ");
	CHECK(LineText(screen, 2) == "line 2  ");
	CHECK(RowText(screen, 0) == "line 3  ");
	CHECK(screen.GetCursor() == TerminalPosition{ 5, 0 });
	CHECK(screen.GetText({ 1, 0 }, { 4, 8 }) == "line 1\nline 2\nline 3\nline 4");

	// The oldest go once there are more than the screen keeps; the others keep their numbers.
	for (int i = 5; i < 8; i++)
		screen.Write("line " + std::to_string(i) + "\r\n");
	CHECK(screen.GetFirstLine() == 2);
	CHECK(screen.GetLineCount() == 7);
	CHECK(LineText(screen, 2) == "line 2  ");
	CHECK(LineText(screen, 5) == "line 5  ");
	CHECK_THROWS_AS(screen.GetLine(1), AssertionException);
	CHECK_THROWS_AS(screen.GetLine(9), AssertionException);
	CHECK_THROWS_AS(screen.IsWrapped(9), AssertionException);

	// Lines that wrapped keep going on once they scrolled off.
	// The line wraps, and three line breaks scroll it and the rest off.
	screen.Write("abcdefghij\r\n\r\n\r\n");
	const uint64_t wrapped = screen.GetFirstRowLine() - 2;
	CHECK(LineText(screen, wrapped) == "abcdefgh");
	CHECK(screen.IsWrapped(wrapped));
	CHECK_FALSE(screen.IsWrapped(wrapped + 1));
	CHECK(screen.GetText({ wrapped, 0 }, { wrapped + 1, 8 }) == "abcdefghij");

	// Programs can clear them.
	const uint64_t rowLine = screen.GetFirstRowLine();
	screen.Write("\x1b[3J");
	CHECK(screen.GetLineCount() == 3);
	CHECK(screen.GetFirstLine() == rowLine);
	CHECK(screen.GetFirstRowLine() == rowLine);
}

TEST_CASE("Terminal screens that keep no lines drop those that scroll off", "[editor][terminal]")
{
	TerminalScreen screen(8, 2, 0);
	screen.Write("a\r\nb\r\nc");
	CHECK(screen.GetFirstLine() == 1);
	CHECK(screen.GetLineCount() == 2);
	CHECK(RowText(screen, 0) == "b       ");
}

TEST_CASE("Full-screen programs on terminal screens have a screen of their own", "[editor][terminal]")
{
	TerminalScreen screen(8, 3);
	screen.Write("shell\r\n");
	CHECK_FALSE(screen.IsAlternateScreen());

	screen.Write("\x1b[?1049h");
	CHECK(screen.IsAlternateScreen());
	CHECK(RowText(screen, 0) == "        ");
	for (int i = 0; i < 6; i++)
		screen.Write("full\r\n");
	// Nothing scrolls off a screen of its own into the lines that the screen keeps.
	CHECK(screen.GetLineCount() == 3);

	screen.Write("\x1b[?1049l");
	CHECK_FALSE(screen.IsAlternateScreen());
	CHECK(RowText(screen, 0) == "shell   ");
}

TEST_CASE("Terminal screens wrap their lines anew when they are resized", "[editor][terminal]")
{
	TerminalScreen screen(10, 3);
	screen.Write("abcdefghij");
	screen.Resize(10, 3);
	screen.Resize(5, 3);
	CHECK(screen.GetColumns() == 5);
	CHECK(RowText(screen, 0) == "abcde");
	CHECK(RowText(screen, 1) == "fghij");
	CHECK(screen.IsWrapped(screen.GetFirstRowLine()));

	screen.Resize(12, 4);
	CHECK(screen.GetRows() == 4);
	CHECK(RowText(screen, 0) == "abcdefghij  ");

	CHECK_THROWS_AS(screen.Resize(0, 3), AssertionException);
	CHECK_THROWS_AS(screen.Resize(5, TerminalScreen::MaxSize + 1), AssertionException);
	CHECK_THROWS_AS(TerminalScreen(TerminalScreen::MaxSize + 1, 3), AssertionException);
	CHECK_THROWS_AS(TerminalScreen(5, 0), AssertionException);
}

TEST_CASE("Terminal screens follow the cursor, the title and the bell that programs ask for", "[editor][terminal]")
{
	TerminalScreen screen(10, 3);
	CHECK(screen.IsCursorVisible());
	CHECK(screen.GetCursorShape() == TerminalCursorShape::Block);
	CHECK(screen.GetTitle().empty());

	screen.Write("\x1b[?25l");
	CHECK_FALSE(screen.IsCursorVisible());
	screen.Write("\x1b[?25h\x1b[6 q");
	CHECK(screen.IsCursorVisible());
	CHECK(screen.GetCursorShape() == TerminalCursorShape::Bar);
	CHECK_FALSE(screen.IsCursorBlinking());
	screen.Write("\x1b[3 q");
	CHECK(screen.GetCursorShape() == TerminalCursorShape::Underline);
	CHECK(screen.IsCursorBlinking());

	// The title may come in pieces.
	screen.Write("\x1b]0;A ti");
	screen.Write("tle\x07");
	CHECK(screen.GetTitle() == "A title");

	screen.Write("\x07\x07");
	CHECK(screen.GetBellCount() == 2);
}

TEST_CASE("Terminal screens send keys and text as a terminal does", "[editor][terminal]")
{
	TerminalScreen screen(10, 3);
	CHECK(screen.TakeInput().empty());

	screen.SendCharacter(U'a');
	screen.SendCharacter(U'é');
	screen.SendKey(TerminalKey::Enter);
	CHECK(screen.TakeInput() == "a\xC3\xA9\r");
	CHECK(screen.TakeInput().empty());

	screen.SendCharacter(U'c', { .Control = true });
	screen.SendCharacter(U'x', { .Alt = true });
	screen.SendKey(TerminalKey::Backspace);
	screen.SendKey(TerminalKey::Tab, { .Shift = true });
	screen.SendKey(TerminalKey::Escape);
	CHECK(screen.TakeInput() == "\x03\x1bx\x7f\x1b[Z\x1b");

	screen.SendKey(TerminalKey::Up);
	screen.SendKey(TerminalKey::Right, { .Control = true });
	screen.SendKey(TerminalKey::Delete);
	screen.SendKey(TerminalKey::F1);
	screen.SendKey(TerminalKey::F12);
	CHECK(screen.TakeInput() == "\x1b[A\x1b[1;5C\x1b[3~\x1bOP\x1b[24~");

	// Programs that ask for the keys of an application get those.
	screen.Write("\x1b[?1h");
	screen.SendKey(TerminalKey::Up);
	CHECK(screen.TakeInput() == "\x1bOA");
}

TEST_CASE("Terminal screens send keys with Shift, Control and Alt as xterm does", "[editor][terminal]")
{
	TerminalScreen screen(10, 3);
	using std::string_literals::operator""s;

	// Enter, Escape and Backspace stay what they are with Shift and Control, which shells
	// would otherwise type as text.
	screen.SendKey(TerminalKey::Enter, { .Shift = true });
	screen.SendKey(TerminalKey::Enter, { .Control = true });
	screen.SendKey(TerminalKey::Backspace, { .Shift = true });
	screen.SendKey(TerminalKey::Escape, { .Shift = true, .Control = true });
	CHECK(screen.TakeInput() == "\r\r\x7f\x1b");
	screen.SendKey(TerminalKey::Backspace, { .Control = true });
	screen.SendKey(TerminalKey::Tab, { .Control = true });
	CHECK(screen.TakeInput() == "\x08\t");
	// Alt puts an escape first.
	screen.SendKey(TerminalKey::Enter, { .Alt = true });
	screen.SendKey(TerminalKey::Backspace, { .Alt = true });
	screen.SendKey(TerminalKey::Escape, { .Alt = true });
	CHECK(screen.TakeInput() == "\x1b\r\x1b\x7f\x1b\x1b");

	// Control makes the control characters of terminals.
	const std::pair<char32_t, std::string> c_Controls[] = {
		{ U'a', "\x01" }, { U'i', "\t" }, { U'j', "\n" }, { U'm', "\r" }, { U'z', "\x1a" }, { U'A', "\x01" },
		{ U'[', "\x1b" }, { U'\\', "\x1c" }, { U']', "\x1d" }, { U'^', "\x1e" }, { U'_', "\x1f" }, { U'@', "\0"s },
		{ U' ', "\0"s }, { U'2', "\0"s }, { U'3', "\x1b" }, { U'6', "\x1e" }, { U'-', "\x1f" }, { U'/', "\x1f" },
		{ U'7', "\x1f" }, { U'8', "\x7f" }, { U'?', "\x7f" }
	};
	for (const auto& [character, sent] : c_Controls)
	{
		INFO("U+" << std::hex << (uint32_t)character);
		screen.SendCharacter(character, { .Control = true });
		CHECK(screen.TakeInput() == sent);
	}
	// Characters that make none are sent as they are, and Shift is in the character.
	screen.SendCharacter(U'1', { .Control = true });
	screen.SendCharacter(U'é', { .Control = true });
	screen.SendCharacter(U'F', { .Shift = true, .Alt = true });
	screen.SendCharacter(U'>', { .Shift = true, .Alt = true });
	screen.SendCharacter(U'[', { .Control = true, .Alt = true });
	CHECK(screen.TakeInput() == "1\xC3\xA9\x1b" "F\x1b>\x1b\x1b");
}

TEST_CASE("Terminal screens paste text as typed and marked where programs ask for it", "[editor][terminal]")
{
	TerminalScreen screen(10, 3);
	screen.Paste("one\r\ntwo\nthree\x1b[201~\tx");
	CHECK(screen.TakeInput() == "one\rtwo\rthree[201~\tx");

	screen.Write("\x1b[?2004h");
	screen.Paste("a\nb");
	CHECK(screen.TakeInput() == "\x1b[200~a\rb\x1b[201~");
}

TEST_CASE("Terminal screens answer what programs ask of the terminal", "[editor][terminal]")
{
	TerminalScreen screen(10, 3);
	screen.Write("ab\x1b[6n");
	CHECK(screen.TakeInput() == "\x1b[1;3R");

	// Programs that ask hear of the focus.
	screen.SetFocused(true);
	CHECK(screen.TakeInput().empty());
	screen.Write("\x1b[?1004h");
	screen.SetFocused(false);
	screen.SetFocused(true);
	CHECK(screen.TakeInput() == "\x1b[O\x1b[I");
}

TEST_CASE("Terminal screens report the mouse to programs that ask for it", "[editor][terminal]")
{
	TerminalScreen screen(10, 3);
	CHECK(screen.GetMouseMode() == TerminalMouseMode::None);
	screen.SendMouseButton(TerminalMouseButton::Left, true, 2, 1);
	CHECK(screen.TakeInput().empty());

	screen.Write("\x1b[?1000h\x1b[?1006h");
	CHECK(screen.GetMouseMode() == TerminalMouseMode::Click);
	screen.SendMouseButton(TerminalMouseButton::Left, true, 2, 1);
	screen.SendMouseButton(TerminalMouseButton::Left, false, 2, 1);
	screen.SendMouseButton(TerminalMouseButton::WheelDown, true, 50, 50);
	CHECK(screen.TakeInput() == "\x1b[<0;3;2M\x1b[<0;3;2m\x1b[<65;10;3M");

	screen.Write("\x1b[?1002h");
	CHECK(screen.GetMouseMode() == TerminalMouseMode::Drag);
	screen.Write("\x1b[?1003h");
	CHECK(screen.GetMouseMode() == TerminalMouseMode::Move);
	screen.TakeInput();
	screen.SendMouseMove(4, 0);
	CHECK(screen.TakeInput() == "\x1b[<35;5;1M");
	screen.Write("\x1b[?1003l");
	CHECK(screen.GetMouseMode() == TerminalMouseMode::None);
}
