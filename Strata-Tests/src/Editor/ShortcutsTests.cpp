#include <Editor/Shortcuts.h>

#include <Strata/Core/PlatformDetection.h>

#include <catch2/catch_test_macros.hpp>
#include <imgui.h>

using namespace Strata;

namespace {

	// An ImGui context of its own for the duration of a test.
	class ScopedImGuiContext
	{
	public:
		ScopedImGuiContext()
			: m_Previous(ImGui::GetCurrentContext()), m_Context(ImGui::CreateContext())
		{
			ImGui::SetCurrentContext(m_Context);
		}

		~ScopedImGuiContext()
		{
			ImGui::DestroyContext(m_Context);
			ImGui::SetCurrentContext(m_Previous);
		}

		ScopedImGuiContext(const ScopedImGuiContext&) = delete;
		ScopedImGuiContext& operator=(const ScopedImGuiContext&) = delete;
	private:
		ImGuiContext* m_Previous = nullptr;
		ImGuiContext* m_Context = nullptr;
	};

}

TEST_CASE("Menus show the shortcuts of the editor with the keys that are pressed", "[editor][shortcuts]")
{
	const ScopedImGuiContext context;

#ifdef ST_PLATFORM_MACOS
	CHECK(Shortcuts::GetText(Shortcuts::SaveSceneAs) == "Cmd+Shift+S");
	CHECK(Shortcuts::GetText(Shortcuts::Duplicate) == "Cmd+D");
#else
	CHECK(Shortcuts::GetText(Shortcuts::SaveSceneAs) == "Ctrl+Shift+S");
	CHECK(Shortcuts::GetText(Shortcuts::Duplicate) == "Ctrl+D");
#endif
	CHECK(Shortcuts::GetText(Shortcuts::Delete) == "Delete");
	CHECK(Shortcuts::GetText(Shortcuts::FrameSelected) == "F");
}
