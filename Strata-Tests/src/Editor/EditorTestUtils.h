#pragma once

#include "ImGui/ImGuiTestUtils.h"

#include <Editor/EditorLayer.h>

#include <Strata/Core/Base.h>
#include <Strata/Scene/Entity.h>

#include <glm/glm.hpp>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	class EditorScene;
	class Project;

}

namespace Strata::Tests {

	/// The editor as people use it: an InterfaceFixture whose user interface is that of an
	/// EditorLayer.
	class EditorFixture : public InterfaceFixture
	{
	public:
		/// An editor the size @p size, which runs the script engine when @p enableScripting.
		explicit EditorFixture(const EditorSpecification& specification = EditorSpecification(), const glm::uvec2& size = { 1280, 720 }, bool enableScripting = true);

		EditorLayer& GetEditor() { return *m_Editor; }
		/// The scene the editor edits. Fails the test when no project is open.
		EditorScene& GetScene();
		/// The first entity of the scene, in the order of the hierarchy, that is named
		/// @p name. Fails the test when there is none.
		Entity FindEntity(std::string_view name);
		/// The name of the selected entity, or "nothing".
		std::string GetSelectedName();

		/// Shows a window named "Assets" over the editor with a button for each of @p paths
		/// that drags the asset path, as the asset files of the editor are dragged. The window
		/// is 280 by 180 pixels large at (980, 520): in the bottom-right corner of an editor of
		/// the default size.
		void PushAssetWindow(const std::vector<std::string>& paths);
	private:
		EditorLayer* m_Editor = nullptr;
	};

	/// Creates a project named @p name in a clean directory of its own below the output
	/// directory, which @p directory names as CreateCleanDirectory does. Fails the test when
	/// the project cannot be created.
	Ref<Project> CreateTestProject(const std::string& directory, const std::string& name = "Test Game");

	/// StrataEditor, which the build puts next to the tests.
	std::filesystem::path GetEditorExecutable();

}
