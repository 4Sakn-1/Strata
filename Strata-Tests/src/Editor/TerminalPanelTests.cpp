#include "Editor/Automation/AutomationTestUtils.h"
#include "Editor/EditorTestUtils.h"
#include "TestUtils.h"

#include <Editor/Automation/AgentEndpoint.h>
#include <Editor/Automation/LocalChannel.h>
#include <Editor/EditorLayer.h>
#include <Editor/TerminalPanel.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/KeyCodes.h>
#include <Strata/ImGui/ImGuiItemRecorder.h>
#include <Strata/Project/Project.h>
#include <Strata/Utils/Json.h>
#include <Strata/Utils/PlatformUtils.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <imgui.h>
#include <imgui_internal.h>

#include <chrono>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::StartsWith;

namespace {

	// Far longer than programs take to answer, also in Debug builds and on busy machines.
	constexpr std::chrono::seconds c_Patience{ 30 };

	// An editor whose terminal runs "StrataTests --terminal <scenario>" (see
	// RunTerminalScenario), large enough for the terminal to have room.
	EditorSpecification Scenario(const std::string& scenario)
	{
		EditorSpecification specification;
		specification.TerminalCommand = { FileSystem::ToString(FileSystem::GetExecutablePath()), "--terminal", scenario };
		return specification;
	}

	constexpr glm::uvec2 c_EditorSize = { 1600, 900 };

	std::string GetText(const TerminalPanel& terminal)
	{
		const TerminalScreen* screen = terminal.GetScreen();
		if (!screen)
			return {};
		return screen->GetText({ screen->GetFirstLine(), 0 }, { screen->GetFirstLine() + screen->GetLineCount(), 0 });
	}

	// Runs frames until @p done holds. Returns false, saying what the terminal shows, when it
	// does not in time.
	bool RunUntil(EditorFixture& fixture, const std::function<bool()>& done)
	{
		const auto deadline = std::chrono::steady_clock::now() + c_Patience;
		while (!done())
		{
			if (std::chrono::steady_clock::now() > deadline)
			{
				UNSCOPED_INFO("The terminal shows: " << GetText(fixture.GetEditor().GetTerminal()));
				return false;
			}
			fixture.RunFrames();
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}
		return true;
	}

	// Runs frames until the terminal shows @p text, and two more, after which the window has
	// scrolled to what came, as ImGui scrolls windows in the frame after they are told to.
	bool RunUntilShown(EditorFixture& fixture, const std::string& text)
	{
		TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
		if (!RunUntil(fixture, [&] { return GetText(terminal).find(text) != std::string::npos; }))
			return false;
		fixture.RunFrames(2);
		return true;
	}

	// Shows the terminal, which waits behind the console, and has it start its program.
	void ShowTerminal(EditorFixture& fixture)
	{
		// The tab is where the last frame put it, which a project that opened moves.
		fixture.RunFrames(2);
		fixture.ClickItem(TerminalPanel::Title);
		REQUIRE(RunUntil(fixture, [&] { return fixture.GetEditor().GetTerminal().GetScreen() != nullptr; }));
	}

	// The last line of the terminal that shows @p text.
	std::optional<uint64_t> FindLine(const TerminalPanel& terminal, const std::string& text)
	{
		const TerminalScreen& screen = *terminal.GetScreen();
		for (uint64_t line = screen.GetFirstLine() + screen.GetLineCount(); line-- > screen.GetFirstLine();)
		{
			if (screen.GetText({ line, 0 }, { line, screen.GetColumns() }) == text)
				return line;
		}
		return std::nullopt;
	}

	// Runs frames until the terminal shows the line @p text whole, with the cursor at the start
	// of a line after it. The line break after a line can come after the line itself, and
	// move the lines once more.
	bool RunUntilLineEnded(EditorFixture& fixture, const std::string& text)
	{
		const TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
		if (!RunUntil(fixture, [&]
		{
			const std::optional<uint64_t> line = FindLine(terminal, text);
			const TerminalPosition cursor = terminal.GetScreen()->GetCursor();
			return line && cursor.Line > *line && cursor.Column == 0;
		}))
			return false;
		fixture.RunFrames(2);
		return true;
	}

	// Runs frames until the scenario "count" has written all of its lines.
	bool RunUntilCounted(EditorFixture& fixture)
	{
		return RunUntilLineEnded(fixture, "line 300");
	}

	// The middle of a cell of the terminal, in pixels of the user interface.
	glm::vec2 GetCellCenter(EditorFixture& fixture, TerminalPosition position)
	{
		const TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
		const ImGuiItem& screen = fixture.GetItem("##Screen", TerminalPanel::Title);
		const ImVec2 cell = terminal.GetCellSize();
		const float row = (float)(position.Line - terminal.GetScreen()->GetFirstLine());
		return screen.Min + glm::vec2(((float)position.Column + 0.5f) * cell.x, (row + 0.5f) * cell.y);
	}

	// The left edge of a cell, where a selection starts or ends.
	glm::vec2 GetCellEdge(EditorFixture& fixture, TerminalPosition position)
	{
		return GetCellCenter(fixture, position) - glm::vec2(fixture.GetEditor().GetTerminal().GetCellSize().x * 0.5f, 0.0f);
	}

