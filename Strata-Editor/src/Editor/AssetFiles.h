#pragma once

#include <Strata/Scene/Prefab.h>
#include <Strata/Scene/SceneSerializer.h>

#include <array>
#include <string_view>

namespace Strata {

	/// The extensions of the files of each kind that the editor offers where it asks for one,
	/// with the dot, in lower case (see UI::HasExtension).
	namespace AssetFiles {

		/// The formats that textures are read from.
		inline constexpr std::array<std::string_view, 6> TextureExtensions = { ".png", ".jpg", ".jpeg", ".bmp", ".tga", ".gif" };
		inline constexpr std::array<std::string_view, 2> FontExtensions = { ".ttf", ".otf" };
		/// The formats that audio clips are read from.
		inline constexpr std::array<std::string_view, 4> AudioExtensions = { ".wav", ".flac", ".mp3", ".ogg" };
		inline constexpr std::array<std::string_view, 1> ScriptExtensions = { ".py" };
		inline constexpr std::array<std::string_view, 1> PrefabExtensions = { Prefab::FileExtension };
		inline constexpr std::array<std::string_view, 1> SceneExtensions = { SceneSerializer::FileExtension };

	}

}
