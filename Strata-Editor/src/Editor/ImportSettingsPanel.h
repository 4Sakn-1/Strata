#pragma once

#include "Editor/ImportSettings.h"

#include <cstdint>
#include <string>

namespace Strata {

	class ImGuiLayer;

	/// The window of the editor that shows the import settings of the file that is selected in
	/// the content browser, and changes them as the user does (see ImportSettings). Textures
	/// show their image and size as well. Changes of import settings are no changes of the
	/// scene: they are written at once and have no step in its history.
	class ImportSettingsPanel
	{
	public:
		/// The title of the window.
		static constexpr const char* Title = "Import Settings";

		/// Draws the window for the asset file at @p path, or for none when it is empty, while
		/// @p open is true; its close button sets it to false.
		void OnImGuiRender(ImGuiLayer& imguiLayer, const std::string& path, bool& open);
	private:
		void DrawTexture(ImGuiLayer& imguiLayer);
	private:
		// The file whose settings are shown, and the generation of AssetManager they were read
		// in: they are read again when the files may have changed.
		std::string m_Path;
		uint64_t m_Generation = 0;
		ImportSettings::Texture m_Texture;
	};

}
