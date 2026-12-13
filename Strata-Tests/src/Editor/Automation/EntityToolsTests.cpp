#include "Editor/Automation/AutomationTestUtils.h"
#include "Editor/EditorTestUtils.h"
#include "Game/GameTestUtils.h"
#include "Scene/SceneTestUtils.h"
#include "Scripting/ScriptTestUtils.h"
#include "TestUtils.h"

#include <Editor/Automation/ComponentSchemas.h>
#include <Editor/Automation/EntityTools.h>
#include <Editor/EditorLayer.h>
#include <Editor/EditorScene.h>

#include <Strata/Core/Buffer.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::StartsWith;

namespace {

	using Names = std::vector<std::string>;

	std::string GetID(Entity entity)
	{
		return JsonUtils::FromUUID(entity.GetUUID()).get<std::string>();
	}

	// Arguments of a call from JSON text in which "$name" stands for the id of the entity
	// @p entity, and "$parent" for that of @p parent.
	Json Arguments(std::string text, const std::vector<std::pair<std::string, Entity>>& entities = {})
	{
		for (const auto& [name, entity] : entities)
		{
			const std::string placeholder = "$" + name;
			for (size_t at = text.find(placeholder); at != std::string::npos; at = text.find(placeholder))
				text.replace(at, placeholder.size(), GetID(entity));
		}
		return ParseJson(text);
	}

	// The names of the entities that a tool listed.
	Names GetListedNames(const Json& entities)
	{
		Names names;
		for (const Json& entity : entities)
			names.push_back(entity.at("name").get<std::string>());
		return names;
	}

	Names GetChildNames(Entity entity)
	{
		return GetNames(entity.GetChildren());
	}

	Names GetRootNames(Scene& scene)
	{
		return GetNames(scene.GetRootEntities());
	}

	// An image file among the assets of @p project, in folders that are made for it.
	void WriteImage(const Project& project, const std::string& path)
	{
		const Buffer encoded = Image(2, 2).EncodePNG();
		REQUIRE(FileSystem::WriteFileBinary(project.GetAssetDirectory() / FileSystem::ToPath(path), std::span<const uint8_t>(encoded.Data(), (size_t)encoded.Size())));
	}

	// All that an entity is but its children: what a change that is not made leaves as it was.
	Json Capture(Entity entity)
	{
		Json json;
		json["name"] = entity.GetName();
		json["active"] = entity.IsActive();
		json["parent"] = entity.GetParent() ? GetID(entity.GetParent()) : std::string();
		json["index"] = entity.GetSiblingIndex();
		json["components"] = SceneSerializer::SerializeComponents(entity);
		return json;
	}

}

TEST_CASE("Agents learn the schemas of the components", "[editor][automation][entity]")
{
	AutomationFixture fixture;
	CHECK(fixture.CallForJson("get_component_schemas") == ComponentSchemas::Get());
}

TEST_CASE("Agents list the entities of the scene", "[editor][automation][entity]")
{
	const Ref<Project> project = CreateTestProject("Automation-List-Entities");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	Scene& scene = *fixture.GetScene().GetScene();

	const Entity camera = scene.GetRootEntities().at(0);
	const Entity board = scene.CreateEntity("Board");
	const Entity first = scene.CreateEntity("Block 1");
	first.SetParent(board, false);
	first.AddComponent<SpriteRendererComponent>();
	first.AddComponent<BoxCollider2DComponent>();
	const Entity second = scene.CreateEntity("block 2");
	second.SetParent(board, false);
	second.AddComponent<SpriteRendererComponent>();
	second.SetActive(false);
	const Entity spark = scene.CreateEntity("Spark");
	spark.SetParent(second, false);
	spark.AddComponent<CircleRendererComponent>();

	// In the order of the hierarchy, each with its depth in it and its components but the
	// transform.
	Json listing = fixture.CallForJson("list_entities");
	CHECK(listing.at("total") == 5);
	CHECK(listing.at("next_offset").is_null());
	const Json& entities = listing.at("entities");
	CHECK(GetListedNames(entities) == Names{ "Main Camera", "Board", "Block 1", "block 2", "Spark" });
	CHECK(entities[0] == Arguments(R"json({ "id": "$camera", "name": "Main Camera", "active": true, "parent": null, "depth": 0, "components": [ "Camera" ] })json", { { "camera", camera } }));
	CHECK(entities[1] == Arguments(R"json({ "id": "$board", "name": "Board", "active": true, "parent": null, "depth": 0, "components": [] })json", { { "board", board } }));
	CHECK(entities[2] == Arguments(R"json({ "id": "$first", "name": "Block 1", "active": true, "parent": "$board", "depth": 1, "components": [ "SpriteRenderer", "BoxCollider2D" ] })json", { { "first", first }, { "board", board } }));
	CHECK(entities[3] == Arguments(R"json({ "id": "$second", "name": "block 2", "active": false, "parent": "$board", "depth": 1, "components": [ "SpriteRenderer" ] })json", { { "second", second }, { "board", board } }));
	CHECK(entities[4] == Arguments(R"json({ "id": "$spark", "name": "Spark", "active": true, "parent": "$second", "depth": 2, "components": [ "CircleRenderer" ] })json", { { "spark", spark }, { "second", second } }));

	// Those whose names hold a text, whatever its case, and those with a component.
	listing = fixture.CallForJson("list_entities", Arguments(R"json({ "name": "BLOCK" })json"));
	CHECK(GetListedNames(listing.at("entities")) == Names{ "Block 1", "block 2" });
	CHECK(listing.at("total") == 2);
	listing = fixture.CallForJson("list_entities", Arguments(R"json({ "component": "SpriteRenderer" })json"));
	CHECK(GetListedNames(listing.at("entities")) == Names{ "Block 1", "block 2" });
	listing = fixture.CallForJson("list_entities", Arguments(R"json({ "name": "block", "component": "BoxCollider2D" })json"));
	CHECK(GetListedNames(listing.at("entities")) == Names{ "Block 1" });
	listing = fixture.CallForJson("list_entities", Arguments(R"json({ "name": "Nothing" })json"));
	CHECK(listing == Arguments(R"json({ "total": 0, "entities": [], "next_offset": null })json"));

	// A few at a time.
	listing = fixture.CallForJson("list_entities", Arguments(R"json({ "offset": 1, "limit": 2 })json"));
	CHECK(GetListedNames(listing.at("entities")) == Names{ "Board", "Block 1" });
	CHECK(listing.at("total") == 5);
	CHECK(listing.at("next_offset") == 3);
	listing = fixture.CallForJson("list_entities", Arguments(R"json({ "offset": 3, "limit": 2 })json"));
	CHECK(GetListedNames(listing.at("entities")) == Names{ "block 2", "Spark" });
	CHECK(listing.at("next_offset").is_null());
	listing = fixture.CallForJson("list_entities", Arguments(R"json({ "offset": 9 })json"));
	CHECK(listing == Arguments(R"json({ "total": 5, "entities": [], "next_offset": null })json"));
	listing = fixture.CallForJson("list_entities", Arguments(R"json({ "component": "SpriteRenderer", "limit": 1 })json"));
	CHECK(GetListedNames(listing.at("entities")) == Names{ "Block 1" });
	CHECK(listing.at("total") == 2);
	CHECK(listing.at("next_offset") == 1);

	CHECK_THAT(fixture.CallForError("list_entities", Arguments(R"json({ "component": "Transform" })json")), StartsWith("The arguments do not fit the tool 'list_entities': 'component' has to be one of SpriteRenderer, CircleRenderer,"));
	CHECK(fixture.CallForError("list_entities", Arguments(R"json({ "limit": 0 })json")) == "The arguments do not fit the tool 'list_entities': 'limit' has to be at least 1.");
	CHECK(fixture.CallForError("list_entities", Arguments(R"json({ "limit": 501 })json")) == "The arguments do not fit the tool 'list_entities': 'limit' can be at most 500.");
	static_assert(EntityTools::MaxListedEntities == 500);
}

