#pragma once

#include <cstdint>

namespace Strata {

	class EditorAutomation;

	/// The tools that see and use the user interface of the editor as the user does:
	/// capture_editor, list_ui_items, click_ui_item and send_ui_input. They reach what no other
	/// tool does, and show what the user would see.
	class InterfaceTools
	{
	public:
		/// How long the frames are that the tools run for their input, in seconds: hands go
		/// no faster than a frame of 60 a second.
		static constexpr float FrameTime = 1.0f / 60.0f;
		/// The most items that list_ui_items lists at once.
		static constexpr uint32_t MaxListedItems = 500;
		/// The most actions of a call of send_ui_input.
		static constexpr uint32_t MaxActions = 200;
		/// The most frames that click_ui_item and send_ui_input run after their input while the
		/// user interface still moves, as their descriptions say.
		static constexpr uint32_t MaxSettleFrames = 10;
		/// How far from the corner of the editor send_ui_input moves the mouse at most, in
		/// pixels, either way: past the largest windows, and within what ImGui counts in.
		static constexpr float MaxPosition = 100000.0f;
		/// How far send_ui_input turns the wheels of the mouse at most in one action, in
		/// notches, either way.
		static constexpr float MaxScroll = 1000.0f;

		/// Offers the tools through @p automation.
		static void Add(EditorAutomation& automation);
	};

}
