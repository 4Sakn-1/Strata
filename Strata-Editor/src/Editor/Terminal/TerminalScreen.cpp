#include "Editor/Terminal/TerminalScreen.h"

#include <Strata/Core/Assert.h>
#include <Strata/Utils/Utf8.h>

#include <vterm.h>

#include <algorithm>
#include <deque>
#include <optional>
#include <string>
#include <utility>

namespace Strata {

	namespace {

		// What libvterm puts into the second cell of a wide character.
		constexpr uint32_t c_WideCharacterContinuation = 0xFFFFFFFF;

		VTermColor ToColor(const glm::u8vec3& color)
		{
			VTermColor result;
			vterm_color_rgb(&result, color.r, color.g, color.b);
			return result;
		}

		int ToModifiers(TerminalModifiers modifiers)
		{
			int result = VTERM_MOD_NONE;
			if (modifiers.Shift)
				result |= VTERM_MOD_SHIFT;
			if (modifiers.Control)
				result |= VTERM_MOD_CTRL;
			if (modifiers.Alt)
				result |= VTERM_MOD_ALT;
			return result;
		}

		VTermKey ToKey(TerminalKey key)
		{
			switch (key)
			{
				case TerminalKey::Enter:     return VTERM_KEY_ENTER;
				case TerminalKey::Tab:       return VTERM_KEY_TAB;
				case TerminalKey::Backspace: return VTERM_KEY_BACKSPACE;
				case TerminalKey::Escape:    return VTERM_KEY_ESCAPE;
				case TerminalKey::Up:        return VTERM_KEY_UP;
				case TerminalKey::Down:      return VTERM_KEY_DOWN;
				case TerminalKey::Left:      return VTERM_KEY_LEFT;
				case TerminalKey::Right:     return VTERM_KEY_RIGHT;
				case TerminalKey::Insert:    return VTERM_KEY_INS;
				case TerminalKey::Delete:    return VTERM_KEY_DEL;
				case TerminalKey::Home:      return VTERM_KEY_HOME;
				case TerminalKey::End:       return VTERM_KEY_END;
				case TerminalKey::PageUp:    return VTERM_KEY_PAGEUP;
				case TerminalKey::PageDown:  return VTERM_KEY_PAGEDOWN;
				default:
					return (VTermKey)VTERM_KEY_FUNCTION(1 + (int)key - (int)TerminalKey::F1);
			}
		}

		int ToButton(TerminalMouseButton button)
		{
			switch (button)
			{
				case TerminalMouseButton::Left:      return 1;
				case TerminalMouseButton::Middle:    return 2;
				case TerminalMouseButton::Right:     return 3;
				case TerminalMouseButton::WheelUp:   return 4;
				case TerminalMouseButton::WheelDown: return 5;
			}
			return 1;
		}

		bool IsBlank(const VTermScreenCell& cell)
		{
			return cell.chars[0] == 0 && VTERM_COLOR_IS_DEFAULT_BG(&cell.bg) && !cell.attrs.reverse;
		}

	}

	struct TerminalScreen::Impl
	{
		// A line that scrolled off the top, without the blank cells at its end.
		struct HistoryLine
		{
			std::vector<VTermScreenCell> Cells;
			bool Wrapped = false;
		};

		TerminalScreen& Owner;
		VTerm* Terminal = nullptr;
		VTermScreen* Screen = nullptr;
		VTermState* State = nullptr;
		std::string Input;
		// The bytes of a character that the last write cut off.
		std::string PendingOutput;
		std::deque<HistoryLine> History;
		size_t MaxHistory = 0;
		uint64_t Dropped = 0;

		Impl(TerminalScreen& owner, uint32_t columns, uint32_t rows, size_t scrollback)
			: Owner(owner), MaxHistory(scrollback)
		{
			Terminal = vterm_new((int)rows, (int)columns);
			vterm_set_utf8(Terminal, 1);
			vterm_output_set_callback(Terminal, &Impl::OnOutput, this);

			State = vterm_obtain_state(Terminal);
			vterm_state_set_bold_highbright(State, 1);

			static const VTermScreenCallbacks callbacks = {
				nullptr,             // damage
				nullptr,             // moverect
				nullptr,             // movecursor
				&Impl::OnProperty,   // settermprop
				&Impl::OnBell,       // bell
				nullptr,             // resize
				&Impl::OnPushLine,   // sb_pushline
				&Impl::OnPopLine,    // sb_popline
				&Impl::OnClearLines  // sb_clear
			};
			Screen = vterm_obtain_screen(Terminal);
			vterm_screen_set_callbacks(Screen, &callbacks, this);
			vterm_screen_enable_altscreen(Screen, 1);
			vterm_screen_enable_reflow(Screen, true);
			vterm_screen_reset(Screen, 1);
		}