TEST_CASE("Agents get entities by their ids", "[editor][automation][entity]")
{
	const Ref<Project> project = CreateTestProject("Automation-Get-Entities");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	Scene& scene = *fixture.GetScene().GetScene();

	const Entity ship = scene.CreateEntity("Ship");
	ship.GetComponent<TransformComponent>().Translation = { 1.0f, 2.0f, 0.0f };
	ship.AddComponent<SpriteRendererComponent>().Color = { 1.0f, 0.0f, 0.0f, 1.0f };
	const Entity gun = scene.CreateEntity("Gun");
	gun.SetParent(ship, false);
	gun.SetActive(false);

	const Json result = fixture.CallForJson("get_entities", Arguments(R"json({ "ids": [ "$gun", "$ship" ] })json", { { "gun", gun }, { "ship", ship } }));
	REQUIRE(result.at("entities").size() == 2);
	Json expected = Arguments(R"json({ "id": "$gun", "name": "Gun", "active": false, "parent": "$ship", "index": 0, "children": [] })json", { { "gun", gun }, { "ship", ship } });
	expected["components"] = SceneSerializer::SerializeComponents(gun);
	CHECK(result.at("entities")[0] == expected);

	const Json& found = result.at("entities")[1];
	CHECK(found.at("id") == GetID(ship));
	CHECK(found.at("parent").is_null());
	CHECK(found.at("index") == 1);
	CHECK(found.at("children") == Arguments(R"json([ "$gun" ])json", { { "gun", gun } }));
	CHECK(found.at("components").at("Transform").at("Translation") == ParseJson("[1, 2, 0]"));
	CHECK(found.at("components").at("SpriteRenderer").at("Color") == ParseJson("[1, 0, 0, 1]"));
	CHECK(found.at("components") == SceneSerializer::SerializeComponents(ship));

	CHECK(fixture.CallForError("get_entities", Arguments(R"json({ "ids": [ "$ship", "123" ] })json", { { "ship", ship } })) == "'ids[1]' is '123', which is the id of no entity of the scene: list_entities gives the ids of those there are.");
	CHECK(fixture.CallForError("get_entities", Arguments(R"json({ "ids": [ "Ship" ] })json")) == "'ids[0]' is 'Ship', which is the id of no entity of the scene: list_entities gives the ids of those there are.");
	CHECK(fixture.CallForError("get_entities", Arguments(R"json({ "ids": [] })json")) == "The arguments do not fit the tool 'get_entities': 'ids' has to hold at least 1 item.");

	Json many;
	for (size_t i = 0; i <= EntityTools::MaxIDs; i++)
		many["ids"].push_back(GetID(ship));
	CHECK(fixture.CallForError("get_entities", many) == "The arguments do not fit the tool 'get_entities': 'ids' can hold at most 100 items.");
	static_assert(EntityTools::MaxIDs == 100);

	// An entity that is gone has no id any more.
	const std::string id = GetID(gun);
	scene.DestroyEntity(gun);
	CHECK(fixture.CallForError("get_entities", Arguments(R"json({ "ids": [ ")json" + id + R"json(" ] })json")) == "'ids[0]' is '" + id + "', which is the id of no entity of the scene: list_entities gives the ids of those there are.");
}

