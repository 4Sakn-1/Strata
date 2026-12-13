#include "Editor/TerminalPanel.h"

#include "Editor/EditorResources.h"

#include <Strata/Core/Assert.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/PlatformDetection.h>
#include <Strata/ImGui/ImGuiLayer.h>
#include <Strata/Utils/Utf8.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <optional>
#include <span>

namespace Strata {

	namespace {

		// The names of the fonts of the terminal in the atlas of ImGui, which other panels of
		// the context share.
		constexpr const char* c_FontName = "Strata Terminal";
		constexpr const char* c_BoldFontName = "Strata Terminal Bold";

		// How long the cursor shows and hides while it blinks, in seconds.
		constexpr double c_BlinkTime = 0.53;
		// How many lines a turn of the wheel scrolls.
		constexpr int c_WheelLines = 3;
		// How long a program that has stopped can keep its terminal open before the terminal
		// says that it ended: programs that it started can keep it open for good.
		constexpr std::chrono::seconds c_EndGrace{ 1 };
		// Whether Ctrl+V pastes, as the terminals of Windows have it; elsewhere it goes to the
		// program, and Ctrl+Shift+V pastes.
#ifdef ST_PLATFORM_WINDOWS
		constexpr bool c_ControlVPastes = true;
#else
		constexpr bool c_ControlVPastes = false;
#endif

		// The keys of the terminal besides those of text, and those of ImGui that they are.
		constexpr std::pair<ImGuiKey, TerminalKey> c_Keys[] = {
			{ ImGuiKey_Enter, TerminalKey::Enter }, { ImGuiKey_KeypadEnter, TerminalKey::Enter },
			{ ImGuiKey_Tab, TerminalKey::Tab }, { ImGuiKey_Backspace, TerminalKey::Backspace },
			{ ImGuiKey_Escape, TerminalKey::Escape },
			{ ImGuiKey_UpArrow, TerminalKey::Up }, { ImGuiKey_DownArrow, TerminalKey::Down },
			{ ImGuiKey_LeftArrow, TerminalKey::Left }, { ImGuiKey_RightArrow, TerminalKey::Right },
			{ ImGuiKey_Insert, TerminalKey::Insert }, { ImGuiKey_Delete, TerminalKey::Delete },
			{ ImGuiKey_Home, TerminalKey::Home }, { ImGuiKey_End, TerminalKey::End },
			{ ImGuiKey_PageUp, TerminalKey::PageUp }, { ImGuiKey_PageDown, TerminalKey::PageDown },
			{ ImGuiKey_F1, TerminalKey::F1 }, { ImGuiKey_F2, TerminalKey::F2 }, { ImGuiKey_F3, TerminalKey::F3 },
			{ ImGuiKey_F4, TerminalKey::F4 }, { ImGuiKey_F5, TerminalKey::F5 }, { ImGuiKey_F6, TerminalKey::F6 },
			{ ImGuiKey_F7, TerminalKey::F7 }, { ImGuiKey_F8, TerminalKey::F8 }, { ImGuiKey_F9, TerminalKey::F9 },
			{ ImGuiKey_F10, TerminalKey::F10 }, { ImGuiKey_F11, TerminalKey::F11 }, { ImGuiKey_F12, TerminalKey::F12 }
		};

		// The keys that make characters with Control or Alt, which give no text then, and the
		// characters that they make without Shift.
		constexpr std::pair<ImGuiKey, char32_t> c_CharacterKeys[] = {
			{ ImGuiKey_Space, U' ' }, { ImGuiKey_Apostrophe, U'\'' }, { ImGuiKey_Comma, U',' }, { ImGuiKey_Minus, U'-' },
			{ ImGuiKey_Period, U'.' }, { ImGuiKey_Slash, U'/' }, { ImGuiKey_Semicolon, U';' }, { ImGuiKey_Equal, U'=' },
			{ ImGuiKey_LeftBracket, U'[' }, { ImGuiKey_Backslash, U'\\' }, { ImGuiKey_RightBracket, U']' }, { ImGuiKey_GraveAccent, U'`' }
		};

		ImU32 ToColor(const glm::u8vec3& color)
		{
			return IM_COL32(color.r, color.g, color.b, 255);
		}

		bool IsWordCharacter(const TerminalCell& cell)
		{
			const char32_t character = cell.Characters[0];
			return character != 0 && character != U' ' && character != U'\t';
		}

	}