		~Impl()
		{
			vterm_free(Terminal);
		}

		VTermScreenCell MakeBlankCell() const
		{
			VTermScreenCell cell = {};
			cell.width = 1;
			vterm_state_get_default_colors(State, &cell.fg, &cell.bg);
			return cell;
		}

		TerminalCell Convert(const VTermScreenCell& raw) const
		{
			TerminalCell cell;
			if (raw.chars[0] == c_WideCharacterContinuation)
				cell.Width = 0;
			else
			{
				cell.Width = (uint8_t)std::clamp((int)raw.width, 1, 2);
				if (!raw.attrs.conceal)
				{
					for (size_t i = 0; i < TerminalCell::MaxCharacters && raw.chars[i] != 0; i++)
						cell.Characters[i] = (char32_t)raw.chars[i];
				}
			}

			VTermColor foreground = raw.fg;
			VTermColor background = raw.bg;
			bool defaultBackground = VTERM_COLOR_IS_DEFAULT_BG(&background);
			vterm_screen_convert_color_to_rgb(Screen, &foreground);
			vterm_screen_convert_color_to_rgb(Screen, &background);
			cell.Foreground = { foreground.rgb.red, foreground.rgb.green, foreground.rgb.blue };
			cell.Background = { background.rgb.red, background.rgb.green, background.rgb.blue };
			if (raw.attrs.reverse)
			{
				std::swap(cell.Foreground, cell.Background);
				defaultBackground = false;
			}
			cell.DefaultBackground = defaultBackground;
			cell.Bold = raw.attrs.bold;
			cell.Italic = raw.attrs.italic;
			cell.Underline = raw.attrs.underline != VTERM_UNDERLINE_OFF;
			cell.Strikethrough = raw.attrs.strike;
			return cell;
		}

		static void OnOutput(const char* bytes, size_t size, void* user)
		{
			static_cast<Impl*>(user)->Input.append(bytes, size);
		}

		static int OnProperty(VTermProp property, VTermValue* value, void* user)
		{
			TerminalScreen& owner = static_cast<Impl*>(user)->Owner;
			switch (property)
			{
				case VTERM_PROP_CURSORVISIBLE:
					owner.m_CursorVisible = value->boolean != 0;
					break;
				case VTERM_PROP_CURSORBLINK:
					owner.m_CursorBlinking = value->boolean != 0;
					break;
				case VTERM_PROP_ALTSCREEN:
					owner.m_AlternateScreen = value->boolean != 0;
					break;
				case VTERM_PROP_TITLE:
					// The title may come in pieces.
					if (value->string.initial)
						owner.m_TitleBeingSet.clear();
					owner.m_TitleBeingSet.append(value->string.str, value->string.len);
					if (value->string.final)
						owner.m_Title = std::exchange(owner.m_TitleBeingSet, {});
					break;
				case VTERM_PROP_CURSORSHAPE:
					owner.m_CursorShape = value->number == VTERM_PROP_CURSORSHAPE_UNDERLINE ? TerminalCursorShape::Underline
						: value->number == VTERM_PROP_CURSORSHAPE_BAR_LEFT ? TerminalCursorShape::Bar : TerminalCursorShape::Block;
					break;
				case VTERM_PROP_MOUSE:
					owner.m_MouseMode = value->number == VTERM_PROP_MOUSE_CLICK ? TerminalMouseMode::Click
						: value->number == VTERM_PROP_MOUSE_DRAG ? TerminalMouseMode::Drag
						: value->number == VTERM_PROP_MOUSE_MOVE ? TerminalMouseMode::Move : TerminalMouseMode::None;
					break;
				default:
					break;
			}
			return 1;
		}

		static int OnBell(void* user)
		{
			static_cast<Impl*>(user)->Owner.m_Bells++;
			return 1;
		}

		static int OnPushLine(int columns, const VTermScreenCell* cells, void* user)
		{
			Impl& impl = *static_cast<Impl*>(user);
			HistoryLine line;
			int length = columns;
			while (length > 0 && IsBlank(cells[length - 1]))
				length--;
			line.Cells.assign(cells, cells + length);
			// libvterm has moved its lines up already: the first row is now the one after the
			// line, and says whether it goes on from it. A line that scrolls off with others at
			// once, as when the program scrolls by several lines, is not known to go on.
			const VTermLineInfo* next = vterm_state_get_lineinfo(impl.State, 0);
			line.Wrapped = next && next->continuation;

			impl.History.push_back(std::move(line));
			while (impl.History.size() > impl.MaxHistory)
			{
				impl.History.pop_front();
				impl.Dropped++;
			}
			return 1;
		}