TEST_CASE("Agents create entities", "[editor][automation][entity]")
{
	const Ref<Project> project = CreateTestProject("Automation-Create");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorScene& editorScene = fixture.GetScene();
	Scene& scene = *editorScene.GetScene();

	const Json created = fixture.CallForJson("create_entity", Arguments(R"json({
		"name": "Ship",
		"components": {
			"Transform": { "Translation": [1, 2, 0], "Scale": [2, 1] },
			"SpriteRenderer": { "Color": [1, 0, 0, 1], "OrderInLayer": 3 },
			"Rigidbody2D": { "Type": "Dynamic", "GravityScale": 0 }
		}
	})json"));
	const Entity ship = fixture.FindEntity("Ship");
	CHECK(created.at("id") == GetID(ship));
	CHECK(created.at("parent").is_null());
	CHECK(created.at("index") == 1);
	CHECK(created.at("children") == Json::array());
	CHECK(created.at("components") == SceneSerializer::SerializeComponents(ship));
	CHECK(editorScene.GetSelectedEntity() == ship);
	CHECK(editorScene.GetUndoName() == "Create Ship");

	// What is given is set, and the rest has its defaults.
	TransformComponent transform;
	transform.Translation = { 1.0f, 2.0f, 0.0f };
	transform.Scale = { 2.0f, 1.0f };
	CHECK(ship.GetComponent<TransformComponent>() == transform);
	SpriteRendererComponent sprite;
	sprite.Color = { 1.0f, 0.0f, 0.0f, 1.0f };
	sprite.OrderInLayer = 3;
	CHECK(ship.GetComponent<SpriteRendererComponent>() == sprite);
	Rigidbody2DComponent body;
	body.Type = RigidbodyType::Dynamic;
	body.GravityScale = 0.0f;
	CHECK(ship.GetComponent<Rigidbody2DComponent>() == body);
	CHECK_FALSE(ship.HasComponent<CircleRendererComponent>());

	// Below a parent, at a place among its siblings, relative to it, and switched off.
	const Json gun = fixture.CallForJson("create_entity", Arguments(R"json({ "name": "Gun", "parent": "$ship", "components": { "Transform": { "Translation": [1, 0, 0] } } })json", { { "ship", ship } }));
	CHECK(gun.at("parent") == GetID(ship));
	CHECK(gun.at("index") == 0);
	const Json shield = fixture.CallForJson("create_entity", Arguments(R"json({ "name": "Shield", "parent": "$ship", "index": 0, "active": false })json", { { "ship", ship } }));
	CHECK(shield.at("index") == 0);
	CHECK(shield.at("active") == false);
	CHECK(GetChildNames(ship) == Names{ "Shield", "Gun" });
	CHECK(fixture.FindEntity("Gun").GetComponent<TransformComponent>().Translation == glm::vec3(1.0f, 0.0f, 0.0f));
	CHECK(fixture.FindEntity("Gun").GetWorldTransform()[3] == glm::vec4(3.0f, 2.0f, 0.0f, 1.0f));
	CHECK_FALSE(fixture.FindEntity("Shield").IsActive());

	// Without arguments, an entity like those of the menus.
	const Json plain = fixture.CallForJson("create_entity");
	CHECK(plain.at("name") == "Entity");
	CHECK(plain.at("active") == true);
	CHECK(plain.at("components") == ParseJson(R"json({ "Transform": { "Translation": [0, 0, 0], "Rotation": 0, "Scale": [1, 1] } })json"));
	CHECK(GetRootNames(scene) == Names{ "Main Camera", "Ship", "Entity" });

	// Each call is a step of its own.
	editorScene.Undo();
	CHECK(GetRootNames(scene) == Names{ "Main Camera", "Ship" });
	editorScene.Undo();
	CHECK(GetChildNames(ship) == Names{ "Gun" });
	editorScene.Undo();
	editorScene.Undo();
	CHECK(GetRootNames(scene) == Names{ "Main Camera" });
	editorScene.Redo();
	CHECK(fixture.FindEntity("Ship").GetComponent<SpriteRendererComponent>() == sprite);
}

TEST_CASE("Entities that agents create are made whole or not at all", "[editor][automation][entity]")
{
	const Ref<Project> project = CreateTestProject("Automation-Create-Refused");
	WriteImage(*project, "Textures/Ship.png");
	WriteProjectFile(*project, "Scripts/Ship.py", "import strata\n");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorScene& editorScene = fixture.GetScene();
	Scene& scene = *editorScene.GetScene();

	CHECK(fixture.CallForError("create_entity", Arguments(R"json({ "parent": "42" })json")) == "'parent' is '42', which is the id of no entity of the scene: list_entities gives the ids of those there are.");

	// What the schemas of the components refuse.
	CHECK(fixture.CallForError("create_entity", Arguments(R"json({ "components": { "SpriteRenderer": { "Color": [1, 0, 0] } } })json")) == "The arguments do not fit the tool 'create_entity': 'components.SpriteRenderer.Color' has to hold at least 4 items.");
	CHECK_THAT(fixture.CallForError("create_entity", Arguments(R"json({ "components": { "Sprite": {} } })json")), StartsWith("The arguments do not fit the tool 'create_entity': 'components.Sprite' is unknown: 'components' takes Transform, SpriteRenderer,"));
	CHECK(fixture.CallForError("create_entity", Arguments(R"json({ "components": { "Rigidbody2D": { "Type": "dynamic" } } })json")) == "The arguments do not fit the tool 'create_entity': 'components.Rigidbody2D.Type' has to be one of Static, Kinematic, Dynamic.");

	// Files that are not there, or not of their kind.
	CHECK(fixture.CallForError("create_entity", Arguments(R"json({ "components": { "SpriteRenderer": { "Texture": "Textures/Missing.png" } } })json")) == "'components.SpriteRenderer.Texture' is 'Textures/Missing.png', which is not among the assets: list_files lists those there are.");
	CHECK(fixture.CallForError("create_entity", Arguments(R"json({ "components": { "SpriteRenderer": { "NormalMap": "Scripts/Ship.py" } } })json")) == "'components.SpriteRenderer.NormalMap' is 'Scripts/Ship.py', which is not an image file (.png, .jpg, .jpeg, .bmp, .tga, .gif).");
	CHECK(fixture.CallForError("create_entity", Arguments(R"json({ "components": { "Text": { "Font": "Textures/Ship.png" } } })json")) == "'components.Text.Font' is 'Textures/Ship.png', which is not a font file (.ttf, .otf).");
	CHECK(fixture.CallForError("create_entity", Arguments(R"json({ "components": { "AudioSource": { "Clip": "Textures/Ship.png" } } })json")) == "'components.AudioSource.Clip' is 'Textures/Ship.png', which is not a sound file (.wav, .flac, .mp3, .ogg).");
	CHECK(fixture.CallForError("create_entity", Arguments(R"json({ "components": { "Script": { "File": "Scripts/Missing.py" } } })json")) == "'components.Script.File' is 'Scripts/Missing.py', which is not among the assets: list_files lists those there are.");
	CHECK(fixture.CallForError("create_entity", Arguments(R"json({ "components": { "Script": { "File": "Textures/Ship.png" } } })json")) == "'components.Script.File' is 'Textures/Ship.png', which is not a Python file (.py).");

	// Values that the schemas take, but the components cannot use: all of them are named.
	CHECK(fixture.CallForError("create_entity", Arguments(R"json({
		"name": "Eye",
		"components": {
			"Transform": { "Rotation": 1e39 },
			"SpriteRenderer": { "Color": [0, 1, 0, 1] },
			"Camera": { "OrthographicSize": 0, "NearClip": 5, "FarClip": 1 }
		}
	})json")) ==
		"No entity was made, as these values cannot be used:\n"
		"- components, Transform: 'Rotation' is 1e+39, not a number from -3.4028235e+38 to 3.4028235e+38\n"
		"- components, Camera: 'OrthographicSize' is 0, not a number greater than 0\n"
		"- components, Camera: 'NearClip' is 5, not a number smaller than 'FarClip'");

	// None of it left anything behind.
	CHECK(GetRootNames(scene) == Names{ "Main Camera" });
	CHECK_FALSE(editorScene.CanUndo());
	CHECK_FALSE(editorScene.GetSelectedEntity());

	// Files that are there, of their kind, are taken whatever the case of their paths.
	const Json created = fixture.CallForJson("create_entity", Arguments(R"json({ "components": { "SpriteRenderer": { "Texture": "textures/SHIP.png" } } })json"));
	CHECK(created.at("components").at("SpriteRenderer").at("Texture") == "textures/SHIP.png");
}

