#pragma once

#include <optional>
#include <string>

namespace Strata {

	class EditorAutomation;
	class EditorLayer;

	/// The tools that make, open and save scenes, choose the scene that the game starts with,
	/// light the scene and go back and forth through its history: new_scene, open_scene,
	/// save_scene, set_start_scene, set_ambient_color, undo and redo.
	class SceneTools
	{
	public:
		/// Offers the tools through @p automation.
		static void Add(EditorAutomation& automation);

		/// Why @p path names no scene file among the assets of the project that @p editor has
		/// open, in a sentence for agents, or no value when it names one.
		static std::optional<std::string> FindSceneFileProblem(EditorLayer& editor, const std::string& path);
	};

}
