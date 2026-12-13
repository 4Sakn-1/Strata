#pragma once

#include <Strata/Core/Log.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	/// The window of the editor that shows the messages of the log (see Log::GetHistory),
	/// those of the engine and those of the game and its scripts alike, oldest first. The
	/// user picks the levels that are shown and filters the messages by text; the menu of a
	/// message, under the right mouse button, copies it. Clearing hides the messages logged so far from the
	/// panel and leaves the history of the log as it is.
	class ConsolePanel
	{
	public:
		/// The title of the window.
		static constexpr const char* Title = "Console";

		/// Draws the window while @p open is true; its close button sets it to false.
		void OnImGuiRender(bool& open);

		/// Hides the messages logged so far.
		void Clear();
		/// Whether messages of @p level are shown. Critical messages go with errors.
		bool IsLevelShown(LogLevel level) const;
		/// Shows or hides the messages of @p level. Critical messages go with errors.
		void SetLevelShown(LogLevel level, bool shown);
		/// Shows only the messages that contain @p filter, without regard to the case of ASCII
		/// letters. The empty filter shows every message.
		void SetFilter(std::string_view filter);

		/// The messages that the panel shows: logged since it was last cleared, as far as the
		/// history of the log reaches, of the levels it shows and with the text of the filter.
		std::vector<LogMessage> GetShownMessages();
	private:
		// Takes on the messages logged since the last call.
		void Update();
		void DrawToolbar();
		void DrawMessages();
	private:
		std::vector<LogMessage> m_History;
		// How many messages were logged, in all, when the history was copied and when the
		// panel was cleared.
		uint64_t m_Logged = 0;
		uint64_t m_ClearedAt = 0;
		// Whether trace, info, warning and error messages are shown.
		std::array<bool, 4> m_Levels = { true, true, true, true };
		std::string m_Filter;
		// The text of the message whose menu is open.
		std::string m_MenuMessage;
		// Where the messages that are shown are in m_History.
		std::vector<size_t> m_Shown;
		bool m_ShownStale = true;
		bool m_ScrollToEnd = false;
	};

}
