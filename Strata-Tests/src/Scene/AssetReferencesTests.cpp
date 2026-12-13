#include "SceneTestUtils.h"
#include "TestUtils.h"

#include <Strata/Asset/AssetPath.h>
#include <Strata/Scene/AssetReferences.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>

#include <map>
#include <set>
#include <string>

using namespace Strata;
using namespace Strata::Tests;

TEST_CASE("Components refer to the folders and files that move where they are now", "[scene][assetreferences]")
{
	SpriteRendererComponent sprite;
	sprite.Texture = "Textures/Ships/Big.png";
	sprite.NormalMap = "Textures/Ships/Big.normal.png";
	CHECK(AssetReferences::Follow(sprite, "textures/ships", "Art/Vessels"));
	CHECK(sprite.Texture.GetPath() == "Art/Vessels/Big.png");
	CHECK(sprite.NormalMap.GetPath() == "Art/Vessels/Big.normal.png");
	CHECK_FALSE(AssetReferences::Follow(sprite, "Textures/Ships", "Art/Vessels"));

	// One reference of two.
	sprite.NormalMap = "Normals/Big.png";
	CHECK(AssetReferences::Follow(sprite, "Art/Vessels/Big.png", "Art/Vessels/Huge.png"));
	CHECK(sprite.Texture.GetPath() == "Art/Vessels/Huge.png");
	CHECK(sprite.NormalMap.GetPath() == "Normals/Big.png");
	CHECK(AssetReferences::Follow(sprite, "Normals", "Art/Normals"));
	CHECK(sprite.Texture.GetPath() == "Art/Vessels/Huge.png");
	CHECK(sprite.NormalMap.GetPath() == "Art/Normals/Big.png");

	TextComponent text;
	text.FontAsset = "Fonts/Title.ttf";
	CHECK(AssetReferences::Follow(text, "Fonts/Title.ttf", "Fonts/Heading.ttf"));
	CHECK(text.FontAsset.GetPath() == "Fonts/Heading.ttf");

	AudioSourceComponent source;
	source.Clip = "Audio/Theme.ogg";
	CHECK(AssetReferences::Follow(source, "Audio", "Sounds"));
	CHECK(source.Clip.GetPath() == "Sounds/Theme.ogg");

	// The fields of scripts hold values rather than references.
	ScriptComponent script;
	script.File = "Scripts/Player.py";
	script.ClassName = "Player";
	script.Fields["Next"] = std::string("Scripts/Enemy.py");
	CHECK(AssetReferences::Follow(script, "Scripts", "Code"));
	CHECK(script.File == "Code/Player.py");
	CHECK(script.ClassName == "Player");
	CHECK(script.Fields.at("Next") == ScriptFieldValue(std::string("Scripts/Enemy.py")));
}

TEST_CASE("References that a move does not touch stay as they are", "[scene][assetreferences]")
{
	SpriteRendererComponent sprite;
	CHECK_FALSE(AssetReferences::Follow(sprite, "Textures", "Art"));
	CHECK(sprite.Texture.GetPath().empty());
	CHECK(sprite.NormalMap.GetPath().empty());

	// A folder whose name begins alike, and a path that is not valid, which is kept as it is.
	sprite.Texture = "Textures2/Ship.png";
	sprite.NormalMap = "../Textures/Ship.png";
	CHECK_FALSE(AssetReferences::Follow(sprite, "Textures", "Art"));
	CHECK(sprite.Texture.GetPath() == "Textures2/Ship.png");
	CHECK(sprite.NormalMap.GetPath() == "../Textures/Ship.png");

	// Moves that cannot be.
	ScriptComponent script;
	script.File = "Scripts/Player.py";
	CHECK_FALSE(AssetReferences::Follow(script, "Scripts", "../Code"));
	CHECK_FALSE(AssetReferences::Follow(script, "", "Code"));
	CHECK_FALSE(AssetReferences::Follow(script, "Scripts/Player.py", "Code/Player?.py"));
	CHECK(script.File == "Scripts/Player.py");
}

TEST_CASE("Every reference of a component to a file follows the files", "[scene][assetreferences]")
{
	Scene scene;
	const Entity entity = CreateEntityWithEverything(scene, "Ship", 1);
	const Json components = SceneSerializer::SerializeComponents(entity);

	// The members that refer to files are those whose values name files with extensions in
	// folders, as the references of CreateEntityWithEverything do. What they are expected to
	// become is worked out from what the entity is written as, so that the members of new
	// components are tried as well.
	Json expected = components;
	std::map<std::string, std::set<std::string>> componentsByFolder;
	const Json members = components.flatten();
	for (auto member = members.begin(); member != members.end(); ++member)
	{
		if (!member->is_string())
			continue;

		const std::string path = member->get<std::string>();
		const size_t slash = path.find('/');
		if (slash == std::string::npos || AssetPath::Normalize(path) != path || AssetPath::GetExtension(path).empty())
			continue;

		const std::string folder = path.substr(0, slash);
		expected[Json::json_pointer(member.key())] = "Moved/" + path;
		// Pointers start with the name of the component: "/SpriteRenderer/Texture".
		componentsByFolder[folder].insert(member.key().substr(1, member.key().find('/', 1) - 1));
	}
	REQUIRE(componentsByFolder.size() >= 4);

	for (const auto& [folder, names] : componentsByFolder)
	{
		CAPTURE(folder);
		CHECK(AssetReferences::Follow(scene, folder, "Moved/" + folder) == names.size());
	}
	CHECK(SceneSerializer::SerializeComponents(entity) == expected);
}

TEST_CASE("The components of every entity of a scene follow the files", "[scene][assetreferences]")
{
	Scene scene;
	const Entity ship = scene.CreateEntity("Ship");
	ship.AddComponent<SpriteRendererComponent>().Texture = "Textures/Ship.png";
	const Entity wreck = scene.CreateEntity("Wreck");
	wreck.SetParent(ship, false);
	wreck.AddComponent<SpriteRendererComponent>().Texture = "Textures/Ship.png";
	wreck.AddComponent<TextComponent>().FontAsset = "Fonts/Title.ttf";
	const Entity hidden = scene.CreateEntity("Hidden");
	hidden.SetActive(false);
	hidden.AddComponent<ScriptComponent>().File = "Textures/Hide.py";
	const Entity rock = scene.CreateEntity("Rock");
	rock.AddComponent<SpriteRendererComponent>().Texture = "Rocks/Rock.png";

	CHECK(AssetReferences::Follow(scene, "Textures", "Art") == 3);
	CHECK(ship.GetComponent<SpriteRendererComponent>().Texture.GetPath() == "Art/Ship.png");
	CHECK(wreck.GetComponent<SpriteRendererComponent>().Texture.GetPath() == "Art/Ship.png");
	CHECK(wreck.GetComponent<TextComponent>().FontAsset.GetPath() == "Fonts/Title.ttf");
	CHECK(hidden.GetComponent<ScriptComponent>().File == "Art/Hide.py");
	CHECK(rock.GetComponent<SpriteRendererComponent>().Texture.GetPath() == "Rocks/Rock.png");
	CHECK(AssetReferences::Follow(scene, "Textures", "Art") == 0);
}
