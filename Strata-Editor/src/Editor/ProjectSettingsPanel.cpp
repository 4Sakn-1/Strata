#include "Editor/ProjectSettingsPanel.h"

#include "Editor/AssetFiles.h"
#include "Editor/EditorLayer.h"
#include "Editor/UI.h"

#include <Strata/Physics/PhysicsSettings.h>
#include <Strata/Renderer/Texture.h>

#include <imgui.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>

namespace Strata {

	namespace {

		// The size of the window when it first opens, in multiples of the size of the font.
		constexpr float c_WindowWidth = 28.0f;
		constexpr float c_WindowHeight = 32.0f;

		// Starts a section of the settings, under a header that folds it, and the table of its
		// properties. UI::EndProperties follows when it returns true.
		bool BeginSection(const char* title)
		{
			return ImGui::CollapsingHeader(title, ImGuiTreeNodeFlags_DefaultOpen) && UI::BeginProperties();
		}

		// A count of the settings, held between @p min and @p max.
		bool PropertyCount(const char* label, uint32_t& value, uint32_t min, uint32_t max)
		{
			int64_t edited = value;
			if (!UI::Property(label, edited))
				return false;

			value = (uint32_t)std::clamp<int64_t>(edited, min, max);
			return true;
		}

		// @p settings with what an edit of the window changed from @p before to @p after: what
		// changed the project while the edit went on, as tools can, stays. The fields are those
		// that the window edits, the parts of the gravity each in a field of its own.
		ProjectSpecification ApplyEdit(ProjectSpecification settings, const ProjectSpecification& before, const ProjectSpecification& after)
		{
			const auto take = [](auto& field, const auto& was, const auto& is)
			{
				if (is != was)
					field = is;
			};
			take(settings.Name, before.Name, after.Name);
			take(settings.StartScene, before.StartScene, after.StartScene);
			take(settings.WindowWidth, before.WindowWidth, after.WindowWidth);
			take(settings.WindowHeight, before.WindowHeight, after.WindowHeight);
			take(settings.Resizable, before.Resizable, after.Resizable);
			take(settings.Fullscreen, before.Fullscreen, after.Fullscreen);
			take(settings.VSync, before.VSync, after.VSync);
			take(settings.DefaultTextureFilter, before.DefaultTextureFilter, after.DefaultTextureFilter);
			take(settings.Physics.Gravity.x, before.Physics.Gravity.x, after.Physics.Gravity.x);
			take(settings.Physics.Gravity.y, before.Physics.Gravity.y, after.Physics.Gravity.y);
			take(settings.Physics.StepsPerSecond, before.Physics.StepsPerSecond, after.Physics.StepsPerSecond);
			take(settings.Physics.SubSteps, before.Physics.SubSteps, after.Physics.SubSteps);
			take(settings.Physics.MaxStepsPerFrame, before.Physics.MaxStepsPerFrame, after.Physics.MaxStepsPerFrame);
			return settings;
		}

	}

	void ProjectSettingsPanel::OnImGuiRender(EditorLayer& editor, bool& open)
	{
		const Ref<Project>& project = editor.GetProject();
		if (m_EditedProject.lock() != project)
			m_EditedProject.reset();
		if (!open || !project)
		{
			m_EditedProject.reset();
			return;
		}

		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const float fontSize = ImGui::GetFontSize();
		ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
		ImGui::SetNextWindowSize(ImVec2(fontSize * c_WindowWidth, fontSize * c_WindowHeight), ImGuiCond_FirstUseEver);
		if (!ImGui::Begin(Title, &open))
		{
			ImGui::End();
			m_EditedProject.reset();
			return;
		}

		// The fields follow the project, but for an edit that is not done.
		if (m_EditedProject.expired())
			m_Settings = project->GetSpecification();

		bool changed = false;
		if (BeginSection("Game"))
		{
			std::string name = m_Settings.Name;
			if (UI::PropertyOnEnd("Name", name) && Project::IsValidName(name))
			{
				m_Settings.Name = std::move(name);
				changed = true;
			}
			changed |= UI::PropertyAsset("Start Scene", m_Settings.StartScene, AssetFiles::SceneExtensions);
			UI::EndProperties();
		}

		if (BeginSection("Window"))
		{
			changed |= PropertyCount("Width", m_Settings.WindowWidth, Project::MinWindowSize, Project::MaxWindowSize);
			changed |= PropertyCount("Height", m_Settings.WindowHeight, Project::MinWindowSize, Project::MaxWindowSize);
			changed |= UI::Property("Resizable", m_Settings.Resizable);
			changed |= UI::Property("Fullscreen", m_Settings.Fullscreen);
			changed |= UI::Property("VSync", m_Settings.VSync);
			UI::EndProperties();
		}

		if (BeginSection("Rendering"))
		{
			changed |= UI::PropertyEnum("Texture Filter", m_Settings.DefaultTextureFilter, TextureFilterNames);
			UI::EndProperties();
		}

		if (BeginSection("Physics"))
		{
			PhysicsSettings& physics = m_Settings.Physics;
			changed |= UI::Property("Gravity", physics.Gravity);
			changed |= PropertyCount("Steps per Second", physics.StepsPerSecond, 1, PhysicsSettings::StepsPerSecondLimit);
			changed |= PropertyCount("Sub-Steps", physics.SubSteps, 1, PhysicsSettings::SubStepsLimit);
			changed |= PropertyCount("Max Steps per Frame", physics.MaxStepsPerFrame, 1, PhysicsSettings::StepsPerFrameLimit);
			UI::EndProperties();
		}
		ImGui::End();

		// The fields took the settings of the project at the start of the frame, which nothing
		// else changed since.
		if (changed && m_EditedProject.expired())
		{
			m_EditStart = project->GetSpecification();
			m_EditedProject = project;
		}

		// An edit is done once the user lets go of every field. It changes what it changed
		// of the settings that the project has by then. The editor says why when the project
		// does not take them, and the fields follow the project again.
		if (!m_EditedProject.expired() && !ImGui::IsAnyItemActive())
		{
			m_EditedProject.reset();
			editor.SetProjectSettings(ApplyEdit(project->GetSpecification(), m_EditStart, m_Settings));
		}
	}

}