	// The brightest red of the pixels of @p image in the cells of @p line from @p fromColumn up
	// to @p toColumn.
	uint8_t GetBrightest(EditorFixture& fixture, const Image& image, uint64_t line, uint32_t fromColumn, uint32_t toColumn)
	{
		const ImVec2 cell = fixture.GetEditor().GetTerminal().GetCellSize();
		const glm::vec2 min = GetCellEdge(fixture, { line, fromColumn }) - glm::vec2(0.0f, cell.y * 0.5f);
		uint8_t value = 0;
		for (uint32_t y = (uint32_t)min.y; y < (uint32_t)(min.y + cell.y); y++)
		{
			for (uint32_t x = (uint32_t)std::ceil(min.x); x < (uint32_t)(min.x + cell.x * (float)(toColumn - fromColumn)); x++)
				value = std::max(value, image.GetPixel(x, y).r);
		}
		return value;
	}

	// The first line that the terminal shows whole at its top.
	uint64_t GetTopLine(EditorFixture& fixture)
	{
		const TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
		const ImGuiItem& screen = fixture.GetItem("##Screen", TerminalPanel::Title);
		return terminal.GetScreen()->GetFirstLine() + (uint64_t)std::ceil((screen.VisibleMin.y - screen.Min.y) / terminal.GetCellSize().y);
	}

	// The bytes of @p text as the scenario "bytes" reports them.
	std::string ToHex(std::string_view text)
	{
		constexpr char c_Digits[] = "0123456789abcdef";
		std::string hex;
		for (const char character : text)
		{
			hex += c_Digits[(uint8_t)character >> 4];
			hex += c_Digits[(uint8_t)character & 15];
		}
		return hex;
	}

	std::string GetClipboard()
	{
		const char* clipboard = ImGui::GetClipboardText();
		return clipboard ? clipboard : "";
	}

}

TEST_CASE("The terminal is a tab behind the console that starts its program in the project when it first shows", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("environment"), c_EditorSize);
	const Ref<Project> project = CreateTestProject("Editor-Terminal-Start");
	REQUIRE(fixture.GetEditor().OpenProject(project->GetProjectFile()));
	fixture.RunFrames(3);

	// The console shows, and the terminal waits behind it without a program.
	TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
	CHECK(terminal.GetScreen() == nullptr);
	CHECK(fixture.GetItem("##Filter", "Console").VisibleMax.x > fixture.GetItem("##Filter", "Console").VisibleMin.x);

	ShowTerminal(fixture);
	REQUIRE(RunUntilShown(fixture, "exit code 0"));
	const std::string text = GetText(terminal);
	CHECK_THAT(text, ContainsSubstring("directory:" + FileSystem::ToString(project->GetProjectDirectory())));
	CHECK_THAT(text, ContainsSubstring("term:xterm-256color"));
	CHECK_THAT(text, ContainsSubstring("[The program ended with exit code 0. Press Enter to start it again.]"));
	CHECK_FALSE(terminal.IsRunning());
	fixture.Capture("Editor-Terminal-Start");
}

TEST_CASE("What is typed in the terminal goes to its program, which learns the size of the terminal", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("lines"), c_EditorSize);
	ShowTerminal(fixture);
	TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
	REQUIRE(terminal.IsRunning());

	fixture.Type("size");
	fixture.PressKey(Key::Enter);
	const TerminalScreen& screen = *terminal.GetScreen();
	REQUIRE(RunUntilShown(fixture, "reported " + std::to_string(screen.GetColumns()) + "x" + std::to_string(screen.GetRows())));

	// The terminal has as many cells as the window has room for. The part of the window that
	// shows lines also shows some of the padding around the text, up to 4 pixels.
	const ImGuiItem& lines = fixture.GetItem("##Screen", TerminalPanel::Title);
	const float width = lines.VisibleMax.x - lines.VisibleMin.x;
	const float height = lines.VisibleMax.y - lines.VisibleMin.y;
	const ImVec2 cell = terminal.GetCellSize();
	CHECK((float)screen.GetColumns() * cell.x <= width);
	CHECK((float)(screen.GetColumns() + 1) * cell.x + 4.0f > width);
	CHECK((float)screen.GetRows() * cell.y <= height);
	CHECK((float)(screen.GetRows() + 1) * cell.y + 4.0f > height);
	CHECK(screen.GetColumns() > 40);
	CHECK(screen.GetRows() > 10);
	CHECK(FindLine(terminal, "size").has_value());
}

