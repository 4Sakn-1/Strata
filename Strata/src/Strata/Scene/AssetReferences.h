#pragma once

#include "Strata/Scene/Components.h"

#include <cstddef>
#include <string_view>

namespace Strata {

	class Scene;

	/// The references of components to the files of a project: the textures and normal maps
	/// of sprites, the fonts of texts, the clips of audio sources and the files of scripts.
	/// They follow a folder or file that is moved or renamed. The values of the fields of
	/// scripts are values rather than references and stay as they are, and so does the Python
	/// code of scripts.
	class AssetReferences
	{
	public:
		/// Has the references of @p sprite to the folder or file at @p from, or to something in
		/// that folder, refer to it where it is now, at @p to (see AssetPath::Follow). Returns
		/// whether any changed.
		static bool Follow(SpriteRendererComponent& sprite, std::string_view from, std::string_view to);
		/// The same for the font of a text.
		static bool Follow(TextComponent& text, std::string_view from, std::string_view to);
		/// The same for the clip of an audio source.
		static bool Follow(AudioSourceComponent& source, std::string_view from, std::string_view to);
		/// The same for the file of a script.
		static bool Follow(ScriptComponent& script, std::string_view from, std::string_view to);
		/// The same for the components of every entity of @p scene. Returns how many
		/// components changed.
		static size_t Follow(Scene& scene, std::string_view from, std::string_view to);
	};

	/// Whether a component refers to files, which AssetReferences::Follow changes.
	template<typename Component>
	concept RefersToAssets = OptionalComponent<Component> && requires(Component& component, std::string_view path)
	{
		AssetReferences::Follow(component, path, path);
	};

}