		static int OnPopLine(int columns, VTermScreenCell* cells, void* user)
		{
			Impl& impl = *static_cast<Impl*>(user);
			if (impl.History.empty())
				return 0;

			const HistoryLine& line = impl.History.back();
			const VTermScreenCell blank = impl.MakeBlankCell();
			for (int column = 0; column < columns; column++)
				cells[column] = column < (int)line.Cells.size() ? line.Cells[column] : blank;
			impl.History.pop_back();
			return 1;
		}

		static int OnClearLines(void* user)
		{
			Impl& impl = *static_cast<Impl*>(user);
			impl.Dropped += impl.History.size();
			impl.History.clear();
			return 1;
		}
	};

	TerminalScreen::TerminalScreen(uint32_t columns, uint32_t rows, size_t scrollback)
		: m_Columns(columns), m_Rows(rows)
	{
		ST_VERIFY(columns >= 1 && columns <= MaxSize && rows >= 1 && rows <= MaxSize, "A terminal screen of {0} by {1} cells is out of range", columns, rows);
		m_Impl = CreateScope<Impl>(*this, columns, rows, scrollback);
		SetColors(GetDefaultForeground(), GetDefaultBackground(), GetDefaultPalette());
	}

	TerminalScreen::~TerminalScreen() = default;

	void TerminalScreen::Write(std::string_view output)
	{
		// libvterm takes a character whose bytes are cut between two writes for two wrong
		// ones: the bytes of one that is not whole wait for the next write.
		std::string& pending = m_Impl->PendingOutput;
		pending.append(output);
		size_t whole = pending.size();
		for (size_t back = 1; back <= 3 && back <= pending.size(); back++)
		{
			const unsigned char byte = (unsigned char)pending[pending.size() - back];
			if ((byte & 0xC0) == 0x80)
				continue;
			const size_t length = (byte & 0xE0) == 0xC0 ? 2 : (byte & 0xF0) == 0xE0 ? 3 : (byte & 0xF8) == 0xF0 ? 4 : 1;
			if (length > back)
				whole = pending.size() - back;
			break;
		}

		vterm_input_write(m_Impl->Terminal, pending.data(), whole);
		pending.erase(0, whole);
	}

	std::string TerminalScreen::TakeInput()
	{
		return std::exchange(m_Impl->Input, {});
	}

	void TerminalScreen::Resize(uint32_t columns, uint32_t rows)
	{
		ST_VERIFY(columns >= 1 && columns <= MaxSize && rows >= 1 && rows <= MaxSize, "A terminal screen of {0} by {1} cells is out of range", columns, rows);
		if (columns == m_Columns && rows == m_Rows)
			return;

		m_Columns = columns;
		m_Rows = rows;
		vterm_set_size(m_Impl->Terminal, (int)rows, (int)columns);
	}

	uint64_t TerminalScreen::GetFirstLine() const
	{
		return m_Impl->Dropped;
	}

	uint64_t TerminalScreen::GetLineCount() const
	{
		return m_Impl->History.size() + m_Rows;
	}

	std::vector<TerminalCell> TerminalScreen::GetLine(uint64_t line) const
	{
		ST_VERIFY(line >= GetFirstLine() && line < GetFirstLine() + GetLineCount(), "The terminal screen has no line {0}", line);

		std::vector<TerminalCell> cells;
		cells.reserve(m_Columns);
		const uint64_t index = line - GetFirstLine();
		if (index < m_Impl->History.size())
		{
			const std::vector<VTermScreenCell>& history = m_Impl->History[index].Cells;
			const VTermScreenCell blank = m_Impl->MakeBlankCell();
			for (uint32_t column = 0; column < m_Columns; column++)
				cells.push_back(m_Impl->Convert(column < history.size() ? history[column] : blank));
			return cells;
		}

		VTermPos position = { (int)(index - m_Impl->History.size()), 0 };
		for (; position.col < (int)m_Columns; position.col++)
		{
			VTermScreenCell raw = {};
			vterm_screen_get_cell(m_Impl->Screen, position, &raw);
			cells.push_back(m_Impl->Convert(raw));
		}
		return cells;
	}