TEST_CASE("Agents change entities", "[editor][automation][entity]")
{
	const Ref<Project> project = CreateTestProject("Automation-Update");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorScene& editorScene = fixture.GetScene();
	Scene& scene = *editorScene.GetScene();

	fixture.CallForJson("create_entity", Arguments(R"json({
		"name": "Ship",
		"components": {
			"Transform": { "Translation": [1, 2, 0] },
			"SpriteRenderer": { "Color": [1, 0, 0, 1], "OrderInLayer": 3 },
			"BoxCollider2D": { "Size": [2, 2] }
		}
	})json"));
	const Entity ship = fixture.FindEntity("Ship");
	const Json before = Capture(ship);

	// Members that are not given keep their values; components that are not there are added.
	const Json changed = fixture.CallForJson("update_entity", Arguments(R"json({
		"id": "$ship",
		"name": "Hero",
		"active": false,
		"components": {
			"Transform": { "Rotation": 0.5 },
			"SpriteRenderer": { "Color": [0, 1, 0, 1] },
			"CircleCollider2D": { "Radius": 2 }
		},
		"remove_components": [ "BoxCollider2D", "AudioSource" ]
	})json", { { "ship", ship } }));
	CHECK(ship.GetName() == "Hero");
	CHECK_FALSE(ship.IsActive());
	CHECK(ship.GetComponent<TransformComponent>().Translation == glm::vec3(1.0f, 2.0f, 0.0f));
	CHECK(ship.GetComponent<TransformComponent>().Rotation == 0.5f);
	CHECK(ship.GetComponent<SpriteRendererComponent>().Color == glm::vec4(0.0f, 1.0f, 0.0f, 1.0f));
	CHECK(ship.GetComponent<SpriteRendererComponent>().OrderInLayer == 3);
	CircleCollider2DComponent circle;
	circle.Radius = 2.0f;
	CHECK(ship.GetComponent<CircleCollider2DComponent>() == circle);
	CHECK_FALSE(ship.HasComponent<BoxCollider2DComponent>());
	CHECK_FALSE(ship.HasComponent<AudioSourceComponent>());
	CHECK(changed == fixture.CallForJson("get_entities", Arguments(R"json({ "ids": [ "$ship" ] })json", { { "ship", ship } })).at("entities")[0]);

	// One step, which undo takes back whole.
	CHECK(editorScene.GetUndoName() == "Change Ship");
	editorScene.Undo();
	CHECK(Capture(fixture.FindEntity("Ship")) == before);
	editorScene.Redo();
	CHECK(fixture.FindEntity("Hero").GetComponent<CircleCollider2DComponent>() == circle);

	// Moved below another entity, it stays where it is in the world, at the place that it is
	// given among its siblings.
	const Json board = fixture.CallForJson("create_entity", Arguments(R"json({ "name": "Board", "components": { "Transform": { "Translation": [10, 0, 0] } } })json"));
	fixture.CallForJson("create_entity", Arguments(R"json({ "name": "Block", "parent": ")json" + board.at("id").get<std::string>() + R"json(" })json"));
	const Entity hero = fixture.FindEntity("Hero");
	Json moved = fixture.CallForJson("update_entity", Arguments(R"json({ "id": "$hero", "parent": ")json" + board.at("id").get<std::string>() + R"json(", "index": 0 })json", { { "hero", hero } }));
	CHECK(moved.at("parent") == board.at("id"));
	CHECK(moved.at("index") == 0);
	CHECK(GetChildNames(fixture.FindEntity("Board")) == Names{ "Hero", "Block" });
	CHECK(hero.GetComponent<TransformComponent>().Translation == glm::vec3(-9.0f, 2.0f, 0.0f));
	CHECK(hero.GetWorldTransform()[3] == glm::vec4(1.0f, 2.0f, 0.0f, 1.0f));
	CHECK(editorScene.GetUndoName() == "Change Hero");

	// A root again, where its transform puts it after the move.
	moved = fixture.CallForJson("update_entity", Arguments(R"json({ "id": "$hero", "parent": null, "components": { "Transform": { "Translation": [5, 5, 0] } } })json", { { "hero", hero } }));
	CHECK(moved.at("parent").is_null());
	CHECK(GetRootNames(scene) == Names{ "Main Camera", "Board", "Hero" });
	CHECK(hero.GetComponent<TransformComponent>().Translation == glm::vec3(5.0f, 5.0f, 0.0f));

	// Another place among the siblings it has.
	fixture.CallForJson("update_entity", Arguments(R"json({ "id": "$hero", "index": 0 })json", { { "hero", hero } }));
	CHECK(GetRootNames(scene) == Names{ "Hero", "Main Camera", "Board" });

	// Naming the parent that it has already leaves it where it is.
	fixture.CallForJson("update_entity", Arguments(R"json({ "id": "$hero", "parent": null })json", { { "hero", hero } }));
	CHECK(GetRootNames(scene) == Names{ "Hero", "Main Camera", "Board" });

	// A call that changes nothing makes no step.
	const std::string undoName(editorScene.GetUndoName());
	fixture.CallForJson("update_entity", Arguments(R"json({ "id": "$hero", "name": "Hero", "components": { "Transform": { "Translation": [5, 5, 0] } } })json", { { "hero", hero } }));
	editorScene.Undo();
	CHECK(GetRootNames(scene) == Names{ "Main Camera", "Board", "Hero" });
	CHECK(editorScene.GetRedoName() == undoName);
}