	TerminalPanel::TerminalPanel(TerminalPanelSpecification specification)
		: m_Specification(std::move(specification))
	{
	}

	void TerminalPanel::OnUpdate()
	{
		if (!m_Screen)
			return;

		// What the program writes waits in its terminal while the screen has enough to take
		// on, so that the program waits as well.
		if (m_Program && m_PendingOutput.size() < MaxOutputPerFrame)
			m_PendingOutput += m_Program->Read();
		if (!m_PendingOutput.empty())
		{
			const size_t taken = std::min(m_PendingOutput.size(), MaxOutputPerFrame);
			m_Screen->Write(std::string_view(m_PendingOutput).substr(0, taken));
			m_PendingOutput.erase(0, taken);
		}
		Send(m_Screen->TakeInput());

		if (!m_Program || m_EndShown || !m_PendingOutput.empty())
			return;

		const auto now = std::chrono::steady_clock::now();
		if (!m_StoppedAt && !m_Program->IsRunning())
			m_StoppedAt = now;
		if (m_Program->HasEnded() || (m_StoppedAt && now - *m_StoppedAt >= c_EndGrace))
		{
			m_EndShown = true;
			const std::optional<int> exitCode = m_Program->GetExitCode();
			m_Screen->Write("\r\n\x1b[0;90m[The program ended with exit code " + std::to_string(exitCode.value_or(-1)) + ". Press Enter to start it again.]\x1b[0m\r\n");
		}
	}

	bool TerminalPanel::Start()
	{
		const bool ranBefore = m_Program || m_StartFailed;
		m_Program.reset();
		m_PendingOutput.clear();
		m_StoppedAt.reset();
		const uint32_t columns = m_Screen ? m_Screen->GetColumns() : 80;
		const uint32_t rows = m_Screen ? m_Screen->GetRows() : 24;
		if (!m_Screen)
			m_Screen = CreateScope<TerminalScreen>(columns, rows);
		else if (ranBefore)
		{
			// What the last program changed of the terminal goes back: the screen of full-screen
			// programs, the mouse, the keys of applications, pastes, the cursor, and with a soft
			// reset the rest. The modes are left one by one, so that the screen hears of it.
			m_Screen->Write("\x1b[?1049l\x1b[?1000l\x1b[?1002l\x1b[?1003l\x1b[?1006l\x1b[?1004l\x1b[?2004l\x1b[?1l\x1b[?25h\x1b[!p");
			// What the screen showed goes into the lines that scrolled off, where the next
			// program, which can clear the screen as it starts, leaves it.
			const uint64_t rowsUsed = m_Screen->GetCursor().Line - m_Screen->GetFirstRowLine() + 1;
			m_Screen->Write("\x1b[0m\x1b[" + std::to_string(rows) + ";1H" + std::string(rowsUsed, '\n') + "\x1b[H");
			ClearSelection();
		}

		PseudoTerminalSpecification specification;
		specification.Command = m_Specification.Command;
		specification.Environment = m_Specification.Environment;
		specification.WorkingDirectory = m_WorkingDirectory;
		specification.Columns = columns;
		specification.Rows = rows;
		m_Program = PseudoTerminal::Start(specification);
		m_EndShown = false;
		m_StartFailed = !m_Program;
		m_Following = true;
		if (m_StartFailed)
			m_Screen->Write("\x1b[0;31m[The program could not be started: the console says why. Press Enter to try again.]\x1b[0m\r\n");
		return !m_StartFailed;
	}

	bool TerminalPanel::IsRunning() const
	{
		return m_Program && m_Program->IsRunning();
	}

	void TerminalPanel::Clear()
	{
		if (!m_Screen)
			return;

		// The screen and the lines that scrolled off go, and the cursor goes home: programs
		// that draw where they think the cursor is draw there again.
		m_Screen->Write("\x1b[H\x1b[2J\x1b[3J");
		ClearSelection();
		m_Following = true;
	}

	std::string TerminalPanel::GetSelectedText() const
	{
		if (!m_Screen || !HasSelection())
			return {};

		const auto [from, to] = GetSelection();
		return m_Screen->GetText(from, to);
	}

	void TerminalPanel::SelectAll()
	{
		if (!m_Screen)
			return;

		m_SelectionStart = { m_Screen->GetFirstLine(), 0 };
		m_SelectionEnd = { m_Screen->GetFirstLine() + m_Screen->GetLineCount() - 1, m_Screen->GetColumns() };
	}

