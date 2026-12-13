#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Scene/Entity.h"
#include "Strata/Scene/Registry.h"
#include "Strata/Scene/Scene.h"
#include "Strata/Utils/Json.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	/// Reads and writes scenes as JSON text: the format of .stscene files.
	///
	/// A file lists the entities in the order of the hierarchy, each naming its parent by
	/// identifier, and reading one gives the hierarchy that order back. Reading is forgiving
	/// in the way of every file of the engine (see JsonContext). For entities
	/// that means:
	/// - one without an identifier gets a new one, and so does one whose identifier an
	///   earlier entity of the file has, with a warning;
	/// - one whose parent is not in the file is left without a parent, with a warning, and
	///   so is one that would be its own parent, directly or through others.
	class SceneSerializer
	{
	public:
		/// Extension of the names of scene files, with the dot.
		static constexpr std::string_view FileExtension = ".stscene";

		/// The text of a scene file.
		static std::string Serialize(const Scene& scene);
		/// Creates a scene from the text of a scene file. @p name says which file it is in
		/// messages. Returns null and logs an error when the text is not that of a scene
		/// file (see JsonUtils::ParseFile).
		static Ref<Scene> Deserialize(std::string_view text, std::string_view name);

		/// Writes a scene to a file, in place of what the file held. Returns false and logs
		/// an error when the file cannot be written.
		static bool Save(const Scene& scene, const std::filesystem::path& file);
		/// Loads a scene of the open project by its asset path: "Scenes/Main.stscene".
		/// Returns null and logs an error when no project is open, when the file does not
		/// exist and when it is not a scene file. Every call reads the file and makes a new
		/// scene.
		static Ref<Scene> Load(std::string_view path);

		/// The components of an entity as a scene file holds them: an object with a member for
		/// its transform and for each optional component it has, named after the component
		/// (see ComponentName), in the order of OptionalComponents.
		static Json SerializeComponents(Entity entity);
		/// Reads components of the form SerializeComponents gives into an entity, as a scene
		/// file is read, for tools that change entities: a component that the entity lacks
		/// is added with its defaults first, and members that @p components lacks keep the
		/// values they have. Members that name no component of an entity are ignored.
		/// Returns what could not be used, a sentence for every member that keeps its value
		/// therefore, which starts with @p name and the name of the component; nothing is
		/// logged, as the caller says what becomes of the change.
		[[nodiscard]] static std::vector<std::string> DeserializeComponents(Entity entity, const Json& components, std::string_view name);

		/// Has the components in the text of a scene file refer to the folder or file at @p to
		/// where they refer to the one at @p from, or to something in it (see AssetReferences).
		/// Everything else keeps the value that the text gives it, values that cannot be used
		/// included, and a text in which references change is written as the engine writes
		/// files. Returns the new text, which is @p text itself when nothing in it refers to
		/// @p from, or no value after logging an error when the text is not that of a scene
		/// file (see JsonUtils::ParseFile). @p name says which file it is in messages.
		static std::optional<std::string> FollowAssets(std::string_view text, std::string_view from, std::string_view to, std::string_view name);
		/// The same for the text of a prefab file.
		static std::optional<std::string> FollowAssetsInPrefab(std::string_view text, std::string_view from, std::string_view to, std::string_view name);
	private:
		// What Prefab is saved and loaded with: a file of the same form that holds one
		// entity and everything below it.
		static std::string SerializePrefab(const Scene& scene, EntityHandle root);
		// Adds the entities of a prefab file to an empty scene. Returns the one at the top,
		// or null, after logging an error, when the text is not that of a prefab file.
		static EntityHandle DeserializePrefab(Scene& scene, std::string_view text, std::string_view name);

		friend class Prefab;
	};

}