TEST_CASE("Changes that agents make to entities are made whole or not at all", "[editor][automation][entity]")
{
	const Ref<Project> project = CreateTestProject("Automation-Update-Refused");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorScene& editorScene = fixture.GetScene();

	fixture.CallForJson("create_entity", Arguments(R"json({ "name": "Board" })json"));
	fixture.CallForJson("create_entity", Arguments(R"json({
		"name": "Ship",
		"components": { "SpriteRenderer": { "Color": [1, 0, 0, 1] }, "BoxCollider2D": {} }
	})json"));
	const Entity board = fixture.FindEntity("Board");
	const Entity ship = fixture.FindEntity("Ship");
	fixture.CallForJson("create_entity", Arguments(R"json({ "name": "Gun", "parent": "$ship" })json", { { "ship", ship } }));
	const Entity gun = fixture.FindEntity("Gun");
	const Json before = Capture(ship);
	const std::string undoName(editorScene.GetUndoName());

	CHECK(fixture.CallForError("update_entity", Arguments(R"json({ "id": "5", "name": "Other" })json")) == "'id' is '5', which is the id of no entity of the scene: list_entities gives the ids of those there are.");
	CHECK(fixture.CallForError("update_entity", Arguments(R"json({ "id": "$ship", "parent": "5" })json", { { "ship", ship } })) == "'parent' is '5', which is the id of no entity of the scene: list_entities gives the ids of those there are.");
	CHECK(fixture.CallForError("update_entity", Arguments(R"json({ "id": "$ship", "parent": "$ship" })json", { { "ship", ship } })) == "'parent' is the entity itself or one below it: an entity cannot be put below itself.");
	CHECK(fixture.CallForError("update_entity", Arguments(R"json({ "id": "$ship", "parent": "$gun" })json", { { "ship", ship }, { "gun", gun } })) == "'parent' is the entity itself or one below it: an entity cannot be put below itself.");
	CHECK(fixture.CallForError("update_entity", Arguments(R"json({ "id": "$ship", "components": { "SpriteRenderer": {} }, "remove_components": [ "SpriteRenderer" ] })json", { { "ship", ship } })) == "'remove_components' names 'SpriteRenderer', which 'components' gives as well: a component is either changed or removed.");
	CHECK(fixture.CallForError("update_entity", Arguments(R"json({ "id": "$ship", "components": { "Light2D": { "Type": "Sun" } } })json", { { "ship", ship } })) == "The arguments do not fit the tool 'update_entity': 'components.Light2D.Type' has to be one of Point, Spot, Directional.");
	CHECK_THAT(fixture.CallForError("update_entity", Arguments(R"json({ "id": "$ship", "remove_components": [ "Transform" ] })json", { { "ship", ship } })), StartsWith("The arguments do not fit the tool 'update_entity': 'remove_components[0]' has to be one of SpriteRenderer,"));

	// Everything else that the call asks for is undone when a value cannot be used.
	CHECK(fixture.CallForError("update_entity", Arguments(R"json({
		"id": "$ship",
		"name": "Changed",
		"active": false,
		"parent": "$board",
		"index": 0,
		"remove_components": [ "BoxCollider2D" ],
		"components": {
			"SpriteRenderer": { "Color": [0, 0, 1, 1] },
			"Camera": { "OrthographicSize": -1 }
		}
	})json", { { "ship", ship }, { "board", board } })) ==
		"Nothing was changed, as these values cannot be used:\n"
		"- components, Camera: 'OrthographicSize' is -1, not a number greater than 0");

	const Entity unchanged = fixture.FindEntity("Ship");
	CHECK(Capture(unchanged) == before);
	CHECK(GetChildNames(unchanged) == Names{ "Gun" });
	CHECK(GetChildNames(board).empty());
	CHECK(editorScene.GetUndoName() == undoName);
	CHECK_FALSE(editorScene.CanRedo());
}