	bool TerminalScreen::IsWrapped(uint64_t line) const
	{
		ST_VERIFY(line >= GetFirstLine() && line < GetFirstLine() + GetLineCount(), "The terminal screen has no line {0}", line);

		const uint64_t index = line - GetFirstLine();
		if (index < m_Impl->History.size())
			return m_Impl->History[index].Wrapped;

		// The information of a line says whether it goes on from the one before it.
		const int next = (int)(index - m_Impl->History.size()) + 1;
		if (next >= (int)m_Rows)
			return false;
		const VTermLineInfo* info = vterm_state_get_lineinfo(m_Impl->State, next);
		return info && info->continuation;
	}

	std::string TerminalScreen::GetText(TerminalPosition from, TerminalPosition to) const
	{
		const uint64_t first = GetFirstLine();
		const uint64_t end = first + GetLineCount();
		const auto clamp = [&](TerminalPosition position)
		{
			if (position.Line < first)
				return TerminalPosition{ first, 0 };
			if (position.Line >= end)
				return TerminalPosition{ end - 1, m_Columns };
			position.Column = std::min(position.Column, m_Columns);
			return position;
		};
		from = clamp(from);
		to = clamp(to);
		if (from >= to)
			return {};

		std::string text;
		for (uint64_t line = from.Line; line <= to.Line; line++)
		{
			const std::vector<TerminalCell> cells = GetLine(line);
			const uint32_t start = line == from.Line ? from.Column : 0;
			const uint32_t stop = line == to.Line ? to.Column : m_Columns;
			std::string part;
			for (uint32_t column = start; column < stop; column++)
			{
				const TerminalCell& cell = cells[column];
				if (cell.Width == 0)
					continue;
				if (cell.Characters[0] == 0)
					part += ' ';
				for (const char32_t character : cell.Characters)
				{
					if (character == 0)
						break;
					Utf8::Append(part, character);
				}
			}

			const bool wrapped = IsWrapped(line);
			if (!wrapped || line == to.Line)
			{
				while (!part.empty() && part.back() == ' ')
					part.pop_back();
			}
			text += part;
			if (line != to.Line && !wrapped)
				text += '\n';
		}
		return text;
	}

	TerminalPosition TerminalScreen::GetCursor() const
	{
		VTermPos position = {};
		vterm_state_get_cursorpos(m_Impl->State, &position);
		return { GetFirstRowLine() + (uint64_t)std::max(position.row, 0), (uint32_t)std::max(position.col, 0) };
	}

	void TerminalScreen::SetColors(const glm::u8vec3& foreground, const glm::u8vec3& background, const std::array<glm::u8vec3, 16>& palette)
	{
		for (int index = 0; index < 16; index++)
		{
			const VTermColor color = ToColor(palette[index]);
			vterm_state_set_palette_color(m_Impl->State, index, &color);
		}
		const VTermColor defaultForeground = ToColor(foreground);
		const VTermColor defaultBackground = ToColor(background);
		vterm_screen_set_default_colors(m_Impl->Screen, &defaultForeground, &defaultBackground);
	}

	void TerminalScreen::SendKey(TerminalKey key, TerminalModifiers modifiers)
	{
		// libvterm would send Enter, Escape and Backspace with Shift or Control in the form of
		// CSI u, which shells do not read: they type them as text.
		const std::string_view escape = modifiers.Alt ? "\x1b" : "";
		switch (key)
		{
			case TerminalKey::Enter:
				// In the mode of new lines that the program can ask for, Enter is CR LF.
				vterm_keyboard_key(m_Impl->Terminal, VTERM_KEY_ENTER, modifiers.Alt ? VTERM_MOD_ALT : VTERM_MOD_NONE);
				return;
			case TerminalKey::Escape:
				m_Impl->Input += escape;
				m_Impl->Input += '\x1b';
				return;
			case TerminalKey::Backspace:
				m_Impl->Input += escape;
				m_Impl->Input += modifiers.Control ? '\x08' : '\x7f';
				return;
			case TerminalKey::Tab:
				vterm_keyboard_key(m_Impl->Terminal, VTERM_KEY_TAB, (VTermModifier)ToModifiers({ modifiers.Shift, false, modifiers.Alt }));
				return;
			default:
				vterm_keyboard_key(m_Impl->Terminal, ToKey(key), (VTermModifier)ToModifiers(modifiers));
				return;
		}
	}

