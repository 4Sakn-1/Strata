#include "Editor/Shortcuts.h"

#include <Strata/Core/PlatformDetection.h>

#include <imgui_internal.h>

#include <string_view>

namespace Strata::Shortcuts {

	std::string GetText(ImGuiKeyChord chord)
	{
		std::string text = ImGui::GetKeyChordName(chord);
#ifdef ST_PLATFORM_MACOS
		// The key that ImGui reads as Ctrl there is Command.
		constexpr std::string_view c_Control = "Ctrl+";
		if (text.starts_with(c_Control))
			text.replace(0, c_Control.size(), "Cmd+");
#endif
		return text;
	}

}