TEST_CASE("Agents delete entities", "[editor][automation][entity]")
{
	const Ref<Project> project = CreateTestProject("Automation-Delete");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorScene& editorScene = fixture.GetScene();
	Scene& scene = *editorScene.GetScene();

	const Entity a = scene.CreateEntity("A");
	const Entity b = scene.CreateEntity("B");
	scene.CreateEntity("B1").SetParent(b, false);
	const Entity c = scene.CreateEntity("C");
	scene.CreateEntity("D");
	const std::string idA = GetID(a);

	// Several in one step, which undo puts back where they were.
	CHECK(fixture.CallForJson("delete_entities", Arguments(R"json({ "ids": [ "$c", "$a" ] })json", { { "a", a }, { "c", c } })) == ParseJson(R"json({ "deleted": 2 })json"));
	CHECK(GetRootNames(scene) == Names{ "Main Camera", "B", "D" });
	CHECK(editorScene.GetUndoName() == "Delete 2 Entities");
	editorScene.Undo();
	CHECK(GetRootNames(scene) == Names{ "Main Camera", "A", "B", "C", "D" });
	CHECK(GetID(scene.GetRootEntities()[1]) == idA);

	// With everything below them, which they may name as well.
	const Entity restored = fixture.FindEntity("B");
	CHECK(fixture.CallForJson("delete_entities", Arguments(R"json({ "ids": [ "$b" ] })json", { { "b", restored } })) == ParseJson(R"json({ "deleted": 2 })json"));
	CHECK(editorScene.GetUndoName() == "Delete B");
	editorScene.Undo();
	CHECK(GetChildNames(fixture.FindEntity("B")) == Names{ "B1" });
	CHECK(fixture.CallForJson("delete_entities", Arguments(R"json({ "ids": [ "$child", "$b", "$b" ] })json", { { "b", fixture.FindEntity("B") }, { "child", fixture.FindEntity("B1") } })) == ParseJson(R"json({ "deleted": 2 })json"));
	CHECK(GetRootNames(scene) == Names{ "Main Camera", "A", "C", "D" });
	CHECK(editorScene.GetUndoName() == "Delete 2 Entities");
	editorScene.Undo();
	CHECK(fixture.CallForJson("delete_entities", Arguments(R"json({ "ids": [ "$c", "$c" ] })json", { { "c", fixture.FindEntity("C") } })) == ParseJson(R"json({ "deleted": 1 })json"));
	CHECK(editorScene.GetUndoName() == "Delete C");
	editorScene.Undo();
	CHECK(GetRootNames(scene) == Names{ "Main Camera", "A", "B", "C", "D" });
	CHECK(GetChildNames(fixture.FindEntity("B")) == Names{ "B1" });

	// Nothing goes when one of them is not there.
	CHECK(fixture.CallForError("delete_entities", Arguments(R"json({ "ids": [ "$a", "77" ] })json", { { "a", fixture.FindEntity("A") } })) == "'ids[1]' is '77', which is the id of no entity of the scene: list_entities gives the ids of those there are.");
	CHECK(scene.GetEntityCount() == 6);
}

TEST_CASE("Agents duplicate and select entities", "[editor][automation][entity]")
{
	const Ref<Project> project = CreateTestProject("Automation-Duplicate");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorScene& editorScene = fixture.GetScene();
	Scene& scene = *editorScene.GetScene();

	const Entity ship = scene.CreateEntity("Ship");
	scene.CreateEntity("Gun").SetParent(ship, false);
	scene.CreateEntity("Board");

	const Json copy = fixture.CallForJson("duplicate_entity", Arguments(R"json({ "id": "$ship" })json", { { "ship", ship } }));
	CHECK(copy.at("name") == "Ship");
	CHECK(copy.at("id") != GetID(ship));
	CHECK(copy.at("index") == 2);
	REQUIRE(copy.at("children").size() == 1);
	CHECK(copy.at("children")[0] != GetID(ship.GetChild(0)));
	CHECK(GetRootNames(scene) == Names{ "Main Camera", "Ship", "Ship", "Board" });
	CHECK(copy.at("id") == GetID(editorScene.GetSelectedEntity()));
	CHECK(editorScene.GetUndoName() == "Duplicate Ship");

	// Selecting is no change.
	CHECK(fixture.CallForJson("select_entity", Arguments(R"json({ "id": "$ship" })json", { { "ship", ship } })) == Arguments(R"json({ "selected": "$ship" })json", { { "ship", ship } }));
	CHECK(editorScene.GetSelectedEntity() == ship);
	CHECK(fixture.CallForJson("select_entity", Arguments(R"json({ "id": null })json")) == ParseJson(R"json({ "selected": null })json"));
	CHECK_FALSE(editorScene.GetSelectedEntity());
	CHECK(editorScene.GetUndoName() == "Duplicate Ship");

	CHECK(fixture.CallForError("duplicate_entity", Arguments(R"json({ "id": "9" })json")) == "'id' is '9', which is the id of no entity of the scene: list_entities gives the ids of those there are.");
	CHECK(fixture.CallForError("select_entity", Arguments(R"json({ "id": "9" })json")) == "'id' is '9', which is the id of no entity of the scene: list_entities gives the ids of those there are.");
	CHECK(fixture.CallForError("select_entity", Json::object()) == "The arguments do not fit the tool 'select_entity': 'id' is missing.");
	CHECK(scene.GetEntityCount() == 6);
}