TEST_CASE("Keys in the terminal reach its program as terminals send them, and the shortcuts of the editor do not act", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("bytes"), c_EditorSize);
	const Ref<Project> project = CreateTestProject("Editor-Terminal-Keys");
	REQUIRE(fixture.GetEditor().OpenProject(project->GetProjectFile()));
	ShowTerminal(fixture);
	REQUIRE(RunUntilShown(fixture, "bytes ready"));

	const auto checkKey = [&](KeyCode key, KeyModifiers modifiers, std::string_view bytes)
	{
		INFO("Bytes " << ToHex(bytes));
		fixture.PressKey(key, modifiers);
		CHECK(RunUntil(fixture, [&] { return FindLine(fixture.GetEditor().GetTerminal(), "bytes " + ToHex(bytes)).has_value(); }));
	};
	checkKey(Key::Up, KeyModifiers::None, "\x1b[A");
	checkKey(Key::A, KeyModifiers::Control, "\x01");
	checkKey(Key::X, KeyModifiers::Alt, "\x1bx");
	checkKey(Key::Enter, KeyModifiers::None, "\r");
	checkKey(Key::Tab, KeyModifiers::None, "\t");
	checkKey(Key::Backspace, KeyModifiers::None, "\x7f");
	checkKey(Key::F5, KeyModifiers::None, "\x1b[15~");
	// Keys with Shift, Control and Alt are what shells read.
	checkKey(Key::Enter, KeyModifiers::Shift, "\r");
	checkKey(Key::Backspace, KeyModifiers::Shift, "\x7f");
	checkKey(Key::Backspace, KeyModifiers::Control, "\x08");
	checkKey(Key::LeftBracket, KeyModifiers::Control, "\x1b");
	checkKey(Key::Minus, KeyModifiers::Control, "\x1f");
	checkKey(Key::F, KeyModifiers::Alt | KeyModifiers::Shift, "\x1b" "F");
	checkKey(Key::Up, KeyModifiers::Shift, "\x1b[1;2A");
	// Ctrl+C without a selection interrupts, as in other terminals.
	checkKey(Key::C, KeyModifiers::Control, "\x03");
	// The shortcuts of the editor are keys of the program.
	checkKey(Key::P, KeyModifiers::Control, "\x10");
	checkKey(Key::N, KeyModifiers::Control, "\x0e");
	CHECK(fixture.GetEditor().GetGame() == nullptr);
	CHECK(fixture.FindEntity("Main Camera").IsValid());

	fixture.Type("é");
	CHECK(RunUntil(fixture, [&] { return FindLine(fixture.GetEditor().GetTerminal(), "bytes " + ToHex("é")).has_value(); }));
}

TEST_CASE("Text selected in the terminal is copied, and what is pasted goes to its program", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("count"), c_EditorSize);
	ShowTerminal(fixture);
	TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
	REQUIRE(RunUntilCounted(fixture));
	const std::optional<uint64_t> line = FindLine(terminal, "line 300");
	REQUIRE(line);

	// Without a selection, Ctrl+Shift+C copies nothing.
	ImGui::SetClipboardText("kept");
	fixture.PressKey(Key::C, KeyModifiers::Command | KeyModifiers::Shift);
	CHECK(GetClipboard() == "kept");

	// A drag selects, and Ctrl+C copies and lets go of the selection.
	fixture.Drag(GetCellEdge(fixture, { *line, 0 }), GetCellEdge(fixture, { *line, 8 }));
	CHECK(terminal.GetSelectedText() == "line 300");
	fixture.PressKey(Key::C, KeyModifiers::Command);
	CHECK(GetClipboard() == "line 300");
	CHECK(terminal.GetSelectedText().empty());

	// A double click selects a word, which Ctrl+Shift+C copies.
	fixture.WaitPastDoubleClickTime();
	fixture.DoubleClick(GetCellCenter(fixture, { *line, 6 }));
	CHECK(terminal.GetSelectedText() == "300");
	fixture.PressKey(Key::C, KeyModifiers::Command | KeyModifiers::Shift);
	CHECK(GetClipboard() == "300");

	// A selection over several lines has them on lines of their own.
	fixture.WaitPastDoubleClickTime();
	fixture.Drag(GetCellEdge(fixture, { *line - 1, 5 }), GetCellEdge(fixture, { *line, 8 }));
	CHECK(terminal.GetSelectedText() == "299\nline 300");

	// What is pasted is typed: lines end as Enter ends them. Ctrl+Shift+V pastes everywhere.
	const auto countAnswers = [&terminal]()
	{
		const std::string text = GetText(terminal);
		size_t count = 0;
		for (size_t at = text.find("reported "); at != std::string::npos; at = text.find("reported ", at + 1))
			count++;
		return count;
	};
	ImGui::SetClipboardText("size\n");
	fixture.PressKey(Key::V, KeyModifiers::Command | KeyModifiers::Shift);
	CHECK(RunUntil(fixture, [&] { return countAnswers() == 1; }));

	// Ctrl+V pastes as well where the terminals of the system have it so, on Windows and macOS.
	// Elsewhere it goes to the program, for which it quotes the next character typed.
	fixture.PressKey(Key::V, KeyModifiers::Command);
#if defined(ST_PLATFORM_WINDOWS) || defined(ST_PLATFORM_MACOS)
	CHECK(RunUntil(fixture, [&] { return countAnswers() == 2; }));
#else
	fixture.PressKey(Key::Escape);
	fixture.PressKey(Key::Enter);
	CHECK(RunUntilShown(fixture, "^["));
	CHECK(countAnswers() == 1);
#endif
	fixture.Capture("Editor-Terminal-Selection");
}

