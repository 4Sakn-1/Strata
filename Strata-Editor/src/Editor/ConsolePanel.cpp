#include "Editor/ConsolePanel.h"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cstdint>
#include <ctime>

namespace Strata {

	namespace {

		// The place of a level among the switches of the panel: critical messages are errors.
		size_t GetSwitch(LogLevel level)
		{
			return std::min((size_t)level, (size_t)LogLevel::Error);
		}

		bool ContainsIgnoringCase(std::string_view text, std::string_view filter)
		{
			return std::search(text.begin(), text.end(), filter.begin(), filter.end(), [](char a, char b)
			{
				return std::tolower((unsigned char)a) == std::tolower((unsigned char)b);
			}) != text.end();
		}

		// The time of day, where the computer is, as hours, minutes and seconds.
		std::string FormatTime(std::chrono::system_clock::time_point time)
		{
			const std::time_t seconds = std::chrono::system_clock::to_time_t(time);
			std::tm local{};
#ifdef _WIN32
			localtime_s(&local, &seconds);
#else
			localtime_r(&seconds, &local);
#endif
			char text[16] = {};
			std::strftime(text, sizeof(text), "%H:%M:%S", &local);
			return text;
		}

		const char* GetLevelName(LogLevel level)
		{
			switch (level)
			{
				case LogLevel::Trace:    return "Trace";
				case LogLevel::Info:     return "Info";
				case LogLevel::Warn:     return "Warning";
				case LogLevel::Error:    return "Error";
				case LogLevel::Critical: return "Critical";
			}
			return "";
		}

		ImVec4 GetLevelColor(LogLevel level)
		{
			switch (level)
			{
				case LogLevel::Trace:    return ImVec4(0.6f, 0.6f, 0.6f, 1.0f);
				case LogLevel::Info:     return ImVec4(0.85f, 0.85f, 0.85f, 1.0f);
				case LogLevel::Warn:     return ImVec4(0.95f, 0.75f, 0.3f, 1.0f);
				case LogLevel::Error:    return ImVec4(0.95f, 0.4f, 0.35f, 1.0f);
				case LogLevel::Critical: return ImVec4(1.0f, 0.25f, 0.25f, 1.0f);
			}
			return ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
		}

	}

	void ConsolePanel::OnImGuiRender(bool& open)
	{
		if (!open)
			return;

		Update();
		if (!ImGui::Begin(Title, &open))
		{
			ImGui::End();
			return;
		}

		DrawToolbar();
		ImGui::Separator();
		DrawMessages();
		ImGui::End();
	}

	void ConsolePanel::Clear()
	{
		Update();
		m_ClearedAt = m_Logged;
		m_ShownStale = true;
	}

	bool ConsolePanel::IsLevelShown(LogLevel level) const
	{
		return m_Levels[GetSwitch(level)];
	}

	void ConsolePanel::SetLevelShown(LogLevel level, bool shown)
	{
		m_Levels[GetSwitch(level)] = shown;
		m_ShownStale = true;
	}

	void ConsolePanel::SetFilter(std::string_view filter)
	{
		m_Filter = filter;
		m_ShownStale = true;
	}

	std::vector<LogMessage> ConsolePanel::GetShownMessages()
	{
		Update();
		std::vector<LogMessage> messages;
		messages.reserve(m_Shown.size());
		for (const size_t index : m_Shown)
			messages.push_back(m_History[index]);
		return messages;
	}

	void ConsolePanel::Update()
	{
		const uint64_t logged = Log::GetMessageCount();
		if (logged != m_Logged)
		{
			m_History = Log::GetHistory();
			m_Logged = logged;
			m_ShownStale = true;
			m_ScrollToEnd = true;
		}

		if (!m_ShownStale)
			return;

		// The history holds the newest messages, of which those since the panel was cleared
		// are the last ones.
		const uint64_t sinceClear = m_Logged - std::min(m_ClearedAt, m_Logged);
		const size_t first = m_History.size() - (size_t)std::min<uint64_t>(sinceClear, m_History.size());
		m_Shown.clear();
		for (size_t i = first; i < m_History.size(); i++)
		{
			const LogMessage& message = m_History[i];
			if (IsLevelShown(message.Level) && (m_Filter.empty() || ContainsIgnoringCase(message.Message, m_Filter)))
				m_Shown.push_back(i);
		}
		m_ShownStale = false;
	}

