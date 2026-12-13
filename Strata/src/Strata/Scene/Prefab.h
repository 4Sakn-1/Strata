#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Scene/Entity.h"
#include "Strata/Scene/Registry.h"
#include "Strata/Scene/Scene.h"

#include <filesystem>
#include <string>
#include <string_view>

namespace Strata {

	/// An entity and everything below it, kept as a pattern to make copies of: an enemy, a
	/// bullet, a piece of scenery.
	///
	/// A prefab is an asset, loaded with `AssetManager::Get<Prefab>("Prefabs/Enemy.stprefab")`
	/// or held as an `AssetRef<Prefab>` by what gets saved. The entities it puts into a scene
	/// are entities like any other from then on: changing the prefab later does not change
	/// them.
	class Prefab
	{
	public:
		/// Extension of the names of prefab files, with the dot.
		static constexpr std::string_view FileExtension = ".stprefab";

		/// Makes a prefab of an entity and everything below it. The prefab holds copies; the
		/// entity can change or go afterwards.
		static Ref<Prefab> Create(Entity entity);
		/// Reads a prefab from the text of a prefab file. @p name says which file it is in
		/// messages. The file has the form of a scene file (see SceneSerializer) with one
		/// entity at its top: further entities without a parent become children of the
		/// first, with a warning. Returns null and logs an error when the text is not that
		/// of a prefab file or holds no entity.
		static Ref<Prefab> Deserialize(std::string_view text, std::string_view name);

		Prefab(const Prefab&) = delete;
		Prefab& operator=(const Prefab&) = delete;

		/// The text of a prefab file.
		std::string Serialize() const;
		/// Writes the prefab to a file, in place of what the file held. Returns false and
		/// logs an error when the file cannot be written.
		bool Save(const std::filesystem::path& file) const;

		/// Puts a copy of the prefab into a scene and returns the entity at its top, which
		/// becomes the last child of @p parent, an entity of that scene, or without one the
		/// last root. The copies have identifiers of their own; everything else is as the
		/// prefab has it, the transform of the top entity included.
		Entity Instantiate(Scene& scene, Entity parent = Entity()) const;

		/// The name of the entity at the top.
		const std::string& GetName() const;
		/// How many entities a copy consists of.
		size_t GetEntityCount() const;
	private:
		Prefab();
	private:
		// The entities of a prefab are those of a scene that nothing else gets to see.
		Scope<Scene> m_Scene;
		EntityHandle m_Root = entt::null;
	};

}