TEST_CASE("The wheel goes through the lines of the terminal that scrolled off, and the terminal follows its output at its end", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("count"), c_EditorSize);
	ShowTerminal(fixture);
	TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
	REQUIRE(RunUntilCounted(fixture));
	fixture.RunFrames(2);

	// At first the terminal shows its screen, the last lines.
	const TerminalScreen& screen = *terminal.GetScreen();
	CHECK(GetTopLine(fixture) == screen.GetFirstRowLine());

	const ImGuiItem& lines = fixture.GetItem("##Screen", TerminalPanel::Title);
	fixture.MoveMouse((lines.VisibleMin + lines.VisibleMax) * 0.5f);
	fixture.Scroll(2.0f);
	fixture.RunFrames();
	const uint64_t scrolled = GetTopLine(fixture);
	CHECK(scrolled == screen.GetFirstRowLine() - 6);

	// What the program writes meanwhile leaves the lines where they are.
	REQUIRE(terminal.GetProgram()->Write("size\r"));
	REQUIRE(RunUntilLineEnded(fixture, "reported " + std::to_string(screen.GetColumns()) + "x" + std::to_string(screen.GetRows())));
	CHECK(GetTopLine(fixture) == scrolled);

	// Typing goes back to the end.
	fixture.Type("s");
	fixture.RunFrames();
	CHECK(GetTopLine(fixture) == screen.GetFirstRowLine());

	// So does the wheel, and at the end the terminal follows the output again.
	fixture.Scroll(2.0f);
	fixture.RunFrames();
	CHECK(GetTopLine(fixture) == screen.GetFirstRowLine() - 6);
	fixture.Scroll(-10.0f);
	fixture.RunFrames();
	CHECK(GetTopLine(fixture) == screen.GetFirstRowLine());
	// Every answer has come once the program has written all of them, and nothing comes after.
	// The line break after the last one can come after its text, and move the lines once more.
	const std::string answer = "reported " + std::to_string(screen.GetColumns()) + "x" + std::to_string(screen.GetRows());
	const auto countAnswers = [&terminal]
	{
		const std::string text = GetText(terminal);
		size_t count = 0;
		for (size_t at = text.find("reported "); at != std::string::npos; at = text.find("reported ", at + 1))
			count++;
		return count;
	};
	const size_t answersBefore = countAnswers();
	for (int i = 0; i < 20; i++)
		REQUIRE(terminal.GetProgram()->Write("\rsize\r"));
	REQUIRE(RunUntil(fixture, [&]
	{
		const std::optional<uint64_t> last = FindLine(terminal, answer);
		const TerminalPosition cursor = screen.GetCursor();
		return countAnswers() >= answersBefore + 20 && last && cursor.Line > *last && cursor.Column == 0;
	}));
	fixture.RunFrames(2);
	CHECK(GetTopLine(fixture) == screen.GetFirstRowLine());
}

TEST_CASE("Programs in the terminal that ask for the mouse get it, unless Shift is held", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("mouse"), c_EditorSize);
	ShowTerminal(fixture);
	TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
	REQUIRE(RunUntilShown(fixture, "bytes ready"));
	REQUIRE(RunUntil(fixture, [&] { return terminal.GetScreen()->GetMouseMode() == TerminalMouseMode::Drag; }));

	// A click on the fourth row and the sixth column, which SGR counts from 1.
	const TerminalScreen& screen = *terminal.GetScreen();
	fixture.Click(GetCellCenter(fixture, { screen.GetFirstRowLine() + 3, 5 }));
	CHECK(RunUntilShown(fixture, ToHex("\x1b[<0;6;4M")));
	CHECK(RunUntilShown(fixture, ToHex("\x1b[<0;6;4m")));
	CHECK(terminal.GetSelectedText().empty());

	// With Shift, the mouse selects.
	const std::optional<uint64_t> ready = FindLine(terminal, "bytes ready");
	REQUIRE(ready);
	fixture.Drag(GetCellEdge(fixture, { *ready, 0 }), GetCellEdge(fixture, { *ready, 5 }), Mouse::ButtonLeft, 4, KeyModifiers::Shift);
	CHECK(terminal.GetSelectedText() == "bytes");
}

TEST_CASE("Programs in the terminal that end say so, and Enter starts them again", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("lines"), c_EditorSize);
	ShowTerminal(fixture);
	TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
	REQUIRE(terminal.IsRunning());

	fixture.Type("exit 3");
	fixture.PressKey(Key::Enter);
	REQUIRE(RunUntilShown(fixture, "[The program ended with exit code 3. Press Enter to start it again.]"));
	CHECK_FALSE(terminal.IsRunning());

	// Keys other than Enter do nothing meanwhile.
	const std::string ended = GetText(terminal);
	fixture.Type("x");
	fixture.PressKey(Key::Up);
	fixture.RunFrames();
	CHECK_FALSE(terminal.IsRunning());
	CHECK(GetText(terminal) == ended);

	fixture.PressKey(Key::Enter);
	REQUIRE(terminal.IsRunning());
	fixture.Type("size");
	fixture.PressKey(Key::Enter);
	CHECK(RunUntilShown(fixture, "reported "));
	// What the program showed before stays.
	CHECK_THAT(GetText(terminal), ContainsSubstring("exit 3"));
}

