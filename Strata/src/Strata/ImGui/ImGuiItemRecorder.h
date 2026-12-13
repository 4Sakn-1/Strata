#pragma once

#include <glm/glm.hpp>
#include <imgui.h>

#include <span>
#include <string>
#include <string_view>
#include <vector>

struct ImGuiWindow;

namespace Strata {

	/// An item of a user interface that ImGui drew in a frame: a button, a field, a window and
	/// so on, as it reports them to test engines.
	struct ImGuiItem
	{
		ImGuiID ID = 0;
		/// The label given to ImGui, which can end in "##" and a part that is not shown. Empty
		/// for items that report none, as items do that their window clips away entirely.
		std::string Label;
		/// The name of the window the item is part of: the one that is no child of another,
		/// such as a window of its own, a popup or a menu.
		std::string Window;
		/// The rectangle the item covers, in pixels of the user interface.
		glm::vec2 Min = { 0.0f, 0.0f };
		glm::vec2 Max = { 0.0f, 0.0f };
		/// The part of the rectangle that its window shows, which is empty when it shows none
		/// of it, as a window that ImGui does not show shows nothing. Other windows can still
		/// cover it.
		glm::vec2 VisibleMin = { 0.0f, 0.0f };
		glm::vec2 VisibleMax = { 0.0f, 0.0f };
		/// ImGuiItemStatusFlags of imgui_internal.h: whether the item is checked, open and so
		/// on, as ImGui reports it, and whether the mouse is within what is shown of it
		/// (ImGuiItemStatusFlags_HoveredRect), which the recorder finds for every item. Of tabs
		/// ImGui reports nothing else.
		int StatusFlags = 0;
		/// ImGuiItemFlags of imgui.h and imgui_internal.h that the item was drawn with: whether
		/// it is disabled (ImGuiItemFlags_Disabled), and whether a popup that has the focus
		/// leaves it alone (ImGuiItemFlags_NoWindowHoverableCheck), as one does the items of
		/// the menu bar it opened from. None for windows.
		int ItemFlags = 0;

		/// The part of the label that is shown: what comes before "##".
		std::string_view GetText() const;
		/// The part of the name of the window that it shows: "File" for the menu that ImGui
		/// names "File###Menu_00".
		std::string_view GetWindowText() const;
		/// Whether its window shows any of the item.
		bool IsVisible() const { return VisibleMax.x > VisibleMin.x && VisibleMax.y > VisibleMin.y; }
		/// The middle of what is shown of the item, where a click reaches it.
		glm::vec2 GetVisibleCenter() const { return (VisibleMin + VisibleMax) * 0.5f; }
	};

	/// Keeps the items that ImGui reports in the frames of a context, through the hooks that
	/// it has for test engines (see ImGuiItemListener). Tests and tools that drive a user
	/// interface find their way with it; ImGuiLayer records when its specification says so.
	class ImGuiItemRecorder : public ImGuiItemListener
	{
	public:
		/// Starts recording the items of @p context, until the recorder is destroyed. Only one
		/// recorder can record a context at a time.
		explicit ImGuiItemRecorder(ImGuiContext& context);
		~ImGuiItemRecorder() override;

		ImGuiItemRecorder(const ImGuiItemRecorder&) = delete;
		ImGuiItemRecorder& operator=(const ImGuiItemRecorder&) = delete;

		/// Called before ImGui::NewFrame: the items that follow belong to a new frame.
		void BeginFrame();
		/// Called after ImGui::Render: the items of the frame become those of GetItems.
		void EndFrame();

		/// The items of the last frame that ended, in the order ImGui reported them. Items
		/// that report no rectangle are not among them.
		std::span<const ImGuiItem> GetItems() const { return m_Items; }

		/// The first item of the last frame that shows @p text (ImGuiItem::GetText), or whose
		/// whole label is @p text, as for items that show none ("##Path"), and of which
		/// something is shown. When @p window is not empty, the item has to be part of the
		/// window that has that name or shows it (ImGuiItem::GetWindowText). Null when there
		/// is none.
		///
		/// A window is an item as large as itself. The tab of a docked window, an item of the
		/// window that holds the dock, comes before it: FindItem("Game") finds the tab.
		const ImGuiItem* FindItem(std::string_view text, std::string_view window = {}) const;

		void OnItemAdd(ImGuiContext& context, unsigned int id, const glm::vec2& min, const glm::vec2& max, int itemFlags) override;
		void OnItemInfo(ImGuiContext& context, unsigned int id, const char* label, int statusFlags) override;
	private:
		ImGuiContext& m_Context;
		std::vector<ImGuiItem> m_Recording;
		// The window that each item of the recording was added to, for as long as the frame
		// runs.
		std::vector<const ImGuiWindow*> m_RecordingWindows;
		// The label that ImGui reported for an item that it had not added yet, as it does for
		// tabs, and the identifier of that item: zero when there is none.
		std::string m_EarlyLabel;
		ImGuiID m_EarlyLabelID = 0;
		std::vector<ImGuiItem> m_Items;
	};

}