TEST_CASE("The fields that agents give scripts fit their classes", "[editor][automation][entity][scripting]")
{
	const Ref<Project> project = CreateTestProject("Automation-Script-Fields");
	WriteProjectFile(*project, "Scripts/Ship.py", Dedent(R"py(
		from strata import Entity, Script

		class Ship(Script):
			speed: float = 2.0
			lives: int = 3
			target: Entity | None = None

		class Empty(Script):
			pass
	)py"));
	WriteProjectFile(*project, "Scripts/Broken.py", "class Broken(:\n");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorScene& editorScene = fixture.GetScene();
	const Entity camera = editorScene.GetScene()->GetRootEntities().at(0);

	// An Int does for a Float.
	fixture.CallForJson("create_entity", Arguments(R"json({
		"name": "Ship",
		"components": { "Script": { "File": "Scripts/Ship.py", "Class": "Ship", "Fields": { "speed": { "Type": "Int", "Value": 4 }, "lives": { "Type": "Int", "Value": 5 } } } }
	})json"));
	const Entity ship = fixture.FindEntity("Ship");
	CHECK(ship.GetComponent<ScriptComponent>().Fields == std::map<std::string, ScriptFieldValue>{ { "lives", (int64_t)5 }, { "speed", (int64_t)4 } });

	// Fields that name entities name those of the scene.
	fixture.CallForJson("update_entity", Arguments(R"json({ "id": "$ship", "components": { "Script": { "Fields": { "target": { "Type": "Entity", "Value": "$camera" } } } } })json", { { "ship", ship }, { "camera", camera } }));
	CHECK(ship.GetComponent<ScriptComponent>().Fields.at("target") == ScriptFieldValue(camera.GetUUID()));
	fixture.CallForJson("update_entity", Arguments(R"json({ "id": "$ship", "components": { "Script": { "Fields": { "target": { "Type": "Entity", "Value": null } } } } })json", { { "ship", ship } }));
	CHECK(ship.GetComponent<ScriptComponent>().Fields.at("target") == ScriptFieldValue(UUID::Null()));
	const Json before = Capture(ship);

	const auto refuse = [&](const std::string& fields)
	{
		return fixture.CallForError("update_entity", Arguments(R"json({ "id": "$ship", "components": { "Script": { "Fields": )json" + fields + " } } }", { { "ship", ship } }));
	};
	CHECK(refuse(R"json({ "target": { "Type": "Entity", "Value": "12345" } })json") == "Nothing was changed, as these values cannot be used:\n- 'components.Script.Fields.target' names the entity '12345', which the scene does not have.");
	CHECK(refuse(R"json({ "speeed": { "Type": "Float", "Value": 1 } })json") == "Nothing was changed, as these values cannot be used:\n- 'components.Script.Fields.speeed' is for a field that the class 'Ship' does not have: its fields are speed (Float), lives (Int), target (Entity).");
	CHECK(refuse(R"json({ "lives": { "Type": "Float", "Value": 1.5 } })json") == "Nothing was changed, as these values cannot be used:\n- 'components.Script.Fields.lives' is of the type Float, but the field 'lives' of 'Ship' is of the type Int.");
	CHECK(refuse(R"json({ "lives": { "Type": "Int", "Value": "many" } })json") == "Nothing was changed, as these values cannot be used:\n- components, Script: 'lives' is {\"Type\":\"Int\",\"Value\":\"many\"}, not an object with a 'Type' of Bool, Int, Float, String, Vec2, Vec3, Vec4 or Entity, and a 'Value' of that type");
	CHECK(Capture(ship) == before);

	// Classes that have no such fields, or cannot be read, or are not named at all.
	CHECK(fixture.CallForError("update_entity", Arguments(R"json({ "id": "$ship", "components": { "Script": { "Class": "Empty", "Fields": { "speed": { "Type": "Float", "Value": 1 } } } } })json", { { "ship", ship } })) ==
		"Nothing was changed, as these values cannot be used:\n- 'components.Script.Fields.speed' is for a field that the class 'Empty' does not have: it has none.");
	CHECK(fixture.CallForError("create_entity", Arguments(R"json({ "components": { "Script": { "Fields": { "speed": { "Type": "Float", "Value": 1 } } } } })json")) ==
		"No entity was made, as these values cannot be used:\n- 'components.Script.Fields' holds values for fields of a class, but the script names no class: give its 'File' and 'Class' as well.");

	fixture.ExpectErrors(1);
	const ToolResult broken = fixture.Call("create_entity", Arguments(R"json({ "components": { "Script": { "File": "Scripts/Broken.py", "Class": "Broken" } } })json"));
	REQUIRE(broken.IsError);
	REQUIRE(broken.Texts.size() == 2);
	CHECK(broken.Texts[0] == "No entity was made, as these values cannot be used:\n- The class 'Broken' of 'Scripts/Broken.py' cannot be read, for what the log below says: a script names a class derived from strata.Script at the top of its file, which has to run.");
	CHECK_THAT(broken.Texts[1], Catch::Matchers::ContainsSubstring("SyntaxError"));

	fixture.ExpectErrors(1);
	CHECK_THAT(fixture.CallForError("update_entity", Arguments(R"json({ "id": "$ship", "components": { "Script": { "Class": "Missing" } } })json", { { "ship", ship } })),
		StartsWith("Nothing was changed, as these values cannot be used:\n- The class 'Missing' of 'Scripts/Ship.py' cannot be read"));
	CHECK(Capture(ship) == before);
	CHECK(editorScene.GetScene()->GetEntityCount() == 2);

	// A script without a class yet is no script to check.
	fixture.CallForJson("create_entity", Arguments(R"json({ "name": "Later", "components": { "Script": { "File": "Scripts/Ship.py" } } })json"));
	CHECK(fixture.FindEntity("Later").GetComponent<ScriptComponent>().ClassName.empty());
}

TEST_CASE("Without scripting, the fields that agents give scripts are taken as they are", "[editor][automation][entity][scripting]")
{
	const Ref<Project> project = CreateTestProject("Automation-Script-Fields-Off");
	WriteProjectFile(*project, "Scripts/Broken.py", "class Broken(:\n");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() }, { 1280, 720 }, false);

	fixture.CallForJson("create_entity", Arguments(R"json({
		"name": "Ship",
		"components": { "Script": { "File": "Scripts/Broken.py", "Class": "Broken", "Fields": { "anything": { "Type": "String", "Value": "goes" } } } }
	})json"));
	CHECK(fixture.FindEntity("Ship").GetComponent<ScriptComponent>().Fields == std::map<std::string, ScriptFieldValue>{ { "anything", std::string("goes") } });
}