TEST_CASE("The menu of the terminal selects, copies, clears and restarts", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("count"), c_EditorSize);
	ShowTerminal(fixture);
	TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
	REQUIRE(RunUntilCounted(fixture));

	const auto openMenu = [&]
	{
		const ImGuiItem& lines = fixture.GetItem("##Screen", TerminalPanel::Title);
		fixture.Click((lines.VisibleMin + lines.VisibleMax) * 0.5f, Mouse::ButtonRight);
		fixture.RunFrames();
	};

	openMenu();
	fixture.ClickItem("Select All");
	openMenu();
	fixture.ClickItem("Copy");
	const std::string copied = GetClipboard();
	CHECK_THAT(copied, StartsWith("line 1\nline 2\nline 3\n"));
	CHECK_THAT(copied, ContainsSubstring("line 299\nline 300"));

	openMenu();
	fixture.ClickItem("Clear");
	// The window scrolls to the lines that are left in the frame after the next.
	fixture.RunFrames(2);
	CHECK(GetText(terminal).find_first_not_of('\n') == std::string::npos);
	CHECK(terminal.GetSelectedText().empty());

	openMenu();
	fixture.ClickItem("Restart");
	CHECK(RunUntilCounted(fixture));
	CHECK(terminal.IsRunning());
}

TEST_CASE("Programs in the terminal start on a terminal as new as the first, whatever the last one changed", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("fullscreen"), c_EditorSize);
	ShowTerminal(fixture);
	TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
	REQUIRE(RunUntilShown(fixture, "bytes ready"));
	const TerminalScreen& screen = *terminal.GetScreen();
	// The console of Windows keeps the screen of full-screen programs and the cursor itself,
	// and passes on what it shows there and the mouse; terminals of POSIX systems pass on all
	// of it.
	REQUIRE(RunUntil(fixture, [&] { return screen.GetMouseMode() == TerminalMouseMode::Drag; }));

	// The new program, the same one here, has not written anything yet.
	REQUIRE(terminal.Start());
	CHECK(screen.GetMouseMode() == TerminalMouseMode::None);
	CHECK_FALSE(screen.IsAlternateScreen());
	CHECK(screen.IsCursorVisible());
	// It changes the terminal as the first one did.
	CHECK(RunUntil(fixture, [&] { return screen.GetMouseMode() == TerminalMouseMode::Drag; }));
}

TEST_CASE("Programs in the terminal hear when it gets and loses the focus", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("focus"), c_EditorSize);
	ShowTerminal(fixture);
	TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
	REQUIRE(RunUntilShown(fixture, "bytes ready"));
	CHECK(terminal.HasFocus());

	// Going to the console hides the terminal, which loses the focus.
	fixture.ClickItem("Console");
	fixture.RunFrames(2);
	CHECK_FALSE(terminal.HasFocus());
	CHECK(RunUntilShown(fixture, "bytes " + ToHex("\x1b[O")));
	fixture.ClickItem(TerminalPanel::Title);
	CHECK(RunUntilShown(fixture, "bytes " + ToHex("\x1b[I")));
}

TEST_CASE("The terminal follows its output after a turn of the wheel with nothing to scroll to", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("lines"), c_EditorSize);
	ShowTerminal(fixture);
	TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
	REQUIRE(terminal.IsRunning());
	const ImGuiItem& lines = fixture.GetItem("##Screen", TerminalPanel::Title);
	fixture.MoveMouse((lines.VisibleMin + lines.VisibleMax) * 0.5f);
	fixture.Scroll(2.0f);

	// Every line typed comes back twice: as the echo of the terminal and as the answer.
	const TerminalScreen& screen = *terminal.GetScreen();
	const uint64_t start = screen.GetCursor().Line;
	for (int i = 0; i < 40; i++)
		REQUIRE(terminal.GetProgram()->Write("size\r"));
	REQUIRE(RunUntil(fixture, [&] { return screen.GetCursor().Line >= start + 80; }));
	fixture.RunFrames(2);
	CHECK(GetTopLine(fixture) == screen.GetFirstRowLine());

	// After Clear too, which leaves no lines to scroll to.
	fixture.Scroll(2.0f);
	fixture.RunFrames();
	CHECK(GetTopLine(fixture) < screen.GetFirstRowLine());
	terminal.Clear();
	const uint64_t cleared = screen.GetCursor().Line;
	for (int i = 0; i < 40; i++)
		REQUIRE(terminal.GetProgram()->Write("size\r"));
	REQUIRE(RunUntil(fixture, [&] { return screen.GetCursor().Line >= cleared + 80; }));
	fixture.RunFrames(2);
	CHECK(GetTopLine(fixture) == screen.GetFirstRowLine());
}