	void TerminalPanel::Paste()
	{
		if (!m_Screen)
			return;

		const char* text = ImGui::GetClipboardText();
		if (!text || !*text)
			return;

		m_Screen->Paste(text);
		Send(m_Screen->TakeInput());
		m_Following = true;
	}

	void TerminalPanel::Send(const std::string& input)
	{
		if (input.empty())
			return;

		m_LastInputTime = ImGui::GetCurrentContext() ? ImGui::GetTime() : 0.0;
		if (m_Program)
			m_Program->Write(input);
	}

	std::pair<TerminalPosition, TerminalPosition> TerminalPanel::GetSelection() const
	{
		return m_SelectionStart < m_SelectionEnd ? std::pair(m_SelectionStart, m_SelectionEnd) : std::pair(m_SelectionEnd, m_SelectionStart);
	}

	void TerminalPanel::LoadFonts()
	{
		// The fonts are found in the atlas of the context every time, which holds them for as
		// long as it lives.
		ImFontAtlas& atlas = *ImGui::GetIO().Fonts;
		m_Font = m_BoldFont = nullptr;
		for (ImFont* font : atlas.Fonts)
		{
			const char* name = font->GetDebugName();
			if (std::string_view(name) == c_FontName)
				m_Font = font;
			else if (std::string_view(name) == c_BoldFontName)
				m_BoldFont = font;
		}
		if (m_Font && m_BoldFont)
			return;

		const std::span<const uint8_t> symbols = EditorResources::Get("Fonts/NotoSansSymbols2-Regular.ttf");
		const auto addFont = [&](const char* name, const char* file)
		{
			const std::span<const uint8_t> data = EditorResources::Get(file);
			ImFontConfig config;
			config.FontDataOwnedByAtlas = false;
			ImStrncpy(config.Name, name, IM_COUNTOF(config.Name));
			ImFont* font = atlas.AddFontFromMemoryTTF((void*)data.data(), (int)data.size(), FontSize, &config);

			// The symbols that the font lacks come from another, as wide as a cell.
			const float advance = font->GetFontBaked(FontSize)->FindGlyph(U'M')->AdvanceX;
			ImFontConfig merged;
			merged.FontDataOwnedByAtlas = false;
			merged.MergeMode = true;
			merged.GlyphMinAdvanceX = advance;
			merged.GlyphMaxAdvanceX = advance;
			merged.DstFont = font;
			atlas.AddFontFromMemoryTTF((void*)symbols.data(), (int)symbols.size(), FontSize, &merged);

			// No font has the corner of dentistry that some programs draw lists with: the
			// corner of boxes is as good.
			font->AddRemapCodepoint(0x23BF, 0x2514);
			return font;
		};
		m_Font = addFont(c_FontName, "Fonts/DejaVuSansMono.ttf");
		m_BoldFont = addFont(c_BoldFontName, "Fonts/DejaVuSansMono-Bold.ttf");
	}

	void TerminalPanel::UpdateFocus(bool focused)
	{
		m_Focused = focused;
		if (!m_Screen || focused == m_ScreenFocused)
			return;

		m_ScreenFocused = focused;
		m_Screen->SetFocused(focused);
		Send(m_Screen->TakeInput());
	}

