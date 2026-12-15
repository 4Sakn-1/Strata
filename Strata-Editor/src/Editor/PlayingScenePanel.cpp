#include "Editor/PlayingScenePanel.h"

#include "Editor/PropertiesPanel.h"

#include <Strata/Game/Game.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>

#include <imgui.h>

#include <string>
#include <unordered_map>
#include <vector>

namespace Strata {

	void PlayingScenePanel::OnImGuiRender(Game& game, bool& open, unsigned int dock)
	{
		if (!open)
			return;

		if (dock != 0)
			ImGui::SetNextWindowDockID(dock, ImGuiCond_FirstUseEver);
		// It takes the focus when it appears, which brings it to the front when the user opens
		// it. As a game starts, the window of the game, drawn after it, takes the focus.
		const int frame = ImGui::GetFrameCount();
		if (m_DrawnFrame != frame - 1)
			ImGui::SetNextWindowFocus();
		m_DrawnFrame = frame;
		const bool shown = ImGui::Begin(Title, &open);
		const Ref<Scene>& scene = game.GetScene();
		if (!shown || !scene)
		{
			ImGui::End();
			return;
		}

		// The entities come in the order of the hierarchy, each after its parent, whose depth
		// is known by then: no recursion, however deep the hierarchy is.
		const std::vector<Entity> entities = scene->GetEntitiesInOrder();
		std::unordered_map<uint64_t, int> depths;
		depths.reserve(entities.size());
		std::vector<int> rowDepths;
		rowDepths.reserve(entities.size());
		for (const Entity entity : entities)
		{
			const Entity parent = entity.GetParent();
			const auto found = parent ? depths.find((uint64_t)parent.GetUUID()) : depths.end();
			const int depth = found != depths.end() ? found->second + 1 : 0;
			depths.emplace((uint64_t)entity.GetUUID(), depth);
			rowDepths.push_back(depth);
		}

		// The components of the entity selected come first, where the lines below cannot push
		// them out of sight.
		const Entity selected = (uint64_t)m_Selection != 0 ? scene->FindEntity(m_Selection) : Entity();
		if (selected)
			PropertiesPanel::DrawReadOnly(selected);
		else
			ImGui::TextDisabled("Select an entity to see its components.");
		ImGui::SeparatorText("Entities");

		const float indent = ImGui::GetStyle().IndentSpacing;
		ImGuiListClipper clipper;
		clipper.Begin((int)entities.size());
		while (clipper.Step())
		{
			for (int index = clipper.DisplayStart; index < clipper.DisplayEnd; index++)
			{
				const Entity entity = entities[(size_t)index];
				const UUID id = entity.GetUUID();
				ImGui::SetCursorPosX(ImGui::GetCursorPosX() + indent * (float)rowDepths[(size_t)index]);
				const bool inactive = !entity.IsActiveInHierarchy();
				if (inactive)
					ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
				const std::string label = entity.GetName() + "##" + std::to_string((uint64_t)id);
				if (ImGui::Selectable(label.c_str(), id == m_Selection))
					m_Selection = id;
				if (inactive)
					ImGui::PopStyleColor();
			}
		}

		ImGui::End();
	}

}