TEST_CASE("Shift with the keys of pages goes through the lines of the terminal that scrolled off", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("count"), c_EditorSize);
	ShowTerminal(fixture);
	TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
	REQUIRE(RunUntilCounted(fixture));
	const TerminalScreen& screen = *terminal.GetScreen();
	const uint64_t end = screen.GetFirstRowLine();

	fixture.PressKey(Key::PageUp, KeyModifiers::Shift);
	fixture.RunFrames();
	CHECK(GetTopLine(fixture) == end - screen.GetRows());
	fixture.PressKey(Key::PageUp, KeyModifiers::Shift);
	fixture.RunFrames();
	CHECK(GetTopLine(fixture) == end - 2 * screen.GetRows());
	fixture.PressKey(Key::PageDown, KeyModifiers::Shift);
	fixture.PressKey(Key::PageDown, KeyModifiers::Shift);
	fixture.RunFrames();
	CHECK(GetTopLine(fixture) == end);
	// The program heard none of it: it would have echoed the keys.
	const std::string shown = GetText(terminal);
	std::this_thread::sleep_for(std::chrono::milliseconds(200));
	fixture.RunFrames(3);
	CHECK(GetText(terminal) == shown);
}

TEST_CASE("The terminal comes to the front when the menu View shows it again", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("lines"), c_EditorSize);
	ShowTerminal(fixture);
	const auto chooseTerminal = [&]
	{
		fixture.ClickItem("View", "##MainMenuBar");
		fixture.ClickItem(TerminalPanel::Title, "View");
		fixture.RunFrames(2);
	};
	chooseTerminal();
	CHECK(fixture.FindItem("##Screen", TerminalPanel::Title) == nullptr);
	chooseTerminal();
	const ImGuiItem& lines = fixture.GetItem("##Screen", TerminalPanel::Title);
	CHECK(lines.VisibleMax.y > lines.VisibleMin.y);
	CHECK(fixture.GetEditor().GetTerminal().HasFocus());
}

TEST_CASE("The terminal takes on a flood of output a part a frame and shows all of it", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("flood"), c_EditorSize);
	ShowTerminal(fixture);
	REQUIRE(RunUntilShown(fixture, "flood-end"));
	CHECK(fixture.GetEditor().GetTerminal().GetScreen()->GetLineCount() > TerminalScreen::DefaultScrollback);
}

TEST_CASE("Programs that cannot be started in the terminal say so in it", "[editor][terminal]")
{
	EditorSpecification specification;
	specification.TerminalCommand = { "strata-program-that-is-not-there" };
	EditorFixture fixture(specification, c_EditorSize);
	fixture.ExpectErrors(1);
	ShowTerminal(fixture);
	TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
	CHECK_FALSE(terminal.IsRunning());
	CHECK_THAT(GetText(terminal), ContainsSubstring("[The program could not be started: the console says why. Press Enter to try again.]"));

	fixture.ExpectErrors(1);
	fixture.PressKey(Key::Enter);
	CHECK_FALSE(terminal.IsRunning());
}

TEST_CASE("The terminal draws text in a font that has the symbols that programs draw", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("count"), c_EditorSize);
	ShowTerminal(fixture);
	TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
	REQUIRE(RunUntilCounted(fixture));
	fixture.RunFrames(2);

	ImFont* font = nullptr;
	for (ImFont* candidate : ImGui::GetIO().Fonts->Fonts)
	{
		if (std::string_view(candidate->GetDebugName()) == "Strata Terminal")
			font = candidate;
	}
	REQUIRE(font);
	// Boxes, blocks, marks and the symbols of command lines that draw lists and progress.
	for (const char32_t character : U"─│┌┐└┘├┤╭╮╯╰═║█▌▐▀▄░▒▓✓✔✗✘✻✶✳⏺⏵⏸●○◆◇▶►★•…→←↑↓⚠❯")
	{
		if (character == 0)
			continue;
		INFO("U+" << std::hex << (uint32_t)character);
		CHECK(font->IsGlyphInFont((ImWchar)character));
	}

	// The text of a line is drawn in its cells, and the cells after it are left empty.
	const std::optional<uint64_t> line = FindLine(terminal, "line 300");
	REQUIRE(line);
	const Image image = fixture.Capture("Editor-Terminal-Font");
	CHECK(GetBrightest(fixture, image, *line, 0, 8) > 0x80);
	CHECK(GetBrightest(fixture, image, *line, 10, 20) == TerminalScreen::GetDefaultBackground().r);
}

