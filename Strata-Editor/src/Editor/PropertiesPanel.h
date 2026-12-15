#pragma once

#include <Strata/Scripting/ScriptEngine.h>

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Strata {

	class EditorScene;
	class Entity;

	/// The window of the editor that shows the name, the activity and the components of the
	/// selected entity, or the settings of the scene when none is selected, for the user to
	/// change. A change becomes one step of the history of the scene when the user lets go of
	/// what they changed: a drag of a number is one step, however long it takes.
	class PropertiesPanel
	{
	public:
		/// The title of the window.
		static constexpr const char* Title = "Properties";

		/// Draws the window while @p open is true; its close button sets it to false.
		void OnImGuiRender(EditorScene& scene, bool& open);

		/// Draws the name, the activity and the components of @p entity as the window does, in
		/// fields that are disabled and show copies, which nothing changes: for the scene of a
		/// game that plays (PlayingScenePanel). Of a script it shows the file and the class.
		static void DrawReadOnly(Entity entity);

		/// Forgets the fields of the scripts that it has read, so that they are read again
		/// when they are shown next. Called once the scripts have been reloaded.
		void ForgetScriptFields() { m_ScriptFields.clear(); }
	private:
		void DrawEntity(EditorScene& scene, Entity entity);
		void DrawSceneSettings(EditorScene& scene);
		bool DrawScriptFields(EditorScene& scene, Entity entity);
		// Ends the change that the panel opened, once the user has let go of every field.
		void FinishEditing(EditorScene& scene);
		// The fields of a class of a script, read once: none for a class that cannot be read.
		const std::optional<std::vector<ScriptField>>& GetScriptFields(const std::string& file, const std::string& className);
	private:
		// Whether a change that the panel opened is open, while the user edits a field.
		bool m_Editing = false;
		// The fields of the classes of scripts, by the asset key of the file and the name of
		// the class.
		std::map<std::pair<std::string, std::string>, std::optional<std::vector<ScriptField>>> m_ScriptFields;
	};

}
