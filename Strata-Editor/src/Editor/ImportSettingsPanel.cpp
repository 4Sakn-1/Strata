#include "Editor/ImportSettingsPanel.h"

#include "Editor/AssetFiles.h"
#include "Editor/ProjectFiles.h"
#include "Editor/UI.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/ImGui/ImGuiLayer.h>

#include <imgui.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace Strata {

	namespace {

		// The choices of the filter of a texture: that of the project, then those of
		// TextureFilterNames.
		constexpr std::string_view c_ProjectFilter = "Project Default";

	}

	void ImportSettingsPanel::OnImGuiRender(ImGuiLayer& imguiLayer, const std::string& path, bool& open)
	{
		if (!open)
			return;

		if (!ImGui::Begin(Title, &open))
		{
			ImGui::End();
			return;
		}

		if (path.empty())
		{
			ImGui::TextDisabled("Select a file in %s to see its import settings.", "Content");
		}
		else if (ProjectFiles::IsFolder(path) || !UI::HasExtension(path, AssetFiles::TextureExtensions))
		{
			ImGui::TextUnformatted(path.c_str());
			ImGui::TextDisabled("Files of this kind have no import settings.");
		}
		else
		{
			if (path != m_Path || m_Generation != AssetManager::GetGeneration())
			{
				m_Path = path;
				m_Texture = ImportSettings::ReadTexture(path);
				m_Generation = AssetManager::GetGeneration();
			}
			DrawTexture(imguiLayer);
		}

		ImGui::End();
	}

	void ImportSettingsPanel::DrawTexture(ImGuiLayer& imguiLayer)
	{
		ImGui::TextUnformatted(m_Path.c_str());

		ImportSettings::Texture changed = m_Texture;
		if (UI::BeginProperties())
		{
			std::array<std::string_view, std::size(TextureFilterNames) + 1> filters = { c_ProjectFilter };
			size_t index = 0;
			for (size_t i = 0; i < std::size(TextureFilterNames); i++)
			{
				filters[i + 1] = TextureFilterNames[i].second;
				if (changed.Filter == TextureFilterNames[i].first)
					index = i + 1;
			}

			if (UI::PropertyCombo("Filter", index, filters))
				changed.Filter = index == 0 ? std::nullopt : std::optional<TextureFilter>(TextureFilterNames[index - 1].first);
			UI::PropertyEnum("Wrap", changed.Wrap, TextureWrapNames);
			UI::EndProperties();
		}

		if (changed != m_Texture && ImportSettings::WriteTexture(m_Path, changed))
			m_Texture = changed;

		// The texture as the settings have it, as large as the window lets it be.
		const Ref<Texture2D> texture = AssetManager::Get<Texture2D>(m_Path);
		if (!texture)
			return;

		ImGui::Separator();
		ImGui::Text("%u x %u pixels", texture->GetWidth(), texture->GetHeight());
		const float width = std::max(1.0f, ImGui::GetContentRegionAvail().x);
		const float scale = std::min(1.0f, width / (float)texture->GetWidth());
		ImGui::Image(imguiLayer.GetTextureID(texture), ImVec2((float)texture->GetWidth() * scale, (float)texture->GetHeight() * scale));
	}

}