TEST_CASE("The terminal draws characters in their cells at sizes where they are no whole number of pixels wide", "[editor][terminal]")
{
	EditorFixture fixture(Scenario("lines"), c_EditorSize);
	// A size of the font at which characters advance by a part of a pixel, as many content
	// scales of screens give.
	ImGui::GetStyle().FontScaleMain = 1.3f;
	ShowTerminal(fixture);
	TerminalPanel& terminal = fixture.GetEditor().GetTerminal();
	REQUIRE(terminal.IsRunning());
	const ImVec2 cell = terminal.GetCellSize();
	CHECK(cell.x != std::floor(cell.x));

	// The program shows what is typed, and the cursor after it.
	constexpr uint32_t c_Count = 60;
	fixture.Type(std::string(c_Count, 'M'));
	REQUIRE(RunUntilShown(fixture, std::string(c_Count, 'M')));
	const std::optional<uint64_t> line = FindLine(terminal, std::string(c_Count, 'M'));
	REQUIRE(line);
	REQUIRE(terminal.GetScreen()->GetCursor().Column == c_Count);

	// Every character is in its cell: the last one right before the cursor, and nothing after
	// the cursor. Text that fell behind the cells would leave the last cell empty.
	const Image image = fixture.Capture("Editor-Terminal-Fractional-Cells");
	const uint8_t background = TerminalScreen::GetDefaultBackground().r;
	CHECK(GetBrightest(fixture, image, *line, 0, 1) > 0x80);
	CHECK(GetBrightest(fixture, image, *line, c_Count - 1, c_Count) > 0x80);
	CHECK(GetBrightest(fixture, image, *line, c_Count + 1, c_Count + 10) == background);
}

TEST_CASE("The editor starts Claude Code in a window of its own, connected to it", "[editor][terminal][automation]")
{
	const Ref<Project> project = CreateTestProject("Terminal-Claude-Code");
	EditorSpecification specification;
	specification.ProjectFile = project->GetProjectFile();
	specification.AgentDirectory = project->GetProjectDirectory() / FileSystem::ToPath("Agents ✓");
	specification.BridgeExecutable = GetEditorExecutable();
	// A program that shows the arguments it was given, and ends.
	specification.ClaudeCodeCommand = { FileSystem::ToString(FileSystem::GetExecutablePath()), "--arguments" };

	// Configurations of editors that crashed are deleted, and only those.
	REQUIRE(FileSystem::CreateDirectories(specification.AgentDirectory));
	const ProcessResult ended = RunProcess(GetPythonExecutable(), { "-I", "-c", "import os; print(os.getpid())" });
	REQUIRE(ended.ExitCode == 0);
	const std::string self = std::to_string(PlatformUtils::GetProcessID());
	const std::filesystem::path stale = specification.AgentDirectory / FileSystem::ToPath("Mcp-" + std::to_string(std::stoul(ended.Output)) + "-1234.json");
	const std::vector<std::filesystem::path> kept = {
		specification.AgentDirectory / FileSystem::ToPath("Mcp-" + self + "-5.json"),
		specification.AgentDirectory / "Mcp-editor-5.json",
		specification.AgentDirectory / "Notes.txt",
	};
	for (const std::filesystem::path& file : kept)
		REQUIRE(FileSystem::WriteFileText(file, "{}"));
	REQUIRE(FileSystem::WriteFileText(stale, "{}"));

	std::filesystem::path configurationFile;
	{
		EditorFixture fixture(specification, c_EditorSize);
		EditorLayer& editor = fixture.GetEditor();
		CHECK_FALSE(FileSystem::Exists(stale));
		for (const std::filesystem::path& file : kept)
			CHECK(FileSystem::IsFile(file));

		TerminalPanel& claudeCode = editor.GetClaudeCode();
		CHECK(claudeCode.GetTitle() == EditorLayer::ClaudeCodeTitle);
		CHECK_FALSE(claudeCode.HasStarted());
		CHECK(editor.CanStartClaudeCode());
		CHECK(editor.GetAgentConfigurationFile().empty());

		REQUIRE(editor.StartClaudeCode());
		CHECK(claudeCode.HasStarted());
		const AgentEndpoint& endpoint = editor.GetAgentEndpoint();
		REQUIRE(endpoint.IsOpen());
		const std::string port = std::to_string(endpoint.GetPort());
		const std::string name = "Mcp-" + self + "-" + port + ".json";
		configurationFile = editor.GetAgentConfigurationFile();
		CHECK(configurationFile == specification.AgentDirectory / FileSystem::ToPath(name));

		// Claude Code starts the bridge with the token of the endpoint.
		const std::optional<std::string> text = FileSystem::ReadFileText(configurationFile);
		REQUIRE(text);
		const Json configuration = ParseJson(*text);
		REQUIRE(configuration["mcpServers"].size() == 1);
		const Json& server = configuration["mcpServers"]["strata"];
		CHECK(server["type"] == "stdio");
		CHECK(server["command"] == FileSystem::ToString(GetEditorExecutable()));
		CHECK(server["args"] == Json::array({ "--connect", port }));
		CHECK(server["env"].size() == 1);
		CHECK(server["env"][AgentEndpoint::TokenVariable] == endpoint.GetToken());
#ifndef ST_PLATFORM_WINDOWS
		// Other users cannot read the token.
		CHECK(std::filesystem::status(specification.AgentDirectory).permissions() == std::filesystem::perms::owner_all);
#endif

		// The program has the configuration as its arguments, as they are, and its window
		// comes to the front with the keys.
		REQUIRE(RunUntil(fixture, [&] { return GetText(claudeCode).find("[The program ended") != std::string::npos; }));
		const std::string shown = GetText(claudeCode);
		CHECK_THAT(shown, ContainsSubstring("<--arguments>\n<--mcp-config>\n<"));
		CHECK_THAT(shown, ContainsSubstring(name + ">\n"));
		CHECK_THAT(shown, !ContainsSubstring("<--continue>"));
		fixture.RunFrames(2);
		CHECK(claudeCode.HasFocus());
		const ImGuiItem* lines = fixture.FindItem("##Screen", EditorLayer::ClaudeCodeTitle);
		REQUIRE(lines);
		CHECK(lines->VisibleMax.y > lines->VisibleMin.y);

		// Claude Code that has ended starts again, and goes on with its last conversation when
		// asked to, with the endpoint and the token it had.
		const std::string token = endpoint.GetToken();
		CHECK(editor.CanStartClaudeCode());
		REQUIRE(editor.StartClaudeCode(true));
		REQUIRE(RunUntil(fixture, [&] { return GetText(claudeCode).find("<--continue>") != std::string::npos; }));
		CHECK(std::to_string(endpoint.GetPort()) == port);
		CHECK(endpoint.GetToken() == token);
		CHECK(editor.GetAgentConfigurationFile() == configurationFile);

		// Nor does it start while another agent is connected.
		const Scope<LocalChannel> agent = LocalChannel::Connect(endpoint.GetPort());
		REQUIRE(agent);
		REQUIRE(agent->Send(endpoint.GetToken()));
		std::optional<std::string> answer;
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
		while (!answer && !agent->IsClosed() && std::chrono::steady_clock::now() < deadline)
		{
			editor.ServeAgents();
			answer = agent->Receive(std::chrono::milliseconds(5));
		}
		REQUIRE(answer == AgentEndpoint::Accepted);
		CHECK_FALSE(editor.CanStartClaudeCode());
		fixture.ExpectErrors(1);
		CHECK_FALSE(editor.StartClaudeCode());
	}

	// The token of an editor that has closed lets nobody in.
	CHECK_FALSE(FileSystem::Exists(configurationFile));
}

