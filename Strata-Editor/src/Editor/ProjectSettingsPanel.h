#pragma once

#include <Strata/Project/Project.h>

#include <memory>

namespace Strata {

	class EditorLayer;

	/// The window of the editor that shows the settings of the project (see
	/// ProjectSpecification) and changes them through EditorLayer::SetProjectSettings, which
	/// saves the project file. An edit is saved once the user is done with it: a drag when it
	/// ends, text when it is entered. Values that the project cannot take are not taken: a
	/// name that cannot be that of a file, and numbers that are not finite; sizes and counts
	/// are held within the limits of Project and PhysicsSettings.
	class ProjectSettingsPanel
	{
	public:
		/// The title of the window.
		static constexpr const char* Title = "Project Settings";

		/// Draws the window while @p open is true; its close button sets it to false. Draws
		/// nothing while @p editor has no project open.
		void OnImGuiRender(EditorLayer& editor, bool& open);
	private:
		// The settings as the fields show them, which differ from those of the project while
		// an edit is not done.
		ProjectSpecification m_Settings;
		// The settings of the project when the edit that is not done yet began.
		ProjectSpecification m_EditStart;
		// The project of the edit that is not done yet, if there is one. An edit ends with
		// the window and with its project.
		std::weak_ptr<Project> m_EditedProject;
	};

}
