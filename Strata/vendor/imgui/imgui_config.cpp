// Where failed checks of Dear ImGui go, and what ImGui tells test engines. See imgui_config.h.

#include "imgui_config.h"

#include "imgui_internal.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace Strata {

	namespace {

		std::atomic<ImGuiAssertionHandler> s_Handler = nullptr;

	}

	void SetImGuiAssertionHandler(ImGuiAssertionHandler handler)
	{
		s_Handler = handler;
	}

	void ReportImGuiAssertion(const char* expression, const char* file, int line)
	{
		if (const ImGuiAssertionHandler handler = s_Handler)
		{
			handler(expression, file, line);
			return;
		}

		std::fprintf(stderr, "ImGui check failed: %s (%s:%d)\n", expression, file, line);
		std::abort();
	}

}

// The hooks of test engines (IMGUI_ENABLE_TEST_ENGINE). ImGui calls those for items only
// while ImGuiContext::TestEngineHookItems is set.

// Windows report themselves without data.
void ImGuiTestEngineHook_ItemAdd(ImGuiContext* context, ImGuiID id, const ImRect& bb, const ImGuiLastItemData* data)
{
	if (context->TestEngine)
	{
		static_cast<Strata::ImGuiItemListener*>(context->TestEngine)->OnItemAdd(*context, id, glm::vec2(bb.Min.x, bb.Min.y), glm::vec2(bb.Max.x, bb.Max.y),
			data ? data->ItemFlags : ImGuiItemFlags_None);
	}
}

void ImGuiTestEngineHook_ItemInfo(ImGuiContext* context, ImGuiID id, const char* label, ImGuiItemStatusFlags flags)
{
	if (context->TestEngine)
		static_cast<Strata::ImGuiItemListener*>(context->TestEngine)->OnItemInfo(*context, id, label ? label : "", flags);
}

// The debug log of ImGui goes where its own settings say; none of it is for a test engine.
void ImGuiTestEngineHook_Log(ImGuiContext*, const char*, ...)
{
}

// The tools of ImGui that show items find no labels of a test engine: they show identifiers.
const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext*, ImGuiID)
{
	return nullptr;
}