TEST_CASE("The menus of the terminals start Claude Code where the editor can", "[editor][terminal][automation]")
{
	const Ref<Project> project = CreateTestProject("Terminal-Claude-Code-Menu");
	EditorSpecification specification = Scenario("lines");
	specification.ProjectFile = project->GetProjectFile();
	// A program that runs until it is ended.
	specification.ClaudeCodeCommand = { FileSystem::ToString(FileSystem::GetExecutablePath()), "--terminal", "lines" };
	const auto openMenu = [](EditorFixture& fixture, const char* window)
	{
		if (std::string_view(window) == TerminalPanel::Title)
			ShowTerminal(fixture);
		const ImGuiItem& lines = fixture.GetItem("##Screen", window);
		fixture.Click((lines.VisibleMin + lines.VisibleMax) * 0.5f, Mouse::ButtonRight);
		fixture.RunFrames();
	};
	const auto isDisabled = [](EditorFixture& fixture, const char* item)
	{
		return (fixture.GetItem(item).ItemFlags & ImGuiItemFlags_Disabled) != 0;
	};

	SECTION("with a directory for its configuration")
	{
		specification.AgentDirectory = project->GetProjectDirectory() / "Agents";
		specification.BridgeExecutable = GetEditorExecutable();
		EditorFixture fixture(specification, c_EditorSize);
		openMenu(fixture, TerminalPanel::Title);
		CHECK_FALSE(isDisabled(fixture, "Continue Claude Code"));
		fixture.ClickItem("Start Claude Code");
		fixture.RunFrames(2);
		EditorLayer& editor = fixture.GetEditor();
		CHECK(editor.GetAgentEndpoint().IsOpen());
		CHECK(FileSystem::IsFile(editor.GetAgentConfigurationFile()));
		CHECK(editor.GetClaudeCode().IsRunning());
		CHECK(editor.GetClaudeCode().HasFocus());

		// While it runs, it is not started again, from either window.
		CHECK_FALSE(editor.CanStartClaudeCode());
		openMenu(fixture, EditorLayer::ClaudeCodeTitle);
		CHECK(isDisabled(fixture, "Start Claude Code"));
		CHECK(isDisabled(fixture, "Continue Claude Code"));
		fixture.PressKey(Key::Escape);
		fixture.RunFrames();
		openMenu(fixture, TerminalPanel::Title);
		CHECK(isDisabled(fixture, "Start Claude Code"));
		fixture.ExpectErrors(1);
		CHECK_FALSE(editor.StartClaudeCode());
	}

	SECTION("not without one")
	{
		EditorFixture fixture(specification, c_EditorSize);
		openMenu(fixture, TerminalPanel::Title);
		CHECK(isDisabled(fixture, "Start Claude Code"));
		CHECK(isDisabled(fixture, "Continue Claude Code"));

		// Nor when it is asked otherwise.
		fixture.ExpectErrors(1);
		CHECK_FALSE(fixture.GetEditor().CanStartClaudeCode());
		CHECK_FALSE(fixture.GetEditor().StartClaudeCode());
		CHECK_FALSE(fixture.GetEditor().GetAgentEndpoint().IsOpen());
		CHECK(fixture.GetEditor().GetAgentConfigurationFile().empty());
		CHECK_FALSE(fixture.GetEditor().GetClaudeCode().HasStarted());
	}
}
