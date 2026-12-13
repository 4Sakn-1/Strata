#pragma once

#include <imgui.h>

#include <string>

namespace Strata {

	/// The keys of the shortcuts of the editor, which its menus show beside their items. ImGui
	/// reads Command as Ctrl on macOS, so that Ctrl stands for the key of shortcuts everywhere.
	namespace Shortcuts {

		inline constexpr ImGuiKeyChord NewScene = ImGuiMod_Ctrl | ImGuiKey_N;
		inline constexpr ImGuiKeyChord OpenScene = ImGuiMod_Ctrl | ImGuiKey_O;
		inline constexpr ImGuiKeyChord SaveScene = ImGuiMod_Ctrl | ImGuiKey_S;
		inline constexpr ImGuiKeyChord SaveSceneAs = ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S;
		inline constexpr ImGuiKeyChord Undo = ImGuiMod_Ctrl | ImGuiKey_Z;
		inline constexpr ImGuiKeyChord Redo = ImGuiMod_Ctrl | ImGuiKey_Y;
		/// The other shortcut of Redo, which menus do not show.
		inline constexpr ImGuiKeyChord RedoAlternative = ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z;
		inline constexpr ImGuiKeyChord Duplicate = ImGuiMod_Ctrl | ImGuiKey_D;
		inline constexpr ImGuiKeyChord Delete = ImGuiKey_Delete;
		inline constexpr ImGuiKeyChord FrameSelected = ImGuiKey_F;
		/// The tools of the view (see TransformGizmo::Mode).
		inline constexpr ImGuiKeyChord SelectTool = ImGuiKey_Q;
		inline constexpr ImGuiKeyChord MoveTool = ImGuiKey_W;
		inline constexpr ImGuiKeyChord RotateTool = ImGuiKey_E;
		inline constexpr ImGuiKeyChord ScaleTool = ImGuiKey_R;
		/// Play mode (see EditorLayer::PlayGame): the first one plays the scene and stops the
		/// game again.
		inline constexpr ImGuiKeyChord PlayGame = ImGuiMod_Ctrl | ImGuiKey_P;
		inline constexpr ImGuiKeyChord PauseGame = ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_P;
		inline constexpr ImGuiKeyChord StepGame = ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_P;

		/// What a menu shows for a shortcut, as "Ctrl+Shift+S", which reads "Cmd+Shift+S" on
		/// macOS. Needs the ImGui context of the user interface that shows it.
		std::string GetText(ImGuiKeyChord chord);

	}

}
