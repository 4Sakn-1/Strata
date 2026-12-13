#include "Editor/EditorTestUtils.h"

#include "Scene/SceneTestUtils.h"
#include "TestUtils.h"

#include <Editor/EditorScene.h>
#include <Editor/UI.h>

#include <Strata/Core/Application.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Game/GameExporter.h>
#include <Strata/Project/Project.h>

#include <catch2/catch_test_macros.hpp>
#include <imgui.h>

namespace Strata::Tests {

	EditorFixture::EditorFixture(const EditorSpecification& specification, const glm::uvec2& size, bool enableScripting)
		: InterfaceFixture(size, enableScripting)
	{
		m_Editor = new EditorLayer(GetImGuiLayer(), specification);
		GetApplication().PushLayer(m_Editor);

		// The first frames lay the windows out: a window that appears is measured before it
		// is drawn.
		RunFrames(2);
	}

	EditorScene& EditorFixture::GetScene()
	{
		EditorScene* scene = m_Editor->GetScene();
		REQUIRE(scene);
		return *scene;
	}

	Entity EditorFixture::FindEntity(std::string_view name)
	{
		Entity found;
		for (const Entity entity : GetAllEntities(*GetScene().GetScene()))
		{
			if (entity.GetName() == name)
			{
				found = entity;
				break;
			}
		}

		INFO("The entity is named " << name);
		REQUIRE(found);
		return found;
	}

	std::string EditorFixture::GetSelectedName()
	{
		const Entity selected = GetScene().GetSelectedEntity();
		return selected ? selected.GetName() : std::string("nothing");
	}

	void EditorFixture::PushAssetWindow(const std::vector<std::string>& paths)
	{
		GetApplication().PushLayer(new InterfaceLayer([paths]
		{
			ImGui::SetNextWindowPos(ImVec2(980.0f, 520.0f));
			ImGui::SetNextWindowSize(ImVec2(280.0f, 180.0f));
			ImGui::Begin("Assets", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking);
			for (const std::string& path : paths)
			{
				ImGui::Button(path.c_str());
				if (ImGui::BeginDragDropSource())
				{
					ImGui::SetDragDropPayload(UI::AssetPayload, path.data(), path.size());
					ImGui::TextUnformatted(path.c_str());
					ImGui::EndDragDropSource();
				}
			}
			ImGui::End();
		}));
		RunFrames(2);
	}

	Ref<Project> CreateTestProject(const std::string& directory, const std::string& name)
	{
		const Ref<Project> project = Project::Create(CreateCleanDirectory(directory), name);
		REQUIRE(project);
		return project;
	}

	std::filesystem::path GetEditorExecutable()
	{
		return FileSystem::GetExecutableDirectory() / FileSystem::ToPath(GameExporter::GetExecutableName("StrataEditor"));
	}

}
