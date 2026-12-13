#include "stpch.h"
#include "Strata/Scene/AssetReferences.h"

#include "Strata/Asset/AssetPath.h"
#include "Strata/Scene/Scene.h"

#include <string>
#include <utility>

namespace Strata {

	namespace {

		// Has @p path name where what it named is now. Returns whether it changed.
		bool FollowPath(std::string& path, std::string_view from, std::string_view to)
		{
			std::string followed = AssetPath::Follow(path, from, to);
			if (followed.empty() || followed == path)
				return false;

			path = std::move(followed);
			return true;
		}

		template<typename T>
		bool FollowReference(AssetRef<T>& reference, std::string_view from, std::string_view to)
		{
			std::string path = reference.GetPath();
			if (!FollowPath(path, from, to))
				return false;

			reference.SetPath(path);
			return true;
		}

		template<typename... Component>
		size_t FollowComponents(ComponentGroup<Component...>, Scene& scene, std::string_view from, std::string_view to)
		{
			size_t changed = 0;
			([&]()
			{
				if constexpr (RefersToAssets<Component>)
				{
					scene.GetAllEntitiesWith<Component>().each([&](Component& component)
					{
						if (AssetReferences::Follow(component, from, to))
							changed++;
					});
				}
			}(), ...);
			return changed;
		}

	}

	bool AssetReferences::Follow(SpriteRendererComponent& sprite, std::string_view from, std::string_view to)
	{
		const bool texture = FollowReference(sprite.Texture, from, to);
		const bool normalMap = FollowReference(sprite.NormalMap, from, to);
		return texture || normalMap;
	}

	bool AssetReferences::Follow(TextComponent& text, std::string_view from, std::string_view to)
	{
		return FollowReference(text.FontAsset, from, to);
	}

	bool AssetReferences::Follow(AudioSourceComponent& source, std::string_view from, std::string_view to)
	{
		return FollowReference(source.Clip, from, to);
	}

	bool AssetReferences::Follow(ScriptComponent& script, std::string_view from, std::string_view to)
	{
		return FollowPath(script.File, from, to);
	}

	size_t AssetReferences::Follow(Scene& scene, std::string_view from, std::string_view to)
	{
		return FollowComponents(OptionalComponents(), scene, from, to);
	}

}
