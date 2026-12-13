#include "Editor/Automation/EntityTools.h"

#include "Editor/AssetFiles.h"
#include "Editor/Automation/ComponentSchemas.h"
#include "Editor/Automation/EditorAutomation.h"
#include "Editor/Automation/JsonSchema.h"
#include "Editor/EditorLayer.h"
#include "Editor/EditorScene.h"
#include "Editor/EntitySnapshot.h"
#include "Editor/UI.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetSource.h>
#include <Strata/Core/Log.h>
#include <Strata/Game/Game.h>
#include <Strata/Project/Project.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Prefab.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>
#include <Strata/Scripting/ScriptEngine.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Strata {

	namespace {

		// The argument that holds the components of an entity, which messages name their
		// members from.
		constexpr std::string_view c_Components = "components";

		Json GetID(Entity entity)
		{
			return JsonUtils::FromUUID(entity.GetUUID());
		}

		// The entity of @p scene that the argument @p name, an id, names. Not valid, with
		// @p error saying why, when it names none.
		Entity FindEntity(Scene& scene, const Json& id, std::string_view name, std::string& error)
		{
			if (const UUID uuid = JsonUtils::ToUUID(id); uuid.IsValid())
			{
				if (const Entity entity = scene.FindEntity(uuid))
					return entity;
			}

			error = fmt::format("'{0}' is '{1}', which is the id of no entity of the scene: list_entities gives the ids of those there are.", name, id.get<std::string>());
			return Entity();
		}

		Entity FindEntity(EditorScene& scene, const Json& id, std::string_view name, std::string& error)
		{
			return FindEntity(*scene.GetScene(), id, name, error);
		}

		// The scene that the reading tools read: that of the game that plays when the argument
		// "game" says so, otherwise the scene that is edited. Null, with @p error saying why,
		// when no game plays.
		Scene* ChooseScene(EditorLayer& editor, const Json& arguments, std::optional<McpToolResult>& error)
		{
			if (!arguments.value("game", false))
				return editor.GetScene()->GetScene().get();

			if (Game* game = editor.GetGame())
				return game->GetScene().get();
			error = McpToolResult::Error("No game plays to read the entities of: play_game starts one.");
			return nullptr;
		}

		// The names of the optional components that an entity has, in the order of
		// OptionalComponents.
		template<typename... Component>
		std::vector<std::string_view> GetComponentNames(ComponentGroup<Component...>, Entity entity)
		{
			std::vector<std::string_view> names;
			([&]()
			{
				if (entity.HasComponent<Component>())
					names.push_back(ComponentName<Component>);
			}(), ...);
			return names;
		}

		template<typename... Component>
		void RemoveComponents(ComponentGroup<Component...>, Entity entity, const std::set<std::string, std::less<>>& names)
		{
			([&]()
			{
				if (names.contains(ComponentName<Component>) && entity.HasComponent<Component>())
					entity.RemoveComponent<Component>();
			}(), ...);
		}

		// What get_entities and the tools that make and change entities give back of one.
		Json DescribeEntity(Entity entity)
		{
			Json json;
			json["id"] = GetID(entity);
			json["name"] = entity.GetName();
			json["active"] = entity.IsActive();
			const Entity parent = entity.GetParent();
			json["parent"] = parent ? GetID(parent) : Json(nullptr);
			json["index"] = entity.GetSiblingIndex();

			Json children = Json::array();
			for (size_t i = 0; i < entity.GetChildCount(); i++)
				children.push_back(GetID(entity.GetChild(i)));
			json["children"] = std::move(children);
			json["components"] = SceneSerializer::SerializeComponents(entity);
			return json;
		}

		// Whether the assets have a file at @p path. Files that other programs made are found
		// once the source looks again.
		bool IsAsset(EditorLayer& editor, std::string_view path)
		{
			const Ref<AssetSource>& source = editor.GetProject()->GetAssetSource();
			if (source->Exists(path))
				return true;

			AssetManager::Refresh();
			return source->Exists(path);
		}

		std::string JoinExtensions(std::span<const std::string_view> extensions)
		{
			std::string joined;
			for (std::string_view extension : extensions)
				joined += (joined.empty() ? "" : ", ") + std::string(extension);
			return joined;
		}

		// A member of a component that names an asset file of one kind.
		struct AssetMember
		{
			std::string_view Component;
			std::string_view Member;
			std::span<const std::string_view> Extensions;
			std::string_view Kind;
		};

		// Checks the argument 'components' of a call of @p tool: against the schemas of the
		// components, as the server checks the other arguments, and whether the files that it
		// names are among the assets and of their kinds. Returns why it cannot be used, or no
		// value.
		std::optional<std::string> CheckComponents(EditorLayer& editor, std::string_view tool, const Json& components)
		{
			// The schema of an object that holds the argument, so that messages name members
			// from the argument down.
			static const Json schema = []()
			{
				Json wrapper;
				wrapper["type"] = "object";
				wrapper["properties"][std::string(c_Components)] = ComponentSchemas::Get();
				return wrapper;
			}();

			Json arguments;
			arguments[std::string(c_Components)] = components;
			if (std::optional<std::string> problem = JsonSchema::Check(schema, arguments))
				return fmt::format("The arguments do not fit the tool '{0}': {1}.", tool, *problem);

			const AssetMember members[] = {
				{ ComponentName<SpriteRendererComponent>, "Texture", AssetFiles::TextureExtensions, "an image file" },
				{ ComponentName<SpriteRendererComponent>, "NormalMap", AssetFiles::TextureExtensions, "an image file" },
				{ ComponentName<TextComponent>, "Font", AssetFiles::FontExtensions, "a font file" },
				{ ComponentName<AudioSourceComponent>, "Clip", AssetFiles::AudioExtensions, "a sound file" },
				{ ComponentName<ScriptComponent>, "File", AssetFiles::ScriptExtensions, "a Python file" }
			};

			for (const AssetMember& member : members)
			{
				const Json* component = JsonUtils::FindObject(components, member.Component);
				const Json* path = component ? JsonUtils::Find(*component, member.Member) : nullptr;
				if (!path || path->get_ref<const std::string&>().empty())
					continue;

				const std::string& text = path->get_ref<const std::string&>();
				const std::string where = fmt::format("'{0}.{1}.{2}'", c_Components, member.Component, member.Member);
				if (!UI::HasExtension(text, member.Extensions))
					return fmt::format("{0} is '{1}', which is not {2} ({3}).", where, text, member.Kind, JoinExtensions(member.Extensions));
				if (!IsAsset(editor, text))
					return fmt::format("{0} is '{1}', which is not among the assets: list_files lists those there are.", where, text);
			}

			return std::nullopt;
		}

		std::string_view GetFieldTypeName(ScriptFieldType type)
		{
			for (const auto& [candidate, name] : ScriptFieldTypeNames)
			{
				if (candidate == type)
					return name;
			}
			return {};
		}

		// Checks the script of an entity whose Script component a call changed: the class that
		// it names has to be one that can be read, and the values of @p fields, which the call
		// gave, have to be for fields of the class, of their kinds, and name entities of the
		// scene. Returns why not, or no value. Without scripting there is no class to check
		// against.
		std::optional<std::string> CheckScript(Entity entity, const Json* fields)
		{
			if (!ScriptEngine::IsInitialized())
				return std::nullopt;

			const ScriptComponent& script = entity.GetComponent<ScriptComponent>();
			const bool hasFields = fields && !fields->empty();
			if (script.File.empty() || script.ClassName.empty())
			{
				if (hasFields)
					return fmt::format("'{0}.Script.Fields' holds values for fields of a class, but the script names no class: give its 'File' and 'Class' as well.", c_Components);
				return std::nullopt;
			}

			const std::optional<std::vector<ScriptField>> classFields = ScriptEngine::GetFields(script.File, script.ClassName);
			if (!classFields)
				return fmt::format("The class '{0}' of '{1}' cannot be read, for what the log below says: a script names a class derived from strata.Script at the top of its file, which has to run.", script.ClassName, script.File);
			if (!hasFields)
				return std::nullopt;

			for (auto it = fields->begin(); it != fields->end(); ++it)
			{
				const std::string& name = it.key();
				const std::string where = fmt::format("'{0}.Script.Fields.{1}'", c_Components, name);
				const auto field = std::find_if(classFields->begin(), classFields->end(), [&name](const ScriptField& candidate)
				{
					return candidate.Name == name;
				});
				if (field == classFields->end())
				{
					std::string known;
					for (const ScriptField& candidate : *classFields)
						known += fmt::format("{0}{1} ({2})", known.empty() ? "" : ", ", candidate.Name, GetFieldTypeName(candidate.Type));
					if (known.empty())
						return fmt::format("{0} is for a field that the class '{1}' does not have: it has none.", where, script.ClassName);
					return fmt::format("{0} is for a field that the class '{1}' does not have: its fields are {2}.", where, script.ClassName, known);
				}

				const ScriptFieldValue& value = script.Fields.at(name);
				const ScriptFieldType type = GetScriptFieldType(value);
				if (type != field->Type && !(type == ScriptFieldType::Int && field->Type == ScriptFieldType::Float))
					return fmt::format("{0} is of the type {1}, but the field '{2}' of '{3}' is of the type {4}.", where, GetFieldTypeName(type), name, script.ClassName, GetFieldTypeName(field->Type));

				if (type == ScriptFieldType::Entity)
				{
					const UUID target = std::get<UUID>(value);
					if (target.IsValid() && !entity.GetScene()->FindEntity(target))
						return fmt::format("{0} names the entity '{1}', which the scene does not have.", where, (uint64_t)target);
				}
			}

			return std::nullopt;
		}

		// Why a change could not be made: the reasons, one a line.
		McpToolResult Refuse(std::string_view what, const std::vector<std::string>& problems)
		{
			std::string message = std::string(what) + ", as these values cannot be used:";
			for (const std::string& problem : problems)
				message += "\n- " + problem;
			return McpToolResult::Error(message);
		}

		// Changes the name, the activity and the place of an entity as @p arguments say, and
		// reads the components into it. A @p parent that is no entity makes the entity a root;
		// it stays where it is in the world when it moves. Returns what could not be used; the
		// entity is to be brought back then.
		std::vector<std::string> ApplyArguments(Entity entity, const Json& arguments, const std::optional<Entity>& parent)
		{
			if (arguments.contains("name"))
				entity.SetName(arguments.at("name").get_ref<const std::string&>());
			if (arguments.contains("active"))
				entity.SetActive(arguments.at("active").get<bool>());
			if (parent)
				entity.SetParent(*parent, true);
			if (arguments.contains("index"))
				entity.SetSiblingIndex((size_t)arguments.at("index").get<uint64_t>());

			if (const Json* remove = JsonUtils::FindArray(arguments, "remove_components"))
			{
				std::set<std::string, std::less<>> names;
				for (const Json& name : *remove)
					names.insert(name.get<std::string>());
				RemoveComponents(OptionalComponents(), entity, names);
			}

			const Json* components = JsonUtils::FindObject(arguments, c_Components);
			if (!components)
				return {};

			std::vector<std::string> problems = SceneSerializer::DeserializeComponents(entity, *components, c_Components);
			if (problems.empty())
			{
				if (const Json* script = JsonUtils::FindObject(*components, ComponentName<ScriptComponent>))
				{
					if (std::optional<std::string> problem = CheckScript(entity, JsonUtils::FindObject(*script, "Fields")))
						problems.push_back(std::move(*problem));
				}
			}
			return problems;
		}

		McpToolResult ListEntities(Scene& scene, const Json& arguments)
		{
			const size_t offset = (size_t)arguments.value("offset", (uint64_t)0);
			const size_t limit = (size_t)arguments.value("limit", (uint64_t)100);

			// Names are found whatever the case of their letters.
			const auto toLower = [](std::string text)
			{
				std::transform(text.begin(), text.end(), text.begin(), [](char c)
				{
					return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
				});
				return text;
			};
			const std::string name = toLower(arguments.value("name", std::string()));
			const std::string component = arguments.value("component", std::string());

			// Every entity comes after its parent, whose depth is known by then.
			std::unordered_map<UUID, size_t> depths;
			Json entities = Json::array();
			size_t matching = 0;
			for (const Entity entity : scene.GetEntitiesInOrder())
			{
				const Entity parent = entity.GetParent();
				const size_t depth = parent ? depths.at(parent.GetUUID()) + 1 : 0;
				if (entity.GetChildCount() > 0)
					depths.emplace(entity.GetUUID(), depth);

				if (!name.empty() && toLower(entity.GetName()).find(name) == std::string::npos)
					continue;
				const std::vector<std::string_view> names = GetComponentNames(OptionalComponents(), entity);
				if (!component.empty() && std::find(names.begin(), names.end(), component) == names.end())
					continue;

				if (matching++ < offset || entities.size() == limit)
					continue;

				Json json;
				json["id"] = GetID(entity);
				json["name"] = entity.GetName();
				json["active"] = entity.IsActive();
				json["parent"] = parent ? GetID(parent) : Json(nullptr);
				json["depth"] = depth;
				Json& components = json["components"] = Json::array();
				for (std::string_view componentName : names)
					components.push_back(std::string(componentName));
				entities.push_back(std::move(json));
			}

			Json result;
			result["total"] = matching;
			result["entities"] = std::move(entities);
			const size_t next = offset + result["entities"].size();
			result["next_offset"] = next < matching ? Json(next) : Json(nullptr);
			return EditorAutomation::JsonResult(result);
		}

		McpToolResult GetEntities(Scene& scene, const Json& arguments)
		{
			Json entities = Json::array();
			const Json& ids = arguments.at("ids");
			for (size_t i = 0; i < ids.size(); i++)
			{
				std::string error;
				const Entity entity = FindEntity(scene, ids[i], fmt::format("ids[{0}]", i), error);
				if (!entity)
					return McpToolResult::Error(error);
				entities.push_back(DescribeEntity(entity));
			}

			Json result;
			result["entities"] = std::move(entities);
			return EditorAutomation::JsonResult(result);
		}

		McpToolResult CreateEntity(EditorLayer& editor, const Json& arguments)
		{
			EditorScene& scene = *editor.GetScene();
			std::string error;
			std::optional<Entity> parent;
			if (arguments.contains("parent"))
			{
				parent = FindEntity(scene, arguments.at("parent"), "parent", error);
				if (!*parent)
					return McpToolResult::Error(error);
			}
			if (const Json* components = JsonUtils::FindObject(arguments, c_Components))
			{
				if (std::optional<std::string> problem = CheckComponents(editor, "create_entity", *components))
					return McpToolResult::Error(*problem);
			}

			// The entity is made and changed before the step that records it, which is made
			// only once all went well.
			if (scene.IsChanging())
				scene.EndChange();

			// A new entity has the transform that it is given, relative to its parent.
			const Entity entity = scene.GetScene()->CreateEntity(arguments.value("name", std::string("Entity")));
			if (parent)
				entity.SetParent(*parent, false);
			const std::vector<std::string> problems = ApplyArguments(entity, arguments, std::nullopt);
			if (!problems.empty())
			{
				scene.GetScene()->DestroyEntity(entity);
				return Refuse("No entity was made", problems);
			}

			scene.BeginChange(fmt::format("Create {0}", entity.GetName()));
			scene.RecordCreated(entity);
			scene.EndChange();
			scene.SelectEntity(entity);
			return EditorAutomation::JsonResult(DescribeEntity(entity));
		}

		McpToolResult UpdateEntity(EditorLayer& editor, const Json& arguments)
		{
			EditorScene& scene = *editor.GetScene();
			std::string error;
			const Entity entity = FindEntity(scene, arguments.at("id"), "id", error);
			if (!entity)
				return McpToolResult::Error(error);

			// No value keeps the parent; no entity makes the entity a root.
			std::optional<Entity> parent;
			if (arguments.contains("parent") && !arguments.at("parent").is_null())
			{
				parent = FindEntity(scene, arguments.at("parent"), "parent", error);
				if (!*parent)
					return McpToolResult::Error(error);
				if (*parent == entity || parent->IsDescendantOf(entity))
					return McpToolResult::Error("'parent' is the entity itself or one below it: an entity cannot be put below itself.");
			}
			else if (arguments.contains("parent"))
			{
				parent = Entity();
			}

			if (const Json* components = JsonUtils::FindObject(arguments, c_Components))
			{
				if (std::optional<std::string> problem = CheckComponents(editor, "update_entity", *components))
					return McpToolResult::Error(*problem);

				if (const Json* remove = JsonUtils::FindArray(arguments, "remove_components"))
				{
					for (const Json& name : *remove)
					{
						if (components->contains(name.get<std::string>()))
							return McpToolResult::Error(fmt::format("'remove_components' names '{0}', which '{1}' gives as well: a component is either changed or removed.", name.get<std::string>(), c_Components));
					}
				}
			}

			// The entity is changed before the step that records it, which is made only once
			// all went well; otherwise it is brought back to where it was.
			if (scene.IsChanging())
				scene.EndChange();

			const EntitySnapshot before = EntitySnapshot::Capture(entity);
			const std::vector<std::string> problems = ApplyArguments(entity, arguments, parent);
			if (!problems.empty())
			{
				const EntityChange change{ before.ID, before, EntitySnapshot::Capture(entity) };
				ApplyEntityChanges(*scene.GetScene(), std::span<const EntityChange>(&change, 1), ChangeDirection::Undo);
				return Refuse("Nothing was changed", problems);
			}

			scene.BeginChange(fmt::format("Change {0}", before.Name));
			scene.Record(before);
			scene.EndChange();
			return EditorAutomation::JsonResult(DescribeEntity(entity));
		}

		McpToolResult DeleteEntities(EditorScene& scene, const Json& arguments)
		{
			// An entity that is named twice goes once, and counts once in the name of the step.
			std::vector<Entity> entities;
			std::unordered_set<UUID> named;
			const Json& ids = arguments.at("ids");
			for (size_t i = 0; i < ids.size(); i++)
			{
				std::string error;
				const Entity entity = FindEntity(scene, ids[i], fmt::format("ids[{0}]", i), error);
				if (!entity)
					return McpToolResult::Error(error);
				if (named.insert(entity.GetUUID()).second)
					entities.push_back(entity);
			}

			if (scene.IsChanging())
				scene.EndChange();

			Scene& target = *scene.GetScene();
			const size_t count = target.GetEntityCount();
			scene.BeginChange(entities.size() == 1 ? fmt::format("Delete {0}", entities[0].GetName()) : fmt::format("Delete {0} Entities", entities.size()));
			for (const Entity entity : entities)
				scene.RecordHierarchy(entity);
			// Entities below one that went are gone already.
			for (const Entity entity : entities)
			{
				if (entity.IsValid())
					target.DestroyEntity(entity);
			}
			scene.EndChange();

			Json result;
			result["deleted"] = count - target.GetEntityCount();
			return EditorAutomation::JsonResult(result);
		}

		McpToolResult InstantiatePrefab(EditorLayer& editor, const Json& arguments)
		{
			EditorScene& scene = *editor.GetScene();
			const std::string& path = arguments.at("path").get_ref<const std::string&>();
			if (!UI::HasExtension(path, AssetFiles::PrefabExtensions))
				return McpToolResult::Error(fmt::format("'path' is '{0}', which is not a prefab file ({1}).", path, JoinExtensions(AssetFiles::PrefabExtensions)));
			if (!IsAsset(editor, path))
				return McpToolResult::Error(fmt::format("There is no prefab file '{0}' in the assets.", path));

			std::string error;
			Entity parent;
			if (arguments.contains("parent"))
			{
				parent = FindEntity(scene, arguments.at("parent"), "parent", error);
				if (!parent)
					return McpToolResult::Error(error);
			}

			std::optional<glm::vec2> position;
			if (arguments.contains("position"))
			{
				position = JsonUtils::ToVec2(arguments.at("position"));
				if (!position)
					return McpToolResult::Error("'position' holds a number that is too large.");
			}

			const Entity instance = position ? scene.InstantiatePrefab(path, parent, *position) : scene.InstantiatePrefab(path, parent);
			if (!instance)
				return McpToolResult::Error(fmt::format("The prefab '{0}' could not be loaded.", path));
			return EditorAutomation::JsonResult(DescribeEntity(instance));
		}

		McpToolResult SavePrefab(EditorLayer& editor, const Json& arguments)
		{
			std::string error;
			const Entity entity = FindEntity(*editor.GetScene(), arguments.at("id"), "id", error);
			if (!entity)
				return McpToolResult::Error(error);

			const std::string& path = arguments.at("path").get_ref<const std::string&>();
			if (!UI::HasExtension(path, AssetFiles::PrefabExtensions))
				return McpToolResult::Error(fmt::format("'path' is '{0}', which is not the path of a prefab file: its name has to end in {1}.", path, JoinExtensions(AssetFiles::PrefabExtensions)));

			const Ref<Prefab> prefab = Prefab::Create(entity);
			const std::string text = prefab->Serialize();
			const std::string written = editor.WriteAssetFile(path, std::span<const uint8_t>((const uint8_t*)text.data(), text.size()));
			if (written.empty())
				return McpToolResult::Error(fmt::format("The prefab could not be written to '{0}'.", path));

			Json result;
			result["path"] = written;
			result["entities"] = prefab->GetEntityCount();
			return EditorAutomation::JsonResult(result);
		}

		// The names of the optional components, as the schema of an argument that takes one.
		Json GetOptionalNamesSchema(std::string_view description)
		{
			Json schema;
			schema["type"] = "string";
			schema["enum"] = ComponentSchemas::GetOptionalNames();
			schema["description"] = std::string(description);
			return schema;
		}

	}

	void EntityTools::Add(EditorAutomation& automation)
	{
		EditorLayer& editor = automation.GetEditor();

		automation.AddTool({
			.Name = "get_component_schemas",
			.Title = "Component schemas",
			.Description =
				"The JSON Schema of the components that entities can have, as create_entity and update_entity "
				"take them in 'components' and get_entities gives them back: an object with a member for each "
				"component, named after it, that holds the members of the component, with what each of them "
				"does. Every entity has a Transform; the others can be added and removed.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({ "type": "object", "additionalProperties": false })json"),
			.ReadOnly = true,
			.Call = [](const Json&)
			{
				return EditorAutomation::JsonResult(ComponentSchemas::Get());
			}
		});

		Json listSchema = EditorAutomation::ParseSchema(R"json({
			"type": "object",
			"properties": {
				"name": { "type": "string", "description": "Lists only the entities whose names contain this, whatever the case of the letters." },
				"offset": { "type": "integer", "minimum": 0, "description": "How many of the entities that match to pass over: the 'next_offset' of the call before." },
				"limit": { "type": "integer", "minimum": 1, "description": "How many entities to list at most. 100 without it." },
				"game": { "type": "boolean", "description": "Whether to list the entities of the game that plays rather than those of the scene that is edited. False without it." }
			},
			"additionalProperties": false
		})json");
		listSchema["properties"]["component"] = GetOptionalNamesSchema("Lists only the entities that have this component.");
		listSchema["properties"]["limit"]["maximum"] = MaxListedEntities;

		automation.AddTool({
			.Name = "list_entities",
			.Title = "List entities",
			.Description =
				"Lists the entities of the scene in the order of the hierarchy: each root followed by "
				"everything below it, every entity before its children, which are drawn in that order. Gives "
				"back 'entities', each with its 'id', 'name', whether it is 'active', the id of its 'parent' or "
				"null, its 'depth' in the hierarchy and the names of its 'components' but the Transform; how "
				"many entities match in all as 'total'; and the 'next_offset' to list the next ones from, or "
				"null after the last. With 'game', those of the game that plays instead, as they are now.",
			.InputSchema = std::move(listSchema),
			.ReadOnly = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;

				std::optional<McpToolResult> error;
				Scene* scene = ChooseScene(editor, arguments, error);
				if (!scene)
					return *error;
				return ListEntities(*scene, arguments);
			}
		});

		Json getSchema = EditorAutomation::ParseSchema(R"json({
			"type": "object",
			"properties": {
				"ids": { "type": "array", "items": { "type": "string" }, "minItems": 1, "description": "The ids of the entities." },
				"game": { "type": "boolean", "description": "Whether to read the entities of the game that plays rather than those of the scene that is edited. False without it." }
			},
			"required": [ "ids" ],
			"additionalProperties": false
		})json");
		getSchema["properties"]["ids"]["maxItems"] = MaxIDs;

		automation.AddTool({
			.Name = "get_entities",
			.Title = "Get entities",
			.Description =
				"Gives back 'entities', all there is to the entities with the given ids, in their order: the "
				"'id', 'name', whether it is 'active', the id of its 'parent' or null, its 'index' among its "
				"siblings, the ids of its 'children', and its 'components' as get_component_schemas describes "
				"them. With 'game', those of the game that plays instead, as they are now: a game plays a copy "
				"of the scene, whose entities have the ids of those of the scene that is edited.",
			.InputSchema = std::move(getSchema),
			.ReadOnly = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;

				std::optional<McpToolResult> error;
				Scene* scene = ChooseScene(editor, arguments, error);
				if (!scene)
					return *error;
				return GetEntities(*scene, arguments);
			}
		});

		automation.AddTool({
			.Name = "create_entity",
			.Title = "Create entity",
			.Description =
				"Makes an entity, the last root or the last child of 'parent' unless 'index' says where among "
				"its siblings, with the components that 'components' gives, and selects it. Its transform is "
				"relative to its parent. Members that 'components' leaves out have their defaults, and files "
				"that it names have to be among the assets. One step of the history; a call that cannot be "
				"carried out whole changes nothing and says why. Gives back what get_entities does of the "
				"entity.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"name": { "type": "string", "description": "The name of the entity, for people: names do not have to be unique. 'Entity' without it." },
					"parent": { "type": "string", "description": "The id of the entity that it is to be below." },
					"index": { "type": "integer", "minimum": 0, "description": "Its place among its siblings: 0 is the first. A place past the end is the end." },
					"active": { "type": "boolean", "description": "Whether it takes part in the scene. True without it." },
					"components": { "type": "object", "description": "Its components by their names, each an object of the members to set, such as { 'SpriteRenderer': { 'Color': [1, 0, 0, 1] } } with double quotes: see get_component_schemas." }
				},
				"additionalProperties": false
			})json"),
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return CreateEntity(editor, arguments);
			}
		});

		Json updateSchema = EditorAutomation::ParseSchema(R"json({
			"type": "object",
			"properties": {
				"id": { "type": "string", "description": "The id of the entity." },
				"name": { "type": "string", "description": "Its new name." },
				"active": { "type": "boolean", "description": "Whether it takes part in the scene." },
				"parent": { "type": [ "string", "null" ], "description": "The id of the entity to move it below, as its last child, or null to make it the last root. Naming the parent that it has already leaves it where it is among its siblings. It stays where it is in the world." },
				"index": { "type": "integer", "minimum": 0, "description": "Its place among its siblings, after it has moved: 0 is the first. A place past the end is the end." },
				"components": { "type": "object", "description": "Components to change or add by their names, each an object of the members to set, such as { 'Transform': { 'Translation': [0, 2, 0] } } with double quotes: see get_component_schemas. A component that the entity does not have is added with its defaults first." },
				"remove_components": { "type": "array", "description": "The names of components to remove. Those that the entity does not have are no matter." }
			},
			"required": [ "id" ],
			"additionalProperties": false
		})json");
		updateSchema["properties"]["remove_components"]["items"] = GetOptionalNamesSchema("The name of a component.");

		automation.AddTool({
			.Name = "update_entity",
			.Title = "Update entity",
			.Description =
				"Changes an entity: renames it, switches it on or off, moves it in the hierarchy, removes "
				"components and changes or adds others, in that order. Members of components that 'components' "
				"leaves out keep their values, and files that it names have to be among the assets. One step "
				"of the history; a call that cannot be carried out whole changes nothing and says why. Gives "
				"back what get_entities does of the entity.",
			.InputSchema = std::move(updateSchema),
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return UpdateEntity(editor, arguments);
			}
		});

		Json deleteSchema = EditorAutomation::ParseSchema(R"json({
			"type": "object",
			"properties": {
				"ids": { "type": "array", "items": { "type": "string" }, "minItems": 1, "description": "The ids of the entities." }
			},
			"required": [ "ids" ],
			"additionalProperties": false
		})json");
		deleteSchema["properties"]["ids"]["maxItems"] = MaxIDs;

		automation.AddTool({
			.Name = "delete_entities",
			.Title = "Delete entities",
			.Description =
				"Deletes entities with everything below them, in one step of the history, which undo brings "
				"back. Gives back how many entities were 'deleted' in all.",
			.InputSchema = std::move(deleteSchema),
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return DeleteEntities(*editor.GetScene(), arguments);
			}
		});

		automation.AddTool({
			.Name = "duplicate_entity",
			.Title = "Duplicate entity",
			.Description =
				"Copies an entity with everything below it, right after it among its siblings, and selects the "
				"copy. The copies have ids of their own, and fields of scripts that named entities which were "
				"copied along name the copies. One step of the history. Gives back what get_entities does of "
				"the copy.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"id": { "type": "string", "description": "The id of the entity." }
				},
				"required": [ "id" ],
				"additionalProperties": false
			})json"),
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;

				std::string message;
				const Entity entity = FindEntity(*editor.GetScene(), arguments.at("id"), "id", message);
				if (!entity)
					return McpToolResult::Error(message);
				return EditorAutomation::JsonResult(DescribeEntity(editor.GetScene()->DuplicateEntity(entity)));
			}
		});

		automation.AddTool({
			.Name = "select_entity",
			.Title = "Select entity",
			.Description =
				"Selects an entity, which the editor shows the properties and the handles of, or with null none. "
				"Selecting is no change of the scene. Gives back the id of the 'selected' entity, or null.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"id": { "type": [ "string", "null" ], "description": "The id of the entity, or null." }
				},
				"required": [ "id" ],
				"additionalProperties": false
			})json"),
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;

				EditorScene& scene = *editor.GetScene();
				Entity entity;
				if (!arguments.at("id").is_null())
				{
					std::string message;
					entity = FindEntity(scene, arguments.at("id"), "id", message);
					if (!entity)
						return McpToolResult::Error(message);
				}

				scene.SelectEntity(entity);
				Json result;
				result["selected"] = entity ? GetID(entity) : Json(nullptr);
				return EditorAutomation::JsonResult(result);
			}
		});

		automation.AddTool({
			.Name = "instantiate_prefab",
			.Title = "Instantiate prefab",
			.Description =
				"Puts a copy of a prefab into the scene, the last root or the last child of 'parent', and "
				"selects it. The copy is made of entities like any other, with ids of their own, which later "
				"changes of the prefab do not change. One step of the history. Gives back what get_entities "
				"does of the entity at the top of the copy.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"path": { "type": "string", "minLength": 1, "description": "Asset path of the prefab file, such as 'Prefabs/Enemy.stprefab'." },
					"parent": { "type": "string", "description": "The id of the entity that the copy is to be below." },
					"position": { "type": "array", "items": { "type": "number" }, "minItems": 2, "maxItems": 2, "description": "[x, y] of the translation of the copy, relative to its parent; the X and Y of the prefab without it." }
				},
				"required": [ "path" ],
				"additionalProperties": false
			})json"),
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return InstantiatePrefab(editor, arguments);
			}
		});

		automation.AddTool({
			.Name = "save_prefab",
			.Title = "Save prefab",
			.Description =
				"Saves an entity with everything below it as a prefab file at an asset path, in place of what "
				"the file held: a pattern that instantiate_prefab and scripts (strata.Scene.instantiate) make "
				"copies of. The entity stays as it is. Gives back the 'path' of the file and how many "
				"'entities' the prefab holds.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"id": { "type": "string", "description": "The id of the entity." },
					"path": { "type": "string", "minLength": 1, "description": "Asset path of the prefab file, such as 'Prefabs/Enemy.stprefab'." }
				},
				"required": [ "id", "path" ],
				"additionalProperties": false
			})json"),
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return SavePrefab(editor, arguments);
			}
		});
	}

}