TEST_CASE("Agents make prefabs of entities and put copies of them into the scene", "[editor][automation][entity][prefab]")
{
	const Ref<Project> project = CreateTestProject("Automation-Prefabs");
	WriteProjectFile(*project, "Prefabs/Broken.stprefab", "{");
	WriteImage(*project, "Prefabs/Ship.png");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorScene& editorScene = fixture.GetScene();
	Scene& scene = *editorScene.GetScene();

	fixture.CallForJson("create_entity", Arguments(R"json({ "name": "Ship", "components": { "Transform": { "Translation": [3, 4, 0.5] }, "SpriteRenderer": {} } })json"));
	const Entity ship = fixture.FindEntity("Ship");
	fixture.CallForJson("create_entity", Arguments(R"json({ "name": "Gun", "parent": "$ship" })json", { { "ship", ship } }));

	CHECK(fixture.CallForJson("save_prefab", Arguments(R"json({ "id": "$ship", "path": "Prefabs/Ship.stprefab" })json", { { "ship", ship } })) == ParseJson(R"json({ "path": "Prefabs/Ship.stprefab", "entities": 2 })json"));
	CHECK(FileSystem::Exists(project->GetAssetDirectory() / "Prefabs" / "Ship.stprefab"));
	CHECK(editorScene.GetUndoName() == "Create Gun");

	// A copy with ids of its own, where the prefab has its root.
	Json copy = fixture.CallForJson("instantiate_prefab", Arguments(R"json({ "path": "prefabs/ship.stprefab" })json"));
	CHECK(copy.at("name") == "Ship");
	CHECK(copy.at("id") != GetID(ship));
	CHECK(copy.at("parent").is_null());
	CHECK(copy.at("children").size() == 1);
	CHECK(copy.at("components").at("Transform").at("Translation") == ParseJson("[3, 4, 0.5]"));
	CHECK(copy.at("id") == GetID(editorScene.GetSelectedEntity()));
	CHECK(editorScene.GetUndoName() == "Instantiate Ship");
	CHECK(GetRootNames(scene) == Names{ "Main Camera", "Ship", "Ship" });

	// Below a parent, at a place in its space.
	fixture.CallForJson("create_entity", Arguments(R"json({ "name": "Fleet", "components": { "Transform": { "Translation": [10, 0, 0] } } })json"));
	const Entity fleet = fixture.FindEntity("Fleet");
	copy = fixture.CallForJson("instantiate_prefab", Arguments(R"json({ "path": "Prefabs/Ship.stprefab", "parent": "$fleet", "position": [1, 2] })json", { { "fleet", fleet } }));
	CHECK(copy.at("parent") == GetID(fleet));
	CHECK(copy.at("components").at("Transform").at("Translation") == ParseJson("[1, 2, 0.5]"));
	copy = fixture.CallForJson("instantiate_prefab", Arguments(R"json({ "path": "Prefabs/Ship.stprefab", "parent": "$fleet" })json", { { "fleet", fleet } }));
	CHECK(copy.at("components").at("Transform").at("Translation") == ParseJson("[3, 4, 0.5]"));
	CHECK(GetChildNames(fleet) == Names{ "Ship", "Ship" });

	// Saved again, the prefab has the copies made from then on take on what changed.
	fixture.CallForJson("update_entity", Arguments(R"json({ "id": "$ship", "name": "Frigate" })json", { { "ship", ship } }));
	fixture.CallForJson("save_prefab", Arguments(R"json({ "id": "$ship", "path": "Prefabs/Ship.stprefab" })json", { { "ship", ship } }));
	copy = fixture.CallForJson("instantiate_prefab", Arguments(R"json({ "path": "Prefabs/Ship.stprefab", "position": [0, 0] })json"));
	CHECK(copy.at("name") == "Frigate");
	CHECK(copy.at("components").at("Transform").at("Translation") == ParseJson("[0, 0, 0.5]"));

	const size_t count = scene.GetEntityCount();
	CHECK(fixture.CallForError("save_prefab", Arguments(R"json({ "id": "$ship", "path": "Prefabs/Ship.prefab" })json", { { "ship", ship } })) == "'path' is 'Prefabs/Ship.prefab', which is not the path of a prefab file: its name has to end in .stprefab.");
	CHECK(fixture.CallForError("save_prefab", Arguments(R"json({ "id": "1", "path": "Prefabs/Ship.stprefab" })json")) == "'id' is '1', which is the id of no entity of the scene: list_entities gives the ids of those there are.");
	fixture.ExpectErrors(1);
	CHECK(fixture.CallForError("save_prefab", Arguments(R"json({ "id": "$ship", "path": "../Ship.stprefab" })json", { { "ship", ship } })) == "The prefab could not be written to '../Ship.stprefab'.");

	CHECK(fixture.CallForError("instantiate_prefab", Arguments(R"json({ "path": "Prefabs/Ship.png" })json")) == "'path' is 'Prefabs/Ship.png', which is not a prefab file (.stprefab).");
	CHECK(fixture.CallForError("instantiate_prefab", Arguments(R"json({ "path": "Prefabs/Missing.stprefab" })json")) == "There is no prefab file 'Prefabs/Missing.stprefab' in the assets.");
	CHECK(fixture.CallForError("instantiate_prefab", Arguments(R"json({ "path": "Prefabs/Ship.stprefab", "parent": "3" })json")) == "'parent' is '3', which is the id of no entity of the scene: list_entities gives the ids of those there are.");
	CHECK(fixture.CallForError("instantiate_prefab", Arguments(R"json({ "path": "Prefabs/Ship.stprefab", "position": [1e39, 0] })json")) == "'position' holds a number that is too large.");
	fixture.ExpectErrors(1);
	CHECK(fixture.CallForError("instantiate_prefab", Arguments(R"json({ "path": "Prefabs/Broken.stprefab" })json")) == "The prefab 'Prefabs/Broken.stprefab' could not be loaded.");
	CHECK(scene.GetEntityCount() == count);
}

TEST_CASE("Agents work with hierarchies deeper than the call stack", "[editor][automation][entity]")
{
	const Ref<Project> project = CreateTestProject("Automation-Deep");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorScene& editorScene = fixture.GetScene();
	Scene& scene = *editorScene.GetScene();

	Entity top = scene.CreateEntity("Top");
	Entity parent = top;
	for (size_t i = 1; i < SmallStackDepth; i++)
	{
		const Entity child = scene.CreateEntity("Level " + std::to_string(i));
		child.SetParent(parent, false);
		parent = child;
	}

	RunWithSmallStack([&]()
	{
		const Json listing = fixture.CallForJson("list_entities", Arguments(R"json({ "offset": )json" + std::to_string(SmallStackDepth) + " }"));
		REQUIRE(listing.at("entities").size() == 1);
		CHECK(listing.at("entities")[0].at("depth") == SmallStackDepth - 1);
		CHECK(listing.at("total") == SmallStackDepth + 1);

		CHECK(fixture.CallForJson("delete_entities", Arguments(R"json({ "ids": [ "$top" ] })json", { { "top", top } })).at("deleted") == SmallStackDepth);
		CHECK(scene.GetEntityCount() == 1);
		fixture.CallForJson("undo");
		CHECK(scene.GetEntityCount() == SmallStackDepth + 1);
	});
}
