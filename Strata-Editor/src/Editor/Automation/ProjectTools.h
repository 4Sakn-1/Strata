#pragma once

#include <Strata/Utils/Json.h>

namespace Strata {

	class EditorAutomation;
	class EditorLayer;

	/// The tools that say what the editor has open, that make, open and close projects, change
	/// their settings and export their games: get_editor_state, new_project, open_project,
	/// close_project, get_project_settings, set_project_settings and export_game.
	class ProjectTools
	{
	public:
		/// Offers the tools through @p automation.
		static void Add(EditorAutomation& automation);

		/// What get_editor_state gives back: what @p editor has open, the project, the scene
		/// and the game, and where its log stands. Tools that open something give it back too.
		static Json DescribeState(EditorLayer& editor);
	};

}
