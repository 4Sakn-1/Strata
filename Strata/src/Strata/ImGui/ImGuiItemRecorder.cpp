#include "stpch.h"
#include "Strata/ImGui/ImGuiItemRecorder.h"

#include "Strata/Core/Assert.h"

#include <imgui_internal.h>

#include <algorithm>
#include <utility>

namespace Strata {

	namespace {

		// How far back from the last item a label is looked for. Widgets report their label
		// right after their rectangle, at most after the few items they are made of.
		constexpr size_t c_LabelSearchDepth = 16;

		// What ImGui shows of a label or the name of a window: what comes before "##".
		std::string_view GetShownText(std::string_view label)
		{
			return label.substr(0, label.find("##"));
		}

	}

	std::string_view ImGuiItem::GetText() const
	{
		return GetShownText(Label);
	}

	std::string_view ImGuiItem::GetWindowText() const
	{
		return GetShownText(Window);
	}

	ImGuiItemRecorder::ImGuiItemRecorder(ImGuiContext& context)
		: m_Context(context)
	{
		ST_CORE_VERIFY(!context.TestEngine, "The items of an ImGui context are recorded already");
		context.TestEngine = this;
		context.TestEngineHookItems = true;
	}

	ImGuiItemRecorder::~ImGuiItemRecorder()
	{
		m_Context.TestEngine = nullptr;
		m_Context.TestEngineHookItems = false;
	}

	void ImGuiItemRecorder::BeginFrame()
	{
		m_Recording.clear();
		m_RecordingWindows.clear();
		m_EarlyLabel.clear();
		m_EarlyLabelID = 0;
	}

	void ImGuiItemRecorder::EndFrame()
	{
		// A window that ImGui did not show shows none of its items: one behind another tab of
		// its dock, or a popup in the frame it opens and a window that opens for the first
		// time without a size, which ImGui measures in a frame before it shows them. Whether
		// it showed is known once the frame is over, as ImGui reports a window as an item
		// before it decides. The window that ImGui begins in every frame for what is drawn
		// outside of any other, "Debug##Default", is no part of the user interface while
		// nothing is drawn there: ImGui leaves it out of the frame then.
		size_t kept = 0;
		for (size_t i = 0; i < m_Recording.size(); i++)
		{
			const ImGuiWindow* window = m_RecordingWindows[i];
			if (!window->Active)
				continue;

			ImGuiItem& item = m_Recording[i];
			if (window->Hidden)
			{
				item.VisibleMin = item.Min;
				item.VisibleMax = item.Min;
				item.StatusFlags &= ~ImGuiItemStatusFlags_HoveredRect;
			}
			if (kept != i)
				m_Recording[kept] = std::move(item);
			kept++;
		}
		m_Recording.resize(kept);

		std::swap(m_Items, m_Recording);
		m_Recording.clear();
		m_RecordingWindows.clear();
	}

	const ImGuiItem* ImGuiItemRecorder::FindItem(std::string_view text, std::string_view window) const
	{
		const auto found = std::find_if(m_Items.begin(), m_Items.end(), [&](const ImGuiItem& item)
		{
			const bool inWindow = window.empty() || item.Window == window || item.GetWindowText() == window;
			return (item.GetText() == text || item.Label == text) && item.IsVisible() && inWindow;
		});
		return found != m_Items.end() ? &*found : nullptr;
	}

	void ImGuiItemRecorder::OnItemAdd(ImGuiContext& context, unsigned int id, const glm::vec2& min, const glm::vec2& max, int itemFlags)
	{
		// A label that came before its item is for the item added next, if any.
		std::string earlyLabel = std::exchange(m_EarlyLabel, std::string());
		const bool labeledEarly = std::exchange(m_EarlyLabelID, 0) == id;

		const ImGuiWindow* window = context.CurrentWindow;
		if (!window)
			return;

		ImGuiItem& item = m_Recording.emplace_back();
		m_RecordingWindows.push_back(window);
		item.ID = id;
		item.Window = window->RootWindow->Name;
		item.Min = min;
		item.Max = max;
		item.ItemFlags = itemFlags;
		if (labeledEarly)
			item.Label = std::move(earlyLabel);

		// What the window clips away is not seen.
		item.VisibleMin = glm::max(min, glm::vec2(window->ClipRect.Min));
		item.VisibleMax = glm::max(item.VisibleMin, glm::min(max, glm::vec2(window->ClipRect.Max)));

		// Whether the mouse is within what is seen of the item, as ImGui finds it for most items
		// right after this. What ImGui reports says other things of windows, whose items count
		// as hovered while no other window is in front, and comes before the item for tabs,
		// with the status of the item before them.
		if (item.IsVisible() && ImRect(item.VisibleMin, item.VisibleMax).ContainsWithPad(context.IO.MousePos, context.Style.TouchExtraPadding))
			item.StatusFlags = ImGuiItemStatusFlags_HoveredRect;
	}

	void ImGuiItemRecorder::OnItemInfo(ImGuiContext&, unsigned int id, const char* label, int statusFlags)
	{
		const size_t searched = std::min(m_Recording.size(), c_LabelSearchDepth);
		for (size_t i = 0; i < searched; i++)
		{
			ImGuiItem& item = m_Recording[m_Recording.size() - 1 - i];
			if (item.ID != id)
				continue;

			item.Label = label;
			item.StatusFlags = (statusFlags & ~ImGuiItemStatusFlags_HoveredRect) | (item.StatusFlags & ImGuiItemStatusFlags_HoveredRect);
			return;
		}

		// A tab reports its label before it adds itself, along with the status of the item
		// before it.
		m_EarlyLabel = label;
		m_EarlyLabelID = id;
	}

}