	void TerminalScreen::SendCharacter(char32_t character, TerminalModifiers modifiers)
	{
		// The character carries Shift already.
		std::string text = modifiers.Alt ? "\x1b" : "";
		std::optional<char> control;
		if (modifiers.Control)
		{
			if (character >= U'a' && character <= U'z')
				control = (char)(character - U'a' + 1);
			else if (character >= U'@' && character <= U'_')
				control = (char)(character - U'@');
			else
			{
				switch (character)
				{
					case U' ': case U'2': control = '\x00'; break;
					case U'3': control = '\x1b'; break;
					case U'4': control = '\x1c'; break;
					case U'5': control = '\x1d'; break;
					case U'6': case U'~': control = '\x1e'; break;
					case U'-': case U'/': case U'7': control = '\x1f'; break;
					case U'8': case U'?': control = '\x7f'; break;
					default: break;
				}
			}
		}
		if (control)
			text += *control;
		else
			Utf8::Append(text, character);
		m_Impl->Input += text;
	}

	void TerminalScreen::Paste(std::string_view text)
	{
		// Line breaks are the Enter key, as terminals paste them. Other control characters
		// are left out: an escape would let pasted text end the paste and pass as typed.
		std::string pasted;
		pasted.reserve(text.size());
		for (size_t i = 0; i < text.size(); i++)
		{
			const char character = text[i];
			if (character == '\r' && i + 1 < text.size() && text[i + 1] == '\n')
				continue;
			if (character == '\n' || character == '\r')
				pasted += '\r';
			else if (character == '\t' || ((unsigned char)character >= 0x20 && character != 0x7F))
				pasted += character;
		}

		vterm_keyboard_start_paste(m_Impl->Terminal);
		m_Impl->Input += pasted;
		vterm_keyboard_end_paste(m_Impl->Terminal);
	}

	void TerminalScreen::SendMouseMove(uint32_t column, uint32_t row, TerminalModifiers modifiers)
	{
		// libvterm would keep the buttons held meanwhile and report none of them later.
		if (m_MouseMode == TerminalMouseMode::None)
			return;

		const int clampedRow = (int)std::min(row, m_Rows - 1);
		const int clampedColumn = (int)std::min(column, m_Columns - 1);
		vterm_mouse_move(m_Impl->Terminal, clampedRow, clampedColumn, (VTermModifier)ToModifiers(modifiers));
	}

	void TerminalScreen::SendMouseButton(TerminalMouseButton button, bool pressed, uint32_t column, uint32_t row, TerminalModifiers modifiers)
	{
		if (m_MouseMode == TerminalMouseMode::None)
			return;

		SendMouseMove(column, row, modifiers);
		vterm_mouse_button(m_Impl->Terminal, ToButton(button), pressed, (VTermModifier)ToModifiers(modifiers));
	}

	void TerminalScreen::SetFocused(bool focused)
	{
		if (focused)
			vterm_state_focus_in(m_Impl->State);
		else
			vterm_state_focus_out(m_Impl->State);
	}

	glm::u8vec3 TerminalScreen::GetDefaultForeground()
	{
		return { 0xCC, 0xCC, 0xCC };
	}

	glm::u8vec3 TerminalScreen::GetDefaultBackground()
	{
		return { 0x0C, 0x0C, 0x0C };
	}

	const std::array<glm::u8vec3, 16>& TerminalScreen::GetDefaultPalette()
	{
		static const std::array<glm::u8vec3, 16> s_Palette = {
			glm::u8vec3{ 0x0C, 0x0C, 0x0C }, glm::u8vec3{ 0xC5, 0x0F, 0x1F }, glm::u8vec3{ 0x13, 0xA1, 0x0E }, glm::u8vec3{ 0xC1, 0x9C, 0x00 },
			glm::u8vec3{ 0x00, 0x37, 0xDA }, glm::u8vec3{ 0x88, 0x17, 0x98 }, glm::u8vec3{ 0x3A, 0x96, 0xDD }, glm::u8vec3{ 0xCC, 0xCC, 0xCC },
			glm::u8vec3{ 0x76, 0x76, 0x76 }, glm::u8vec3{ 0xE7, 0x48, 0x56 }, glm::u8vec3{ 0x16, 0xC6, 0x0C }, glm::u8vec3{ 0xF9, 0xF1, 0xA5 },
			glm::u8vec3{ 0x3B, 0x78, 0xFF }, glm::u8vec3{ 0xB4, 0x00, 0x9E }, glm::u8vec3{ 0x61, 0xD6, 0xD6 }, glm::u8vec3{ 0xF2, 0xF2, 0xF2 }
		};
		return s_Palette;
	}

}