	void TerminalPanel::OnImGuiRender(bool& open, ImGuiID dock)
	{
		if (!open)
		{
			m_VisibleBefore = false;
			UpdateFocus(false);
			return;
		}

		if (dock != 0)
			ImGui::SetNextWindowDockID(dock, ImGuiCond_FirstUseEver);
		if (m_WantFocus)
			ImGui::SetNextWindowFocus();
		m_WantFocus = false;

		// The window takes no focus when it appears, which would put it in front of the console
		// that it is docked behind. Hidden behind another tab, it takes no mouse either: ImGui
		// gives the focus of a window that goes to the one below it, which would bring a
		// hidden terminal to the front with the keys, and passes over windows that take
		// neither the mouse nor navigation. Its tab takes clicks all the same.
		ImGuiWindowFlags flags = ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing;
		if (!m_VisibleBefore)
			flags |= ImGuiWindowFlags_NoMouseInputs;
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
		const bool visible = ImGui::Begin(m_Specification.Title.c_str(), &open, flags);
		ImGui::PopStyleVar();
		m_VisibleBefore = visible;
		if (!visible)
		{
			ImGui::End();
			UpdateFocus(false);
			return;
		}

		LoadFonts();
		const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
		m_Focused = focused;

		// A cell is as wide as a character of the font advances, which need not be a whole
		// number of pixels: CalcTextSize rounds it up, and text would fall behind the cells.
		ImGui::PushFont(m_Font, FontSize);
		m_CellSize = ImVec2(m_Font->GetFontBaked(ImGui::GetFontSize())->GetCharAdvance(U'M'), ImGui::GetTextLineHeight());

		// The program starts once the window first shows, at the size that it has.
		const glm::u8vec3 background = TerminalScreen::GetDefaultBackground();
		ImGui::PushStyleColor(ImGuiCol_ChildBg, ToColor(background));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 2.0f));
		const bool shown = ImGui::BeginChild("##Lines", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding,
			ImGuiWindowFlags_AlwaysVerticalScrollbar | ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoScrollWithMouse);
		ImGui::PopStyleVar();
		if (shown)
		{
			// The part of the window that shows lines, which the scroll does not change.
			const ImGuiWindow* window = ImGui::GetCurrentWindow();
			const ImVec2 padding = ImGui::GetStyle().WindowPadding;
			const ImVec2 area(std::max(window->InnerRect.GetWidth() - padding.x * 2.0f, 0.0f), std::max(window->InnerRect.GetHeight() - padding.y * 2.0f, 0.0f));
			if (!m_Screen)
			{
				m_Screen = CreateScope<TerminalScreen>(80, 24);
				UpdateSize(area);
				Start();
			}
			else
				UpdateSize(area);
			UpdateFocus(focused);

			const int scrollLines = m_Focused && !ImGui::IsPopupOpen("##TerminalMenu") ? HandleKeyboard() : 0;

			// Every line that the terminal has is a line of the window, those of the screen
			// last: at the end of the window, the screen shows, from its top, with the room
			// that is left for less than a row below it. The item "##Screen" covers them, from
			// the first line at its top.
			const uint64_t lineCount = m_Screen->GetLineCount();
			const float lineHeight = m_CellSize.y;
			const float roomBelow = std::max(area.y - lineHeight * (float)m_Screen->GetRows(), 0.0f);
			const ImVec2 start = ImGui::GetCursorScreenPos();
			ImGui::InvisibleButton("##Screen", ImVec2(std::max(area.x, 1.0f), lineHeight * (float)lineCount + roomBelow),
				ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
			// The lines are hovered also while a button pressed on them makes them the active
			// item, which IsWindowHovered does not count.
			const bool hovered = ImGui::IsItemHovered();

			// While the window follows the output, it scrolls to its end, where the screen
			// shows. The user stops it by scrolling up, and starts it again by scrolling to the
			// end or typing.
			const float scroll = ImGui::GetScrollY();
			const float scrollMax = ImGui::GetScrollMaxY();
			if (ImGui::GetActiveID() == ImGui::GetWindowScrollbarID(ImGui::GetCurrentWindow(), ImGuiAxis_Y))
				m_Following = scroll >= scrollMax - 1.0f;
			else if (!m_Following && scroll >= scrollMax - 1.0f)
				m_Following = true;
			// Lines dropped from those that scrolled off move the others up, under a view that
			// stays on its text.
			const uint64_t firstLine = m_Screen->GetFirstLine();
			if (!m_Following && firstLine > m_FirstLineBefore)
				ImGui::SetScrollY(std::max(0.0f, scroll - (float)(firstLine - m_FirstLineBefore) * lineHeight));
			m_FirstLineBefore = firstLine;
			if (scrollLines != 0)
			{
				ImGui::SetScrollY(std::clamp(scroll + (float)scrollLines * lineHeight, 0.0f, scrollMax));
				if (scrollLines < 0 && scrollMax > 0.0f)
					m_Following = false;
			}
			if (m_Following)
				ImGui::SetScrollY(lineHeight * (float)(lineCount - m_Screen->GetRows()));

			const ImVec2 origin = start;
			HandleMouse(origin, hovered);

			// The lines from the top of the window to its bottom are drawn.
			const uint64_t first = m_Screen->GetFirstLine();
			const float top = ImGui::GetWindowPos().y - origin.y;
			const uint64_t firstVisible = first + (uint64_t)std::max(0.0f, std::floor(top / lineHeight));
			const uint64_t lastVisible = std::min(first + lineCount, firstVisible + (uint64_t)std::ceil(area.y / lineHeight) + 2);
			DrawLines(origin, firstVisible, lastVisible);

			if (hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right)
				&& (m_Screen->GetMouseMode() == TerminalMouseMode::None || ImGui::GetIO().KeyShift))
				ImGui::OpenPopup("##TerminalMenu");
			DrawMenu();
		}
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopFont();
		ImGui::End();
	}

	void TerminalPanel::UpdateSize(const ImVec2& area)
	{
		if (m_CellSize.x <= 0.0f || m_CellSize.y <= 0.0f)
			return;

		const uint32_t columns = (uint32_t)std::clamp(std::floor(area.x / m_CellSize.x), 1.0f, (float)TerminalScreen::MaxSize);
		const uint32_t rows = (uint32_t)std::clamp(std::floor(area.y / m_CellSize.y), 1.0f, (float)TerminalScreen::MaxSize);
		if (columns == m_Screen->GetColumns() && rows == m_Screen->GetRows())
			return;

		// The lines wrap anew, under a selection that would no longer cover its text.
		ClearSelection();
		m_Screen->Resize(columns, rows);
		if (m_Program)
			m_Program->Resize(columns, rows);
	}

	int TerminalPanel::HandleKeyboard()
	{
		const ImGuiIO& io = ImGui::GetIO();
		// The key of shortcuts, which ImGui calls Ctrl: Cmd on macOS, where ImGui calls the
		// Control key Super, and Control is the Control of the terminal.
		const bool macOS = io.ConfigMacOSXBehaviors;
		const bool command = io.KeyCtrl && !io.KeyAlt;
		const bool control = macOS ? io.KeySuper : io.KeyCtrl;

		// Copying and pasting come before the keys that go to the program. Ctrl+C copies what
		// is selected and goes to the program otherwise.
		if (command && ImGui::IsKeyPressed(ImGuiKey_C, false) && (HasSelection() || io.KeyShift || macOS))
		{
			if (HasSelection())
				ImGui::SetClipboardText(GetSelectedText().c_str());
			if (!io.KeyShift)
				ClearSelection();
			return 0;
		}
		if (command && ImGui::IsKeyPressed(ImGuiKey_V, false) && (io.KeyShift || macOS || c_ControlVPastes))
		{
			Paste();
			return 0;
		}
		// Cmd is for the editor, not for the program.
		if (macOS && io.KeyCtrl)
			return 0;

		// A program that has ended starts again with Enter.
		if (!IsRunning() && (m_EndShown || m_StartFailed))
		{
			if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))
				Start();
			return 0;
		}

		// Shift with the keys of pages goes through the lines that scrolled off, which
		// full-screen programs do not have.
		if (io.KeyShift && !control && !io.KeyAlt && !m_Screen->IsAlternateScreen())
		{
			const int page = (int)m_Screen->GetRows();
			if (ImGui::IsKeyPressed(ImGuiKey_PageUp, true))
				return -page;
			if (ImGui::IsKeyPressed(ImGuiKey_PageDown, true))
				return page;
		}

		const TerminalModifiers modifiers = { io.KeyShift, control, io.KeyAlt };
		for (const auto& [imguiKey, key] : c_Keys)
		{
			if (ImGui::IsKeyPressed(imguiKey, true))
				m_Screen->SendKey(key, modifiers);
		}
		HandleTyping(control);
		const std::string input = m_Screen->TakeInput();
		if (!input.empty())
		{
			Send(input);
			m_Following = true;
			ClearSelection();
		}
		return 0;
	}

	void TerminalPanel::HandleTyping(bool control)
	{
		const ImGuiIO& io = ImGui::GetIO();
		const bool alt = io.KeyAlt;

		// The characters that the system made of the keys come as text: what was typed with
		// neither Control nor Alt, and what AltGr makes, which is Ctrl+Alt on Windows and the
		// right Alt on Linux, or Option on macOS.
		const bool composes = alt && (io.ConfigMacOSXBehaviors || !ImGui::IsKeyDown(ImGuiKey_LeftAlt));
		const ImVector<ImWchar>& characters = io.InputQueueCharacters;
		if (!characters.empty() && ((!control && !alt) || composes))
		{
			for (const ImWchar character : characters)
				m_Screen->SendCharacter((char32_t)character);
			return;
		}

		// With the left Alt, the text that came goes after an escape, as Alt sends it.
		if (!characters.empty() && alt && !control)
		{
			for (const ImWchar character : characters)
				m_Screen->SendCharacter((char32_t)character, { io.KeyShift, false, true });
			return;
		}

		// Otherwise the system makes no text, as with Control: the keys make the characters
		// that terminals send for them.
		const auto send = [&](char32_t character)
		{
			if (io.KeyShift && character >= U'a' && character <= U'z')
				character = character - U'a' + U'A';
			m_Screen->SendCharacter(character, { io.KeyShift, control, alt });
		};
		if (!control && !alt)
			return;
		for (int key = ImGuiKey_A; key <= ImGuiKey_Z; key++)
		{
			if (ImGui::IsKeyPressed((ImGuiKey)key, true))
				send(U'a' + (char32_t)(key - ImGuiKey_A));
		}
		for (int key = ImGuiKey_0; key <= ImGuiKey_9; key++)
		{
			if (ImGui::IsKeyPressed((ImGuiKey)key, true))
				send(U'0' + (char32_t)(key - ImGuiKey_0));
		}
		for (const auto& [imguiKey, character] : c_CharacterKeys)
		{
			if (ImGui::IsKeyPressed(imguiKey, true))
				send(character);
		}
	}

	TerminalPosition TerminalPanel::GetPosition(const ImVec2& origin, const ImVec2& point) const
	{
		const float row = std::floor((point.y - origin.y) / m_CellSize.y);
		const float column = std::round((point.x - origin.x) / m_CellSize.x);
		const uint64_t first = m_Screen->GetFirstLine();
		const uint64_t last = first + m_Screen->GetLineCount() - 1;
		const uint64_t line = row < 0.0f ? first : std::min(first + (uint64_t)row, last);
		return { line, (uint32_t)std::clamp(column, 0.0f, (float)m_Screen->GetColumns()) };
	}

	void TerminalPanel::HandleMouse(const ImVec2& origin, bool hovered)
	{
		const ImGuiIO& io = ImGui::GetIO();
		const ImVec2 mouse = io.MousePos;
		const TerminalModifiers modifiers = { io.KeyShift, io.ConfigMacOSXBehaviors ? io.KeySuper : io.KeyCtrl, io.KeyAlt };

		// Whole turns of the wheel make the events of programs and the lines of full-screen
		// programs: touchpads turn it by little in every frame.
		m_Wheel = hovered ? m_Wheel + io.MouseWheel : 0.0f;
		const int turns = (int)m_Wheel;
		m_Wheel -= (float)turns;
		const TerminalPosition position = GetPosition(origin, mouse);
		const uint64_t firstRow = m_Screen->GetFirstRowLine();
		const uint32_t screenRow = position.Line >= firstRow ? (uint32_t)(position.Line - firstRow) : 0;
		const uint32_t screenColumn = (uint32_t)std::clamp(std::floor((mouse.x - origin.x) / m_CellSize.x), 0.0f, (float)(m_Screen->GetColumns() - 1));

		// Programs that ask for the mouse get it, unless Shift is held, which selects.
		const TerminalMouseMode mode = m_Screen->GetMouseMode();
		if (mode != TerminalMouseMode::None && !io.KeyShift)
		{
			constexpr TerminalMouseButton c_Buttons[] = { TerminalMouseButton::Left, TerminalMouseButton::Right, TerminalMouseButton::Middle };
			bool held = false;
			for (int button = 0; button < 3; button++)
			{
				if (hovered && ImGui::IsMouseClicked(button))
				{
					m_Screen->SendMouseButton(c_Buttons[button], true, screenColumn, screenRow, modifiers);
					m_ProgramButtons[button] = true;
				}
				if (m_ProgramButtons[button] && ImGui::IsMouseReleased(button))
				{
					m_Screen->SendMouseButton(c_Buttons[button], false, screenColumn, screenRow, modifiers);
					m_ProgramButtons[button] = false;
				}
				held = held || m_ProgramButtons[button];
			}
			if ((mode == TerminalMouseMode::Move && hovered) || (mode == TerminalMouseMode::Drag && held))
			{
				if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)
					m_Screen->SendMouseMove(screenColumn, screenRow, modifiers);
			}
			for (int turn = 0; turn < std::abs(turns); turn++)
			{
				const TerminalMouseButton wheel = turns > 0 ? TerminalMouseButton::WheelUp : TerminalMouseButton::WheelDown;
				m_Screen->SendMouseButton(wheel, true, screenColumn, screenRow, modifiers);
			}
			Send(m_Screen->TakeInput());
			return;
		}

		// A full-screen program that does not ask for the mouse scrolls with the arrows.
		if (m_Screen->IsAlternateScreen())
		{
			for (int i = 0; i < c_WheelLines * std::abs(turns); i++)
				m_Screen->SendKey(turns > 0 ? TerminalKey::Up : TerminalKey::Down);
			Send(m_Screen->TakeInput());
		}
		else if (hovered && io.MouseWheel != 0.0f)
		{
			// The lines that scrolled off move as smoothly as the wheel turns. The window
			// stops following the output once it has lines to go up to.
			ImGui::SetScrollY(std::max(0.0f, ImGui::GetScrollY() - io.MouseWheel * c_WheelLines * m_CellSize.y));
			if (io.MouseWheel > 0.0f && ImGui::GetScrollMaxY() > 0.0f)
				m_Following = false;
		}

		if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		{
			// A double click selects the word under the mouse.
			const std::vector<TerminalCell> cells = m_Screen->GetLine(position.Line);
			uint32_t column = std::min(position.Column, m_Screen->GetColumns() - 1);
			if ((mouse.x - origin.x) / m_CellSize.x < (float)position.Column && column > 0)
				column--;
			uint32_t begin = column;
			uint32_t end = column;
			if (IsWordCharacter(cells[column]))
			{
				while (begin > 0 && (IsWordCharacter(cells[begin - 1]) || cells[begin - 1].Width == 0))
					begin--;
				while (end < cells.size() && (IsWordCharacter(cells[end]) || cells[end].Width == 0))
					end++;
			}
			m_SelectionStart = { position.Line, begin };
			m_SelectionEnd = { position.Line, end };
			m_Selecting = false;
		}
		else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			m_SelectionStart = m_SelectionEnd = position;
			m_Selecting = true;
		}
		else if (m_Selecting && ImGui::IsMouseDown(ImGuiMouseButton_Left))
		{
			m_SelectionEnd = position;
			// The window scrolls while the mouse selects beyond its edges.
			const ImVec2 windowMin = ImGui::GetWindowPos();
			const ImVec2 windowMax = ImVec2(windowMin.x + ImGui::GetWindowSize().x, windowMin.y + ImGui::GetWindowSize().y);
			if (mouse.y < windowMin.y && ImGui::GetScrollY() > 0.0f)
			{
				ImGui::SetScrollY(ImGui::GetScrollY() - m_CellSize.y);
				m_Following = false;
			}
			else if (mouse.y > windowMax.y)
				ImGui::SetScrollY(ImGui::GetScrollY() + m_CellSize.y);
		}
		else if (m_Selecting)
		{
			m_Selecting = false;
		}
	}

	void TerminalPanel::DrawLines(const ImVec2& origin, uint64_t firstLine, uint64_t lastLine)
	{
		ImDrawList& drawList = *ImGui::GetWindowDrawList();
		const ImVec2 cell = m_CellSize;
		const float fontSize = ImGui::GetFontSize();
		const uint64_t first = m_Screen->GetFirstLine();
		const bool selection = HasSelection();
		const auto [selectionFrom, selectionTo] = GetSelection();
		const ImU32 selectionColor = ImGui::GetColorU32(ImGuiCol_TextSelectedBg);

		for (uint64_t line = firstLine; line < lastLine; line++)
		{
			const std::vector<TerminalCell> cells = m_Screen->GetLine(line);
			const float y = origin.y + (float)(line - first) * cell.y;

			// Backgrounds, merged where cells next to each other have the same.
			for (size_t column = 0; column < cells.size();)
			{
				const TerminalCell& start = cells[column];
				size_t end = column + 1;
				while (end < cells.size() && cells[end].DefaultBackground == start.DefaultBackground && cells[end].Background == start.Background)
					end++;
				if (!start.DefaultBackground)
					drawList.AddRectFilled(ImVec2(origin.x + column * cell.x, y), ImVec2(origin.x + end * cell.x, y + cell.y), ToColor(start.Background));
				column = end;
			}

			if (selection && line >= selectionFrom.Line && line <= selectionTo.Line)
			{
				const uint32_t from = line == selectionFrom.Line ? selectionFrom.Column : 0;
				const uint32_t to = line == selectionTo.Line ? selectionTo.Column : (uint32_t)cells.size();
				if (to > from)
					drawList.AddRectFilled(ImVec2(origin.x + from * cell.x, y), ImVec2(origin.x + to * cell.x, y + cell.y), selectionColor);
			}

			// Text, every character in its own cell, so that no glyph whose advance differs
			// from a cell moves those after it. A wide character is drawn in the middle of its
			// two cells.
			std::string text;
			for (size_t column = 0; column < cells.size(); column++)
			{
				const TerminalCell& current = cells[column];
				if (current.Width == 0)
					continue;

				const float x = origin.x + column * cell.x;
				const float width = cell.x * (float)current.Width;
				const ImU32 color = ToColor(current.Foreground);
				if (current.Characters[0] != 0)
				{
					text.clear();
					for (const char32_t character : current.Characters)
					{
						if (character == 0)
							break;
						Utf8::Append(text, character);
					}
					const float offset = current.Width == 2 ? cell.x * 0.5f : 0.0f;
					drawList.AddText(current.Bold ? m_BoldFont : m_Font, fontSize, ImVec2(x + offset, y), color, text.data(), text.data() + text.size());
				}
				if (current.Underline)
					drawList.AddLine(ImVec2(x, y + cell.y - 1.0f), ImVec2(x + width, y + cell.y - 1.0f), color);
				if (current.Strikethrough)
					drawList.AddLine(ImVec2(x, y + cell.y * 0.5f), ImVec2(x + width, y + cell.y * 0.5f), color);
			}
		}

		// The cursor, where the program puts it: hollow while the terminal has no focus.
		const TerminalPosition cursor = m_Screen->GetCursor();
		if (!m_Screen->IsCursorVisible() || cursor.Line < firstLine || cursor.Line >= lastLine || !IsRunning())
			return;

		const double time = ImGui::GetTime() - m_LastInputTime;
		if (m_Focused && m_Screen->IsCursorBlinking() && std::fmod(time, c_BlinkTime * 2.0) >= c_BlinkTime)
			return;

		const ImVec2 min(origin.x + cursor.Column * cell.x, origin.y + (float)(cursor.Line - first) * cell.y);
		const ImU32 color = ToColor(TerminalScreen::GetDefaultForeground());
		if (!m_Focused)
			drawList.AddRect(min, ImVec2(min.x + cell.x, min.y + cell.y), color);
		else if (m_Screen->GetCursorShape() == TerminalCursorShape::Bar)
			drawList.AddRectFilled(min, ImVec2(min.x + 2.0f, min.y + cell.y), color);
		else if (m_Screen->GetCursorShape() == TerminalCursorShape::Underline)
			drawList.AddRectFilled(ImVec2(min.x, min.y + cell.y - 2.0f), ImVec2(min.x + cell.x, min.y + cell.y), color);
		else
		{
			// The character under a block shows in the color of the background.
			drawList.AddRectFilled(min, ImVec2(min.x + cell.x, min.y + cell.y), color);
			const std::vector<TerminalCell> cells = m_Screen->GetLine(cursor.Line);
			if (cursor.Column < cells.size() && cells[cursor.Column].Characters[0] != 0)
			{
				std::string text;
				for (const char32_t character : cells[cursor.Column].Characters)
				{
					if (character == 0)
						break;
					Utf8::Append(text, character);
				}
				drawList.AddText(cells[cursor.Column].Bold ? m_BoldFont : m_Font, fontSize, min, ToColor(TerminalScreen::GetDefaultBackground()), text.c_str());
			}
		}
	}

	void TerminalPanel::DrawMenu()
	{
		if (!ImGui::BeginPopup("##TerminalMenu"))
			return;

		// The menu has the font of the editor, which is the first of the atlas unless another
		// is named.
		const ImGuiIO& io = ImGui::GetIO();
		ImGui::PushFont(io.FontDefault ? io.FontDefault : io.Fonts->Fonts[0], ImGuiLayer::FontSize);
		if (m_DrawMenuItems)
		{
			m_DrawMenuItems();
			ImGui::Separator();
		}
		if (ImGui::MenuItem("Copy", nullptr, false, HasSelection()))
			ImGui::SetClipboardText(GetSelectedText().c_str());
		if (ImGui::MenuItem("Paste"))
			Paste();
		if (ImGui::MenuItem("Select All"))
			SelectAll();
		ImGui::Separator();
		if (ImGui::MenuItem("Clear"))
			Clear();
		if (ImGui::MenuItem("Restart"))
			Start();
		ImGui::PopFont();
		ImGui::EndPopup();
	}

}