	void ConsolePanel::DrawToolbar()
	{
		// Each item goes on the line of the one before while it fits there.
		const ImGuiStyle& style = ImGui::GetStyle();
		const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
		auto keepOnLine = [&](float width)
		{
			if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= right)
				ImGui::SameLine();
		};

		if (ImGui::Button("Clear"))
			Clear();

		constexpr const char* c_SwitchNames[] = { "Trace", "Info", "Warnings", "Errors" };
		for (size_t i = 0; i < m_Levels.size(); i++)
		{
			keepOnLine(ImGui::GetFrameHeight() + style.ItemInnerSpacing.x + ImGui::CalcTextSize(c_SwitchNames[i]).x);
			if (ImGui::Checkbox(c_SwitchNames[i], &m_Levels[i]))
				m_ShownStale = true;
		}

		constexpr float c_FilterWidth = 160.0f;
		keepOnLine(c_FilterWidth * ImGui::GetFontSize() / 16.0f);
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::InputTextWithHint("##Filter", "Filter", &m_Filter))
			m_ShownStale = true;

		// What the switches and the filter changed shows in this frame.
		Update();
	}

	void ConsolePanel::DrawMessages()
	{
		if (!ImGui::BeginChild("##Messages", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar))
		{
			ImGui::EndChild();
			return;
		}

		// New messages scroll into sight while the end of the list is in sight.
		const bool atEnd = ImGui::GetScrollY() >= ImGui::GetScrollMaxY();

		// Messages of several lines make rows of different heights, so rows out of sight are
		// left out one by one rather than with a list clipper, which takes them all as high
		// as the first.
		const float timeWidth = ImGui::CalcTextSize("00:00:00").x;
		const float levelWidth = ImGui::CalcTextSize("Critical").x;
		const float spacing = ImGui::GetStyle().ItemSpacing.x;
		const uint64_t firstNumber = m_Logged - m_History.size();
		const LogMessage* openMenu = nullptr;
		for (const size_t index : m_Shown)
		{
			const LogMessage& message = m_History[index];
			const ImVec2 textSize = ImGui::CalcTextSize(message.Message.c_str());
			const ImVec2 rowSize(timeWidth + levelWidth + textSize.x + 2.0f * spacing, std::max(textSize.y, ImGui::GetTextLineHeight()));
			if (!ImGui::IsRectVisible(rowSize))
			{
				ImGui::Dummy(rowSize);
				continue;
			}

			// Rows are named by the number of their message in the log, which stays when older
			// messages leave the history.
			const uint64_t number = firstNumber + index;
			ImGui::PushID((const char*)&number, (const char*)(&number + 1));
			const ImVec2 start = ImGui::GetCursorPos();
			ImGui::Selectable("##Message", false, ImGuiSelectableFlags_AllowOverlap, rowSize);
			if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
				openMenu = &message;

			ImGui::SetCursorPos(start);
			ImGui::TextDisabled("%s", FormatTime(message.Time).c_str());
			ImGui::SameLine(start.x + timeWidth + spacing);
			ImGui::TextColored(GetLevelColor(message.Level), "%s", GetLevelName(message.Level));
			ImGui::SameLine(start.x + timeWidth + levelWidth + 2.0f * spacing);
			ImGui::TextUnformatted(message.Message.c_str());
			ImGui::PopID();
		}

		if (m_ScrollToEnd && atEnd)
			ImGui::SetScrollHereY(1.0f);
		m_ScrollToEnd = false;

		// The menu holds the message it was opened for, which stays when the rows move on or
		// the message leaves the history while it is open.
		if (openMenu)
		{
			m_MenuMessage = openMenu->Message;
			ImGui::OpenPopup("##MessageMenu");
		}
		if (ImGui::BeginPopup("##MessageMenu"))
		{
			if (ImGui::MenuItem("Copy"))
				ImGui::SetClipboardText(m_MenuMessage.c_str());
			ImGui::EndPopup();
		}
		ImGui::EndChild();
	}

}
