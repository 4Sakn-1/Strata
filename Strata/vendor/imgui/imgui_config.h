#pragma once

// The configuration of Dear ImGui for Strata, which every file that includes imgui.h sees
// (IMGUI_USER_CONFIG).

#include <glm/glm.hpp>

struct ImGuiContext;

namespace Strata {

	/// What a failed check of ImGui is reported to.
	using ImGuiAssertionHandler = void (*)(const char* expression, const char* file, int line);

	/// Has failed checks of ImGui reported to @p handler. Without a handler they stop the
	/// program. The engine reports them like its own failed asserts (see ImGuiLayer).
	void SetImGuiAssertionHandler(ImGuiAssertionHandler handler);

	/// Reports a failed check of ImGui. Called by IM_ASSERT.
	void ReportImGuiAssertion(const char* expression, const char* file, int line);

	/// Hears what ImGui tells test engines about the items of the frames of a context: the
	/// context hands it to the listener that its member TestEngine points to, while its member
	/// TestEngineHookItems is set (see imgui_internal.h). ImGuiItemRecorder is one.
	class ImGuiItemListener
	{
	public:
		virtual ~ImGuiItemListener() = default;

		/// An item with the identifier @p id was added to the window that is current in
		/// @p context, covering the rectangle from @p min to @p max, with the ImGuiItemFlags
		/// @p itemFlags, which are none for windows.
		virtual void OnItemAdd(ImGuiContext& context, unsigned int id, const glm::vec2& min, const glm::vec2& max, int itemFlags) = 0;
		/// The item @p id, added last or shortly before, has the label @p label and the
		/// status @p statusFlags (ImGuiItemStatusFlags). A tab reports its label before it is
		/// added, and the status of the item before it.
		virtual void OnItemInfo(ImGuiContext& context, unsigned int id, const char* label, int statusFlags) = 0;
	};

}

// ImGui reports its items to the hooks of test engines, which imgui_config.cpp hands to an
// ImGuiItemListener. Nothing is reported unless a context asks for it.
#define IMGUI_ENABLE_TEST_ENGINE

// ImGui checks how it is used in the builds where the engine checks its asserts.
#ifndef NDEBUG
	#define IM_ASSERT(_EXPR) ((_EXPR) ? (void)0 : ::Strata::ReportImGuiAssertion(#_EXPR, __FILE__, __LINE__))
#else
	#define IM_ASSERT(_EXPR) ((void)0)
#endif

// Vectors of ImGui and of glm convert into each other.
#define IM_VEC2_CLASS_EXTRA \
	constexpr ImVec2(const glm::vec2& vector) : x(vector.x), y(vector.y) {} \
	operator glm::vec2() const { return glm::vec2(x, y); }

#define IM_VEC4_CLASS_EXTRA \
	constexpr ImVec4(const glm::vec4& vector) : x(vector.x), y(vector.y), z(vector.z), w(vector.w) {} \
	operator glm::vec4() const { return glm::vec4(x, y, z, w); }
