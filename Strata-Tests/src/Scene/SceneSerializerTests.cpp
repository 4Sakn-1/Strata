#include "SceneTestUtils.h"
#include "TestUtils.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Scene/AssetReferences.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/SceneSerializer.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Names = std::vector<std::string>;

	// The name the scenes of these tests are read under: it is what warnings start with.
	constexpr std::string_view c_FileName = "Test.stscene";

	Ref<Scene> ReadScene(std::string_view text)
	{
		return SceneSerializer::Deserialize(text, c_FileName);
	}

	// Reads a scene file with one entity called "A" that has the given members besides.
	Ref<Scene> ReadEntity(const std::string& members)
	{
		return ReadScene("{ \"Entities\": [{ \"Name\": \"A\", " + members + " }] }");
	}

	Names GetAllNames(Scene& scene)
	{
		return GetNames(GetAllEntities(scene));
	}

	Json ParseOrFail(std::string_view text)
	{
		Json value;
		std::string error;
		REQUIRE(JsonUtils::Parse(text, value, error));
		return value;
	}

	// A file and the one warning that reading it gives.
	struct UnusableValue
	{
		std::string Text;
		std::string Warning;
	};

	// Reads every file of a list and checks that each is read, with its warning and nothing
	// else to complain about.
	void CheckWarnings(const std::vector<UnusableValue>& values)
	{
		for (const UnusableValue& value : values)
		{
			INFO("File: " << value.Text);

			const ScopedErrorCounter errors;
			const ScopedWarningCounter warnings;

			CHECK(ReadScene(value.Text) != nullptr);
			CHECK(warnings.GetWarningCount() == 1);
			CHECK(warnings.GetLastWarning() == value.Warning);
			CHECK(errors.GetErrorCount() == 0);
		}
	}

	// A file with one entity called "A" that has one member, and the warning about it.
	UnusableValue EntityValue(const std::string& member, const std::string& warning)
	{
		return { "{ \"Entities\": [{ \"Name\": \"A\", " + member + " }] }", "Test.stscene, entity 'A'" + warning + "; the default is used" };
	}

	// The same for a member of one of the components of that entity.
	UnusableValue ComponentValue(const std::string& component, const std::string& member, const std::string& warning)
	{
		return EntityValue("\"" + component + "\": { " + member + " }", ", " + component + ": " + warning);
	}

	// Creates an entity that has every component, each the way it starts out.
	void CreateEntityWithDefaults(Scene& scene, UUID uuid, std::string_view name)
	{
		const Entity entity = scene.CreateEntityWithUUID(uuid, name);
		entity.AddComponent<SpriteRendererComponent>();
		entity.AddComponent<CircleRendererComponent>();
		entity.AddComponent<TextComponent>();
		entity.AddComponent<CameraComponent>();
		entity.AddComponent<Light2DComponent>();
		entity.AddComponent<Rigidbody2DComponent>();
		entity.AddComponent<BoxCollider2DComponent>();
		entity.AddComponent<CircleCollider2DComponent>();
		entity.AddComponent<CapsuleCollider2DComponent>();
		entity.AddComponent<AudioSourceComponent>();
		entity.AddComponent<AudioListenerComponent>();
	}

	// The camera of the entity "A" of a scene. A copy: the scene may not outlive the call.
	CameraComponent ReadCamera(const Ref<Scene>& scene)
	{
		REQUIRE(scene);
		const Entity entity = scene->FindEntityByName("A");
		REQUIRE(entity.IsValid());
		return entity.GetComponent<CameraComponent>();
	}

	// A chain of entities, each the only child of the one before, one unit to its right.
	void CreateChain(Scene& scene, size_t length)
	{
		Entity bottom = scene.CreateEntity("Top");
		for (size_t i = 1; i < length; i++)
		{
			const Entity link = scene.CreateEntity("Link");
			link.GetComponent<TransformComponent>().Translation.x = 1.0f;
			link.SetParent(bottom, false);
			bottom = link;
		}

		bottom.SetName("Bottom");
	}

}

TEST_CASE("Scene files have a format that does not change by accident", "[scene][serializer]")
{
	Scene scene;

	SECTION("a scene without entities")
	{
		CHECK(SceneSerializer::Serialize(scene) ==
			"{\n"
			"  \"Version\": 1,\n"
			"  \"Lighting\": {\n"
			"    \"AmbientColor\": [1.0, 1.0, 1.0]\n"
			"  },\n"
			"  \"Entities\": []\n"
			"}\n");
	}

	SECTION("a scene with every component")
	{
		scene.SetAmbientColor({ 0.25f, 0.5f, 0.75f });

		const Entity camera = scene.CreateEntityWithUUID(UUID(1), "Camera");
		CameraComponent& cameraComponent = camera.AddComponent<CameraComponent>();
		cameraComponent.Camera.SetOrthographic(20.0f, -10.0f, 10.0f);
		cameraComponent.Primary = false;
		cameraComponent.BackgroundColor = { 0.0f, 0.25f, 0.5f, 1.0f };

		const Entity player = scene.CreateEntityWithUUID(UUID(2), "Player");
		TransformComponent& transform = player.GetComponent<TransformComponent>();
		transform.Translation = { 1.5f, -2.0f, 0.25f };
		transform.Rotation = 0.5f;
		transform.Scale = { 2.0f, 3.0f };

		SpriteRendererComponent& sprite = player.AddComponent<SpriteRendererComponent>();
		sprite.Color = { 1.0f, 0.5f, 0.25f, 0.75f };
		sprite.Texture = "Textures/Player.png";
		sprite.NormalMap = "Textures/Player.normal.png";
		sprite.UVMin = { 0.25f, 0.5f };
		sprite.UVMax = { 0.75f, 1.0f };
		sprite.Tiling = { 2.0f, 4.0f };
		sprite.PixelsPerUnit = 16.0f;
		sprite.FlipX = true;
		sprite.Lit = false;
		sprite.SortingLayer = 3;
		sprite.OrderInLayer = -7;

		// A field of every kind, which are listed by name. Numbers JSON cannot hold, and the
		// null identifier, are written as null.
		ScriptComponent& script = player.AddComponent<ScriptComponent>();
		script.File = "Scripts/Player.py";
		script.ClassName = "Player";
		script.Fields["Grounded"] = true;
		script.Fields["Lives"] = int64_t(-3);
		script.Fields["Speed"] = 2.5;
		script.Fields["Infinite"] = std::numeric_limits<double>::infinity();
		script.Fields["Title"] = std::string("Hero");
		script.Fields["Spawn"] = glm::vec2(1.5f, -2.0f);
		script.Fields["Tint"] = glm::vec3(1.0f, 0.5f, 0.25f);
		script.Fields["Glow"] = glm::vec4(0.0f, 0.25f, 0.5f, 1.0f);
		script.Fields["Target"] = UUID(4);
		script.Fields["Nobody"] = UUID::Null();

		// The largest identifier there is: it is why identifiers are written as text.
		const Entity label = scene.CreateEntityWithUUID(UUID(18446744073709551615ull), "Label");
		label.SetParent(player, false);
		label.SetActive(false);

		TextComponent& text = label.AddComponent<TextComponent>();
		text.TextString = "Score:\n\"100\"";
		text.FontAsset = "Fonts/Title.ttf";
		text.Color = { 0.5f, 0.5f, 0.5f, 1.0f };
		text.Kerning = 0.125f;
		text.LineSpacing = -0.25f;
		text.Alignment = TextAlignment::Center;
		text.VerticalAlignment = TextVerticalAlignment::Top;
		text.Visible = false;
		text.SortingLayer = 5;
		text.OrderInLayer = 1;

		const Entity lamp = scene.CreateEntityWithUUID(UUID(3), "Lamp");
		CircleRendererComponent& circle = lamp.AddComponent<CircleRendererComponent>();
		circle.Color = { 1.0f, 1.0f, 0.5f, 1.0f };
		circle.Thickness = 0.5f;
		circle.Fade = 0.125f;
		circle.Lit = true;
		circle.SortingLayer = -1;
		circle.OrderInLayer = 2;

		Light2DComponent& light = lamp.AddComponent<Light2DComponent>();
		light.Type = LightType::Spot;
		light.Color = { 1.0f, 0.75f, 0.5f };
		light.Intensity = 2.0f;
		light.Radius = 8.0f;
		light.Falloff = 1.5f;
		light.Height = 0.5f;
		light.InnerAngle = 0.25f;
		light.OuterAngle = 0.5f;
		light.Elevation = 0.75f;
		light.Enabled = false;

		const Entity crate = scene.CreateEntityWithUUID(UUID(4), "Crate");
		Rigidbody2DComponent& body = crate.AddComponent<Rigidbody2DComponent>();
		body.Type = RigidbodyType::Kinematic;
		body.LinearVelocity = { 1.5f, -2.0f };
		body.AngularVelocity = 0.25f;
		body.GravityScale = 0.5f;
		body.LinearDamping = 0.125f;
		body.AngularDamping = 0.75f;
		body.FixedRotation = true;
		body.AllowSleep = false;

		BoxCollider2DComponent& box = crate.AddComponent<BoxCollider2DComponent>();
		box.Offset = { 0.5f, 0.0f };
		box.Size = { 2.0f, 1.0f };
		box.Friction = 0.25f;
		box.Restitution = 0.5f;
		box.CollisionLayers = 4;

		// A part of the body of the crate. Its capsule is the way capsules start out.
		const Entity ball = scene.CreateEntityWithUUID(UUID(5), "Ball");
		ball.SetParent(crate, false);
		ball.AddComponent<CapsuleCollider2DComponent>();

		CircleCollider2DComponent& sensor = ball.AddComponent<CircleCollider2DComponent>();
		sensor.Offset = { 0.0f, 0.25f };
		sensor.Radius = 0.75f;
		sensor.IsTrigger = true;
		sensor.CollisionLayers = 0x80000000;
		sensor.CollisionMask = 6;

		// The crate rattles where it is, and the camera hears it.
		AudioSourceComponent& rattle = crate.AddComponent<AudioSourceComponent>();
		rattle.Clip = "Audio/Rattle.wav";
		rattle.Volume = 0.5f;
		rattle.Pitch = 1.25f;
		rattle.Loop = true;
		rattle.PlayOnStart = false;
		rattle.Spatial = true;
		rattle.MinDistance = 2.0f;
		rattle.MaxDistance = 12.5f;

		camera.AddComponent<AudioListenerComponent>().PanDistance = 6.0f;

		CHECK(SceneSerializer::Serialize(scene) ==
			"{\n"
			"  \"Version\": 1,\n"
			"  \"Lighting\": {\n"
			"    \"AmbientColor\": [0.25, 0.5, 0.75]\n"
			"  },\n"
			"  \"Entities\": [\n"
			"    {\n"
			"      \"ID\": \"1\",\n"
			"      \"Name\": \"Camera\",\n"
			"      \"Active\": true,\n"
			"      \"Transform\": {\n"
			"        \"Translation\": [0.0, 0.0, 0.0],\n"
			"        \"Rotation\": 0.0,\n"
			"        \"Scale\": [1.0, 1.0]\n"
			"      },\n"
			"      \"Camera\": {\n"
			"        \"Primary\": false,\n"
			"        \"OrthographicSize\": 20.0,\n"
			"        \"NearClip\": -10.0,\n"
			"        \"FarClip\": 10.0,\n"
			"        \"BackgroundColor\": [0.0, 0.25, 0.5, 1.0]\n"
			"      },\n"
			"      \"AudioListener\": {\n"
			"        \"PanDistance\": 6.0\n"
			"      }\n"
			"    },\n"
			"    {\n"
			"      \"ID\": \"2\",\n"
			"      \"Name\": \"Player\",\n"
			"      \"Active\": true,\n"
			"      \"Transform\": {\n"
			"        \"Translation\": [1.5, -2.0, 0.25],\n"
			"        \"Rotation\": 0.5,\n"
			"        \"Scale\": [2.0, 3.0]\n"
			"      },\n"
			"      \"SpriteRenderer\": {\n"
			"        \"Color\": [1.0, 0.5, 0.25, 0.75],\n"
			"        \"Texture\": \"Textures/Player.png\",\n"
			"        \"NormalMap\": \"Textures/Player.normal.png\",\n"
			"        \"UVMin\": [0.25, 0.5],\n"
			"        \"UVMax\": [0.75, 1.0],\n"
			"        \"Tiling\": [2.0, 4.0],\n"
			"        \"PixelsPerUnit\": 16.0,\n"
			"        \"FlipX\": true,\n"
			"        \"FlipY\": false,\n"
			"        \"Lit\": false,\n"
			"        \"Visible\": true,\n"
			"        \"SortingLayer\": 3,\n"
			"        \"OrderInLayer\": -7\n"
			"      },\n"
			"      \"Script\": {\n"
			"        \"File\": \"Scripts/Player.py\",\n"
			"        \"Class\": \"Player\",\n"
			"        \"Fields\": {\n"
			"          \"Glow\": {\n"
			"            \"Type\": \"Vec4\",\n"
			"            \"Value\": [0.0, 0.25, 0.5, 1.0]\n"
			"          },\n"
			"          \"Grounded\": {\n"
			"            \"Type\": \"Bool\",\n"
			"            \"Value\": true\n"
			"          },\n"
			"          \"Infinite\": {\n"
			"            \"Type\": \"Float\",\n"
			"            \"Value\": null\n"
			"          },\n"
			"          \"Lives\": {\n"
			"            \"Type\": \"Int\",\n"
			"            \"Value\": -3\n"
			"          },\n"
			"          \"Nobody\": {\n"
			"            \"Type\": \"Entity\",\n"
			"            \"Value\": null\n"
			"          },\n"
			"          \"Spawn\": {\n"
			"            \"Type\": \"Vec2\",\n"
			"            \"Value\": [1.5, -2.0]\n"
			"          },\n"
			"          \"Speed\": {\n"
			"            \"Type\": \"Float\",\n"
			"            \"Value\": 2.5\n"
			"          },\n"
			"          \"Target\": {\n"
			"            \"Type\": \"Entity\",\n"
			"            \"Value\": \"4\"\n"
			"          },\n"
			"          \"Tint\": {\n"
			"            \"Type\": \"Vec3\",\n"
			"            \"Value\": [1.0, 0.5, 0.25]\n"
			"          },\n"
			"          \"Title\": {\n"
			"            \"Type\": \"String\",\n"
			"            \"Value\": \"Hero\"\n"
			"          }\n"
			"        }\n"
			"      }\n"
			"    },\n"
			"    {\n"
			"      \"ID\": \"18446744073709551615\",\n"
			"      \"Name\": \"Label\",\n"
			"      \"Parent\": \"2\",\n"
			"      \"Active\": false,\n"
			"      \"Transform\": {\n"
			"        \"Translation\": [0.0, 0.0, 0.0],\n"
			"        \"Rotation\": 0.0,\n"
			"        \"Scale\": [1.0, 1.0]\n"
			"      },\n"
			"      \"Text\": {\n"
			"        \"Text\": \"Score:\\n\\\"100\\\"\",\n"
			"        \"Font\": \"Fonts/Title.ttf\",\n"
			"        \"Color\": [0.5, 0.5, 0.5, 1.0],\n"
			"        \"Kerning\": 0.125,\n"
			"        \"LineSpacing\": -0.25,\n"
			"        \"Alignment\": \"Center\",\n"
			"        \"VerticalAlignment\": \"Top\",\n"
			"        \"Visible\": false,\n"
			"        \"SortingLayer\": 5,\n"
			"        \"OrderInLayer\": 1\n"
			"      }\n"
			"    },\n"
			"    {\n"
			"      \"ID\": \"3\",\n"
			"      \"Name\": \"Lamp\",\n"
			"      \"Active\": true,\n"
			"      \"Transform\": {\n"
			"        \"Translation\": [0.0, 0.0, 0.0],\n"
			"        \"Rotation\": 0.0,\n"
			"        \"Scale\": [1.0, 1.0]\n"
			"      },\n"
			"      \"CircleRenderer\": {\n"
			"        \"Color\": [1.0, 1.0, 0.5, 1.0],\n"
			"        \"Thickness\": 0.5,\n"
			"        \"Fade\": 0.125,\n"
			"        \"Lit\": true,\n"
			"        \"Visible\": true,\n"
			"        \"SortingLayer\": -1,\n"
			"        \"OrderInLayer\": 2\n"
			"      },\n"
			"      \"Light2D\": {\n"
			"        \"Type\": \"Spot\",\n"
			"        \"Color\": [1.0, 0.75, 0.5],\n"
			"        \"Intensity\": 2.0,\n"
			"        \"Radius\": 8.0,\n"
			"        \"Falloff\": 1.5,\n"
			"        \"Height\": 0.5,\n"
			"        \"InnerAngle\": 0.25,\n"
			"        \"OuterAngle\": 0.5,\n"
			"        \"Elevation\": 0.75,\n"
			"        \"Enabled\": false\n"
			"      }\n"
			"    },\n"
			"    {\n"
			"      \"ID\": \"4\",\n"
			"      \"Name\": \"Crate\",\n"
			"      \"Active\": true,\n"
			"      \"Transform\": {\n"
			"        \"Translation\": [0.0, 0.0, 0.0],\n"
			"        \"Rotation\": 0.0,\n"
			"        \"Scale\": [1.0, 1.0]\n"
			"      },\n"
			"      \"Rigidbody2D\": {\n"
			"        \"Type\": \"Kinematic\",\n"
			"        \"LinearVelocity\": [1.5, -2.0],\n"
			"        \"AngularVelocity\": 0.25,\n"
			"        \"GravityScale\": 0.5,\n"
			"        \"LinearDamping\": 0.125,\n"
			"        \"AngularDamping\": 0.75,\n"
			"        \"FixedRotation\": true,\n"
			"        \"Bullet\": false,\n"
			"        \"AllowSleep\": false\n"
			"      },\n"
			"      \"BoxCollider2D\": {\n"
			"        \"Offset\": [0.5, 0.0],\n"
			"        \"Size\": [2.0, 1.0],\n"
			"        \"Density\": 1.0,\n"
			"        \"Friction\": 0.25,\n"
			"        \"Restitution\": 0.5,\n"
			"        \"IsTrigger\": false,\n"
			"        \"CollisionLayers\": 4,\n"
			"        \"CollisionMask\": 4294967295\n"
			"      },\n"
			"      \"AudioSource\": {\n"
			"        \"Clip\": \"Audio/Rattle.wav\",\n"
			"        \"Volume\": 0.5,\n"
			"        \"Pitch\": 1.25,\n"
			"        \"Loop\": true,\n"
			"        \"PlayOnStart\": false,\n"
			"        \"Spatial\": true,\n"
			"        \"MinDistance\": 2.0,\n"
			"        \"MaxDistance\": 12.5\n"
			"      }\n"
			"    },\n"
			"    {\n"
			"      \"ID\": \"5\",\n"
			"      \"Name\": \"Ball\",\n"
			"      \"Parent\": \"4\",\n"
			"      \"Active\": true,\n"
			"      \"Transform\": {\n"
			"        \"Translation\": [0.0, 0.0, 0.0],\n"
			"        \"Rotation\": 0.0,\n"
			"        \"Scale\": [1.0, 1.0]\n"
			"      },\n"
			"      \"CircleCollider2D\": {\n"
			"        \"Offset\": [0.0, 0.25],\n"
			"        \"Radius\": 0.75,\n"
			"        \"Density\": 1.0,\n"
			"        \"Friction\": 0.6,\n"
			"        \"Restitution\": 0.0,\n"
			"        \"IsTrigger\": true,\n"
			"        \"CollisionLayers\": 2147483648,\n"
			"        \"CollisionMask\": 6\n"
			"      },\n"
			"      \"CapsuleCollider2D\": {\n"
			"        \"Offset\": [0.0, 0.0],\n"
			"        \"Size\": [0.5, 1.0],\n"
			"        \"Density\": 1.0,\n"
			"        \"Friction\": 0.6,\n"
			"        \"Restitution\": 0.0,\n"
			"        \"IsTrigger\": false,\n"
			"        \"CollisionLayers\": 1,\n"
			"        \"CollisionMask\": 4294967295\n"
			"      }\n"
			"    }\n"
			"  ]\n"
			"}\n");
	}
}

TEST_CASE("Scenes survive saving and loading", "[scene][serializer]")
{
	Scene scene;
	scene.SetAmbientColor({ 0.25f, 0.5f, 0.75f });

	const Entity first = CreateEntityWithEverything(scene, "First", 1);
	const Entity second = CreateEntityWithEverything(scene, "Second", 2);
	const Entity child = CreateEntityWithEverything(scene, "Child", 3);
	const Entity grandchild = CreateEntityWithEverything(scene, "Grandchild", 4);
	const Entity plain = scene.CreateEntity("Plain");
	child.SetParent(first, false);
	grandchild.SetParent(child, false);
	plain.SetParent(first, false);
	second.SetSiblingIndex(0);

	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	const std::string text = SceneSerializer::Serialize(scene);
	const Ref<Scene> loaded = ReadScene(text);

	REQUIRE(loaded);
	CheckSameScene(*loaded, scene);
	CHECK(GetAllNames(*loaded) == Names{ "Second", "First", "Child", "Grandchild", "Plain" });
	CHECK(loaded->FindEntity(grandchild.GetUUID()).GetParent() == loaded->FindEntity(child.GetUUID()));

	// What was read is written the way it was.
	CHECK(SceneSerializer::Serialize(*loaded) == text);

	// Reading does not touch what was written from.
	CHECK(scene.GetEntityCount() == 5);
	CHECK(SceneSerializer::Serialize(scene) == text);

	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("Scene files list entities in the order of the hierarchy", "[scene][serializer]")
{
	// Created in an order that is not the one of the hierarchy.
	Scene scene;
	const Entity child = scene.CreateEntity("Child");
	const Entity last = scene.CreateEntity("Last");
	const Entity parent = scene.CreateEntity("Parent");
	const Entity first = scene.CreateEntity("First");
	child.SetParent(parent);
	last.SetSiblingIndex(2);
	first.SetSiblingIndex(0);

	Json root;
	std::string error;
	REQUIRE(JsonUtils::Parse(SceneSerializer::Serialize(scene), root, error));

	Names names;
	for (const Json& entity : root["Entities"])
		names.push_back(entity["Name"].get<std::string>());

	CHECK(names == Names{ "First", "Parent", "Child", "Last" });

	// Only an entity that has a parent names one.
	CHECK(root["Entities"][2]["Parent"].get<std::string>() == parent.GetUUID().ToString());
	CHECK_FALSE(root["Entities"][0].contains("Parent"));
	CHECK_FALSE(root["Entities"][1].contains("Parent"));
	CHECK_FALSE(root["Entities"][3].contains("Parent"));
}

TEST_CASE("Numbers of a scene are saved exactly", "[scene][serializer]")
{
	Scene scene;
	const Entity entity = scene.CreateEntity("Numbers");

	TransformComponent& transform = entity.GetComponent<TransformComponent>();
	transform.Translation = { std::numeric_limits<float>::max(), -std::numeric_limits<float>::denorm_min(), 1.0f / 3.0f };
	transform.Rotation = -0.0f;
	transform.Scale = { 0.1f, 123456.79f };

	SECTION("whatever they are")
	{
		const ScopedWarningCounter warnings;
		const Ref<Scene> loaded = ReadScene(SceneSerializer::Serialize(scene));
		REQUIRE(loaded);

		const Entity loadedEntity = loaded->FindEntity(entity.GetUUID());
		const TransformComponent& result = loadedEntity.GetComponent<TransformComponent>();
		CHECK(result.Translation == transform.Translation);
		CHECK(result.Rotation == 0.0f);
		CHECK(std::signbit(result.Rotation));
		CHECK(result.Scale == transform.Scale);
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("unless they are no numbers, which a file cannot hold")
	{
		transform.Rotation = std::numeric_limits<float>::quiet_NaN();
		transform.Scale.y = std::numeric_limits<float>::infinity();

		const std::string text = SceneSerializer::Serialize(scene);
		CHECK(text.find("\"Rotation\": null") != std::string::npos);

		// Read back, they are what a transform starts out with.
		const ScopedWarningCounter warnings;
		const Ref<Scene> loaded = ReadScene(text);
		REQUIRE(loaded);

		const Entity loadedEntity = loaded->FindEntity(entity.GetUUID());
		const TransformComponent& result = loadedEntity.GetComponent<TransformComponent>();
		CHECK(result.Translation == transform.Translation);
		CHECK(result.Rotation == 0.0f);
		CHECK(result.Scale == glm::vec2(1.0f, 1.0f));
		CHECK(warnings.GetWarningCount() == 2);
	}
}

TEST_CASE("Names and text of a scene can be in any language", "[scene][serializer]")
{
	// Greek, an emoji, quotes, a backslash, a tab and a line break.
	const std::string name = "\xCE\xA3\xCE\xBA\xCE\xB7\xCE\xBD\xCE\xAE \xF0\x9F\x9A\x80 \"quoted\" back\\slash";
	const std::string words = "First line\n\tSecond \xE2\x98\x85 line\r\n";

	Scene scene;
	const Entity entity = scene.CreateEntity(name);
	entity.AddComponent<TextComponent>().TextString = words;

	const ScopedWarningCounter warnings;
	const std::string text = SceneSerializer::Serialize(scene);
	const Ref<Scene> loaded = ReadScene(text);
	REQUIRE(loaded);

	const Entity result = loaded->FindEntityByName(name);
	REQUIRE(result.IsValid());
	CHECK(result.GetComponent<TextComponent>().TextString == words);
	CHECK(SceneSerializer::Serialize(*loaded) == text);
	CHECK(warnings.GetWarningCount() == 0);

	// Characters are written as they are, not as escape sequences.
	CHECK(text.find("\xCE\xA3\xCE\xBA\xCE\xB7\xCE\xBD\xCE\xAE \xF0\x9F\x9A\x80") != std::string::npos);
}

TEST_CASE("Scene files name assets by their paths", "[scene][serializer]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	const Ref<Scene> scene = ReadEntity(R"(
		"SpriteRenderer": { "Texture": "Textures\\Sprites\\..\\Player.png", "NormalMap": "../Outside.png" },
		"Text": { "Font": "" }
	)");
	REQUIRE(scene);

	const Entity entity = scene->FindEntityByName("A");
	REQUIRE(entity.IsValid());

	// A path is tidied up when it is read.
	const SpriteRendererComponent& sprite = entity.GetComponent<SpriteRendererComponent>();
	CHECK(sprite.Texture.GetPath() == "Textures/Player.png");
	CHECK(sprite.Texture.IsSet());

	// One that cannot be the path of an asset is kept as it is: saving the scene does not
	// lose what somebody wrote there.
	CHECK(sprite.NormalMap.GetPath() == "../Outside.png");
	CHECK(SceneSerializer::Serialize(*scene).find("\"NormalMap\": \"../Outside.png\"") != std::string::npos);

	CHECK_FALSE(entity.GetComponent<TextComponent>().FontAsset.IsSet());

	// Nothing is loaded by reading a scene, so nothing is missing yet.
	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("Scene files may leave things out", "[scene][serializer]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	SECTION("everything")
	{
		const Ref<Scene> scene = ReadScene("{}");
		REQUIRE(scene);
		CHECK(scene->GetEntityCount() == 0);
		CHECK(scene->GetAmbientColor() == glm::vec3(1.0f, 1.0f, 1.0f));
	}

	SECTION("everything about an entity")
	{
		const Ref<Scene> scene = ReadScene(R"({ "Version": 1, "Lighting": {}, "Entities": [{}, {}] })");
		REQUIRE(scene);
		REQUIRE(scene->GetEntityCount() == 2);

		const std::vector<Entity> entities = scene->GetRootEntities();
		REQUIRE(entities.size() == 2);
		for (const Entity entity : entities)
		{
			CHECK(entity.GetName() == "Entity");
			CHECK(entity.GetUUID().IsValid());
			CHECK(entity.IsActive());
			CHECK(entity.GetWorldTransform() == glm::mat4(1.0f));
			CHECK_FALSE(entity.HasComponent<SpriteRendererComponent>());
			CHECK_FALSE(entity.HasComponent<CameraComponent>());
		}

		CHECK((uint64_t)entities[0].GetUUID() != (uint64_t)entities[1].GetUUID());
	}

	SECTION("everything about a component")
	{
		const Ref<Scene> scene = ReadScene(R"({
			"Entities": [
				{
					"ID": "7",
					"Name": "A",
					"Transform": {},
					"SpriteRenderer": {},
					"CircleRenderer": {},
					"Text": {},
					"Camera": {},
					"Light2D": {},
					"Rigidbody2D": {},
					"BoxCollider2D": {},
					"CircleCollider2D": {},
					"CapsuleCollider2D": {},
					"AudioSource": {},
					"AudioListener": {}
				}
			]
		})");
		REQUIRE(scene);

		Scene expected;
		CreateEntityWithDefaults(expected, UUID(7), "A");
		CheckSameScene(*scene, expected);
	}

	SECTION("some of it")
	{
		const Ref<Scene> scene = ReadScene(R"({
			"Lighting": { "AmbientColor": [0.5, 0.25, 0] },
			"Entities": [
				{
					"Name": "Partial",
					"Active": false,
					"Transform": { "Rotation": 1.5 },
					"SpriteRenderer": { "SortingLayer": 2, "Lit": false },
					"Light2D": { "Type": "directional", "Intensity": 3 },
					"Text": { "Alignment": "RIGHT" }
				}
			]
		})");
		REQUIRE(scene);
		CHECK(scene->GetAmbientColor() == glm::vec3(0.5f, 0.25f, 0.0f));

		const Entity entity = scene->FindEntityByName("Partial");
		REQUIRE(entity.IsValid());
		CHECK_FALSE(entity.IsActive());

		const TransformComponent& transform = entity.GetComponent<TransformComponent>();
		CHECK(transform.Translation == glm::vec3(0.0f, 0.0f, 0.0f));
		CHECK(transform.Rotation == 1.5f);
		CHECK(transform.Scale == glm::vec2(1.0f, 1.0f));

		const SpriteRendererComponent& sprite = entity.GetComponent<SpriteRendererComponent>();
		CHECK(sprite.SortingLayer == 2);
		CHECK_FALSE(sprite.Lit);
		CHECK(sprite.Visible);
		CHECK(sprite.Color == glm::vec4(1.0f, 1.0f, 1.0f, 1.0f));

		// The names of enumerations are read whatever their case.
		const Light2DComponent& light = entity.GetComponent<Light2DComponent>();
		CHECK(light.Type == LightType::Directional);
		CHECK(light.Intensity == 3.0f);
		CHECK(light.Radius == Light2DComponent().Radius);
		CHECK(entity.GetComponent<TextComponent>().Alignment == TextAlignment::Right);

		CHECK_FALSE(entity.HasComponent<CircleRendererComponent>());
		CHECK_FALSE(entity.HasComponent<CameraComponent>());
	}

	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("Scene files may hold more than this build knows", "[scene][serializer]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	const Ref<Scene> scene = ReadScene(R"({
		"Version": 1,
		"Editor": { "Camera": [1, 2, 3] },
		"Lighting": { "AmbientColor": [0, 0, 0], "Fog": true },
		"Entities": [
			{
				"Name": "A",
				"Layer": "Enemies",
				"Rigidbody3D": { "Mass": 4 },
				"Transform": { "Translation": [1, 2, 3], "Pivot": [0, 0] },
				"SpriteRenderer": { "Material": "Shiny", "OrderInLayer": 4 }
			}
		]
	})");
	REQUIRE(scene);
	CHECK(scene->GetAmbientColor() == glm::vec3(0.0f, 0.0f, 0.0f));

	const Entity entity = scene->FindEntityByName("A");
	REQUIRE(entity.IsValid());
	CHECK(entity.GetComponent<TransformComponent>().Translation == glm::vec3(1.0f, 2.0f, 3.0f));
	CHECK(entity.GetComponent<SpriteRendererComponent>().OrderInLayer == 4);

	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("Scene files say which of their values cannot be used", "[scene][serializer]")
{
	SECTION("values of the scene")
	{
		CheckWarnings(
		{
			{ R"({ "Version": "1" })", "Test.stscene: 'Version' is \"1\", not a whole number; the default is used" },
			{ R"({ "Version": 1.5 })", "Test.stscene: 'Version' is 1.5, not a whole number; the default is used" },
			{ R"({ "Lighting": 5 })", "Test.stscene: 'Lighting' is 5, not an object; the default is used" },
			{ R"({ "Lighting": { "AmbientColor": [1, 2] } })", "Test.stscene: 'AmbientColor' is [1,2], not 3 numbers; the default is used" },
			{ R"({ "Lighting": { "AmbientColor": "white" } })", "Test.stscene: 'AmbientColor' is \"white\", not 3 numbers; the default is used" },
			{ R"({ "Entities": {} })", "Test.stscene: 'Entities' is {}, not an array; the default is used" },
			{ R"({ "Entities": [5] })", "Test.stscene: entry 1 of 'Entities' is not an object and is ignored" },
			{ R"({ "Entities": [{}, "two", {}] })", "Test.stscene: entry 2 of 'Entities' is not an object and is ignored" },
			{ R"({ "Entities": [{}, { "Name": 5 }] })", "Test.stscene, entry 2 of 'Entities': 'Name' is 5, not text; the default is used" },
		});
	}

	SECTION("values of an entity")
	{
		CheckWarnings(
		{
			EntityValue(R"("ID": 7)", ": 'ID' is 7, not an identifier"),
			EntityValue(R"("ID": "0")", ": 'ID' is \"0\", not an identifier"),
			EntityValue(R"("ID": "-5")", ": 'ID' is \"-5\", not an identifier"),
			EntityValue(R"("ID": "12abc")", ": 'ID' is \"12abc\", not an identifier"),
			EntityValue(R"("ID": " 12")", ": 'ID' is \" 12\", not an identifier"),
			EntityValue(R"("ID": "")", ": 'ID' is \"\", not an identifier"),
			EntityValue(R"("ID": "18446744073709551616")", ": 'ID' is \"18446744073709551616\", not an identifier"),
			EntityValue(R"("Parent": true)", ": 'Parent' is true, not an identifier"),
			EntityValue(R"("Parent": "0")", ": 'Parent' is \"0\", not an identifier"),
			EntityValue(R"("Active": "yes")", ": 'Active' is \"yes\", not true or false"),
			EntityValue(R"("Transform": [])", ": 'Transform' is [], not an object"),
			EntityValue(R"("SpriteRenderer": 1)", ": 'SpriteRenderer' is 1, not an object"),
			EntityValue(R"("CircleRenderer": "round")", ": 'CircleRenderer' is \"round\", not an object"),
			EntityValue(R"("Text": "Hello")", ": 'Text' is \"Hello\", not an object"),
			EntityValue(R"("Camera": true)", ": 'Camera' is true, not an object"),
			EntityValue(R"("Light2D": null)", ": 'Light2D' is null, not an object"),
			EntityValue(R"("Rigidbody2D": "Dynamic")", ": 'Rigidbody2D' is \"Dynamic\", not an object"),
			EntityValue(R"("BoxCollider2D": [1, 1])", ": 'BoxCollider2D' is [1,1], not an object"),
			EntityValue(R"("CircleCollider2D": 0.5)", ": 'CircleCollider2D' is 0.5, not an object"),
			EntityValue(R"("CapsuleCollider2D": false)", ": 'CapsuleCollider2D' is false, not an object"),
			EntityValue(R"("AudioSource": "Audio/Theme.ogg")", ": 'AudioSource' is \"Audio/Theme.ogg\", not an object"),
			EntityValue(R"("AudioListener": [])", ": 'AudioListener' is [], not an object"),
			EntityValue(R"("Script": "Scripts/Player.py")", ": 'Script' is \"Scripts/Player.py\", not an object"),
		});
	}

	SECTION("values of a component")
	{
		CheckWarnings(
		{
			ComponentValue("Transform", R"("Translation": [1, 2])", "'Translation' is [1,2], not 3 numbers"),
			ComponentValue("Transform", R"("Rotation": "90")", "'Rotation' is \"90\", not a number"),
			ComponentValue("Transform", R"("Scale": [1, 2, 3])", "'Scale' is [1,2,3], not 2 numbers"),

			ComponentValue("SpriteRenderer", R"("Color": "red")", "'Color' is \"red\", not 4 numbers"),
			ComponentValue("SpriteRenderer", R"("Texture": 5)", "'Texture' is 5, not text"),
			ComponentValue("SpriteRenderer", R"("NormalMap": [])", "'NormalMap' is [], not text"),
			ComponentValue("SpriteRenderer", R"("UVMin": 0)", "'UVMin' is 0, not 2 numbers"),
			ComponentValue("SpriteRenderer", R"("UVMax": [1])", "'UVMax' is [1], not 2 numbers"),
			ComponentValue("SpriteRenderer", R"("Tiling": [1, "2"])", "'Tiling' is [1,\"2\"], not 2 numbers"),
			ComponentValue("SpriteRenderer", R"("PixelsPerUnit": "16")", "'PixelsPerUnit' is \"16\", not a number"),
			ComponentValue("SpriteRenderer", R"("FlipX": 1)", "'FlipX' is 1, not true or false"),
			ComponentValue("SpriteRenderer", R"("FlipY": null)", "'FlipY' is null, not true or false"),
			ComponentValue("SpriteRenderer", R"("Lit": "no")", "'Lit' is \"no\", not true or false"),
			ComponentValue("SpriteRenderer", R"("Visible": 0)", "'Visible' is 0, not true or false"),
			ComponentValue("SpriteRenderer", R"("SortingLayer": 1.5)", "'SortingLayer' is 1.5, not a whole number"),
			ComponentValue("SpriteRenderer", R"("OrderInLayer": 3000000000)", "'OrderInLayer' is 3000000000, not a whole number"),

			ComponentValue("CircleRenderer", R"("Color": [1, 1, 1])", "'Color' is [1,1,1], not 4 numbers"),
			ComponentValue("CircleRenderer", R"("Thickness": true)", "'Thickness' is true, not a number"),
			ComponentValue("CircleRenderer", R"("Fade": "soft")", "'Fade' is \"soft\", not a number"),
			ComponentValue("CircleRenderer", R"("Lit": 0)", "'Lit' is 0, not true or false"),
			ComponentValue("CircleRenderer", R"("Visible": "yes")", "'Visible' is \"yes\", not true or false"),
			ComponentValue("CircleRenderer", R"("SortingLayer": "front")", "'SortingLayer' is \"front\", not a whole number"),
			ComponentValue("CircleRenderer", R"("OrderInLayer": [])", "'OrderInLayer' is [], not a whole number"),

			ComponentValue("Text", R"("Text": 5)", "'Text' is 5, not text"),
			ComponentValue("Text", R"("Font": false)", "'Font' is false, not text"),
			ComponentValue("Text", R"("Color": {})", "'Color' is {}, not 4 numbers"),
			ComponentValue("Text", R"("Kerning": [])", "'Kerning' is [], not a number"),
			ComponentValue("Text", R"("LineSpacing": {})", "'LineSpacing' is {}, not a number"),
			ComponentValue("Text", R"("Alignment": "Middle")", "'Alignment' is \"Middle\", not one of Left, Center, Right"),
			ComponentValue("Text", R"("Alignment": 1)", "'Alignment' is 1, not one of Left, Center, Right"),
			ComponentValue("Text", R"("VerticalAlignment": "Middle")", "'VerticalAlignment' is \"Middle\", not one of Top, Center, Bottom"),
			ComponentValue("Text", R"("Visible": 1)", "'Visible' is 1, not true or false"),
			ComponentValue("Text", R"("SortingLayer": null)", "'SortingLayer' is null, not a whole number"),
			ComponentValue("Text", R"("OrderInLayer": 0.5)", "'OrderInLayer' is 0.5, not a whole number"),

			ComponentValue("Camera", R"("Primary": "yes")", "'Primary' is \"yes\", not true or false"),
			ComponentValue("Camera", R"("BackgroundColor": [0, 0, 0])", "'BackgroundColor' is [0,0,0], not 4 numbers"),
			ComponentValue("Camera", R"("OrthographicSize": "big")", "'OrthographicSize' is \"big\", not a number"),
			ComponentValue("Camera", R"("OrthographicSize": 0)", "'OrthographicSize' is 0, not a number greater than 0"),
			ComponentValue("Camera", R"("OrthographicSize": -3.5)", "'OrthographicSize' is -3.5, not a number greater than 0"),
			ComponentValue("Camera", R"("NearClip": "near")", "'NearClip' is \"near\", not a number"),
			ComponentValue("Camera", R"("FarClip": "far")", "'FarClip' is \"far\", not a number"),
			ComponentValue("Camera", R"("NearClip": 2000)", "'NearClip' is 2000, not a number smaller than 'FarClip'"),
			ComponentValue("Camera", R"("FarClip": -2000)", "'FarClip' is -2000, not a number greater than 'NearClip'"),
			ComponentValue("Camera", R"("NearClip": 5, "FarClip": 5)", "'NearClip' is 5, not a number smaller than 'FarClip'"),

			ComponentValue("Light2D", R"("Type": "Area")", "'Type' is \"Area\", not one of Point, Spot, Directional"),
			ComponentValue("Light2D", R"("Type": 3)", "'Type' is 3, not one of Point, Spot, Directional"),
			ComponentValue("Light2D", R"("Color": [1, 1, 1, 1])", "'Color' is [1,1,1,1], not 3 numbers"),
			ComponentValue("Light2D", R"("Intensity": "bright")", "'Intensity' is \"bright\", not a number"),
			ComponentValue("Light2D", R"("Radius": null)", "'Radius' is null, not a number"),
			ComponentValue("Light2D", R"("Falloff": [])", "'Falloff' is [], not a number"),
			ComponentValue("Light2D", R"("Height": {})", "'Height' is {}, not a number"),
			ComponentValue("Light2D", R"("InnerAngle": "20")", "'InnerAngle' is \"20\", not a number"),
			ComponentValue("Light2D", R"("OuterAngle": true)", "'OuterAngle' is true, not a number"),
			ComponentValue("Light2D", R"("Elevation": "high")", "'Elevation' is \"high\", not a number"),
			ComponentValue("Light2D", R"("Enabled": 1)", "'Enabled' is 1, not true or false"),

			ComponentValue("Rigidbody2D", R"("Type": "Floating")", "'Type' is \"Floating\", not one of Static, Kinematic, Dynamic"),
			ComponentValue("Rigidbody2D", R"("Type": 2)", "'Type' is 2, not one of Static, Kinematic, Dynamic"),
			ComponentValue("Rigidbody2D", R"("LinearVelocity": [1, 2, 3])", "'LinearVelocity' is [1,2,3], not 2 numbers"),
			ComponentValue("Rigidbody2D", R"("AngularVelocity": "fast")", "'AngularVelocity' is \"fast\", not a number"),
			ComponentValue("Rigidbody2D", R"("GravityScale": null)", "'GravityScale' is null, not a number"),
			ComponentValue("Rigidbody2D", R"("LinearDamping": [])", "'LinearDamping' is [], not a number"),
			ComponentValue("Rigidbody2D", R"("AngularDamping": 1e300)", "'AngularDamping' is 1e+300, not a number from -3.4028235e+38 to 3.4028235e+38"),
			ComponentValue("Rigidbody2D", R"("FixedRotation": "yes")", "'FixedRotation' is \"yes\", not true or false"),
			ComponentValue("Rigidbody2D", R"("Bullet": 1)", "'Bullet' is 1, not true or false"),
			ComponentValue("Rigidbody2D", R"("AllowSleep": null)", "'AllowSleep' is null, not true or false"),

			ComponentValue("BoxCollider2D", R"("Offset": 0)", "'Offset' is 0, not 2 numbers"),
			ComponentValue("BoxCollider2D", R"("Size": [1])", "'Size' is [1], not 2 numbers"),
			ComponentValue("BoxCollider2D", R"("Density": "heavy")", "'Density' is \"heavy\", not a number"),
			ComponentValue("BoxCollider2D", R"("Friction": true)", "'Friction' is true, not a number"),
			ComponentValue("BoxCollider2D", R"("Restitution": {})", "'Restitution' is {}, not a number"),
			ComponentValue("BoxCollider2D", R"("IsTrigger": 0)", "'IsTrigger' is 0, not true or false"),
			ComponentValue("BoxCollider2D", R"("CollisionLayers": -1)", "'CollisionLayers' is -1, not a whole number from 0 to 4294967295"),
			ComponentValue("BoxCollider2D", R"("CollisionMask": 4294967296)", "'CollisionMask' is 4294967296, not a whole number from 0 to 4294967295"),

			ComponentValue("CircleCollider2D", R"("Offset": "middle")", "'Offset' is \"middle\", not 2 numbers"),
			ComponentValue("CircleCollider2D", R"("Radius": [0.5])", "'Radius' is [0.5], not a number"),
			ComponentValue("CircleCollider2D", R"("Density": null)", "'Density' is null, not a number"),
			ComponentValue("CircleCollider2D", R"("Friction": "rough")", "'Friction' is \"rough\", not a number"),
			ComponentValue("CircleCollider2D", R"("Restitution": [])", "'Restitution' is [], not a number"),
			ComponentValue("CircleCollider2D", R"("IsTrigger": "no")", "'IsTrigger' is \"no\", not true or false"),
			ComponentValue("CircleCollider2D", R"("CollisionLayers": 1.5)", "'CollisionLayers' is 1.5, not a whole number from 0 to 4294967295"),
			ComponentValue("CircleCollider2D", R"("CollisionMask": "all")", "'CollisionMask' is \"all\", not a whole number from 0 to 4294967295"),

			ComponentValue("CapsuleCollider2D", R"("Offset": [0, 0, 0])", "'Offset' is [0,0,0], not 2 numbers"),
			ComponentValue("CapsuleCollider2D", R"("Size": {})", "'Size' is {}, not 2 numbers"),
			ComponentValue("CapsuleCollider2D", R"("Density": false)", "'Density' is false, not a number"),
			ComponentValue("CapsuleCollider2D", R"("Friction": {})", "'Friction' is {}, not a number"),
			ComponentValue("CapsuleCollider2D", R"("Restitution": "bouncy")", "'Restitution' is \"bouncy\", not a number"),
			ComponentValue("CapsuleCollider2D", R"("IsTrigger": [])", "'IsTrigger' is [], not true or false"),
			ComponentValue("CapsuleCollider2D", R"("CollisionLayers": null)", "'CollisionLayers' is null, not a whole number from 0 to 4294967295"),
			ComponentValue("CapsuleCollider2D", R"("CollisionMask": true)", "'CollisionMask' is true, not a whole number from 0 to 4294967295"),

			ComponentValue("AudioSource", R"("Clip": 3)", "'Clip' is 3, not text"),
			ComponentValue("AudioSource", R"("Volume": "loud")", "'Volume' is \"loud\", not a number"),
			ComponentValue("AudioSource", R"("Volume": 1e39)", "'Volume' is 1e+39, not a number from -3.4028235e+38 to 3.4028235e+38"),
			ComponentValue("AudioSource", R"("Pitch": [2])", "'Pitch' is [2], not a number"),
			ComponentValue("AudioSource", R"("Loop": "always")", "'Loop' is \"always\", not true or false"),
			ComponentValue("AudioSource", R"("PlayOnStart": 1)", "'PlayOnStart' is 1, not true or false"),
			ComponentValue("AudioSource", R"("Spatial": null)", "'Spatial' is null, not true or false"),
			ComponentValue("AudioSource", R"("MinDistance": {})", "'MinDistance' is {}, not a number"),
			ComponentValue("AudioSource", R"("MaxDistance": "far")", "'MaxDistance' is \"far\", not a number"),

			ComponentValue("AudioListener", R"("PanDistance": false)", "'PanDistance' is false, not a number"),

			ComponentValue("Script", R"("File": 5)", "'File' is 5, not text"),
			ComponentValue("Script", R"("Class": [])", "'Class' is [], not text"),
			ComponentValue("Script", R"("Fields": [])", "'Fields' is [], not an object"),
		});
	}

	SECTION("values of the fields of a script")
	{
		const auto field = [](const std::string& value, const std::string& shown)
		{
			return ComponentValue("Script", R"("Fields": { "Speed": )" + value + " }",
				"'Speed' is " + shown + ", not an object with a 'Type' of Bool, Int, Float, String, Vec2, Vec3, Vec4 or Entity, and a 'Value' of that type");
		};

		CheckWarnings(
		{
			field("2.5", "2.5"),
			field(R"({ "Value": 2.5 })", R"({"Value":2.5})"),
			field(R"({ "Type": "Float" })", R"({"Type":"Float"})"),
			field(R"({ "Type": "Double", "Value": 2.5 })", R"({"Type":"Double","Value":2.5})"),
			field(R"({ "Type": 3, "Value": 2.5 })", R"({"Type":3,"Value":2.5})"),
			field(R"({ "Type": "Bool", "Value": 1 })", R"({"Type":"Bool","Value":1})"),
			field(R"({ "Type": "Int", "Value": 1.5 })", R"({"Type":"Int","Value":1.5})"),
			field(R"({ "Type": "Int", "Value": 9223372036854775808 })", R"({"Type":"Int","Value":9223372036854775808})"),
			field(R"({ "Type": "Float", "Value": "fast" })", R"({"Type":"Float","Value":"fast"})"),
			field(R"({ "Type": "Float", "Value": null })", R"({"Type":"Float","Value":null})"),
			field(R"({ "Type": "String", "Value": 5 })", R"({"Type":"String","Value":5})"),
			field(R"({ "Type": "Vec2", "Value": [1, 2, 3] })", R"({"Type":"Vec2","Value":[1,2,3]})"),
			field(R"({ "Type": "Vec3", "Value": [1, 2] })", R"({"Type":"Vec3","Value":[1,2]})"),
			field(R"({ "Type": "Vec4", "Value": "red" })", R"({"Type":"Vec4","Value":"red"})"),
			field(R"({ "Type": "Entity", "Value": "0" })", R"({"Type":"Entity","Value":"0"})"),
			field(R"({ "Type": "Entity", "Value": 12 })", R"({"Type":"Entity","Value":12})"),
		});
	}
}

TEST_CASE("Values of a scene file that cannot be used leave the defaults in place", "[scene][serializer]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	// Not one member of this entity has a value of the kind it takes.
	const Ref<Scene> scene = ReadScene(R"({
		"Lighting": { "AmbientColor": "bright" },
		"Entities": [
			{
				"ID": "7",
				"Name": "A",
				"Active": 1,
				"Transform": { "Translation": [1, 2], "Rotation": "90", "Scale": 2 },
				"SpriteRenderer": {
					"Color": "red", "Texture": 5, "NormalMap": [], "UVMin": 0, "UVMax": [1], "Tiling": [1, "2"],
					"PixelsPerUnit": "16", "FlipX": 1, "FlipY": null, "Lit": "no", "Visible": 0,
					"SortingLayer": 1.5, "OrderInLayer": 3000000000
				},
				"CircleRenderer": {
					"Color": [1, 1, 1], "Thickness": true, "Fade": "soft", "Lit": 0, "Visible": "yes",
					"SortingLayer": "front", "OrderInLayer": []
				},
				"Text": {
					"Text": 5, "Font": false, "Color": {}, "Kerning": [], "LineSpacing": {}, "Alignment": "Middle",
					"VerticalAlignment": "Low", "Visible": 1, "SortingLayer": null, "OrderInLayer": 0.5
				},
				"Camera": {
					"Primary": "yes", "OrthographicSize": "big", "NearClip": "near", "FarClip": "far",
					"BackgroundColor": [0, 0, 0]
				},
				"Light2D": {
					"Type": "Area", "Color": [1, 1, 1, 1], "Intensity": "bright", "Radius": null, "Falloff": [],
					"Height": {}, "InnerAngle": "20", "OuterAngle": true, "Elevation": "high", "Enabled": 1
				},
				"Rigidbody2D": {
					"Type": "Floating", "LinearVelocity": [1, 2, 3], "AngularVelocity": "fast", "GravityScale": null,
					"LinearDamping": [], "AngularDamping": 1e300, "FixedRotation": "yes", "Bullet": 1, "AllowSleep": null
				},
				"BoxCollider2D": {
					"Offset": 0, "Size": [1], "Density": "heavy", "Friction": true, "Restitution": {}, "IsTrigger": 0,
					"CollisionLayers": -1, "CollisionMask": 4294967296
				},
				"CircleCollider2D": {
					"Offset": "middle", "Radius": [0.5], "Density": null, "Friction": "rough", "Restitution": [],
					"IsTrigger": "no", "CollisionLayers": 1.5, "CollisionMask": "all"
				},
				"CapsuleCollider2D": {
					"Offset": [0, 0, 0], "Size": {}, "Density": false, "Friction": {}, "Restitution": "bouncy",
					"IsTrigger": [], "CollisionLayers": null, "CollisionMask": true
				},
				"AudioSource": {
					"Clip": [], "Volume": "loud", "Pitch": null, "Loop": 0, "PlayOnStart": "yes", "Spatial": [],
					"MinDistance": "near", "MaxDistance": -1e300
				},
				"AudioListener": { "PanDistance": "wide" }
			}
		]
	})");
	REQUIRE(scene);

	Scene expected;
	CreateEntityWithDefaults(expected, UUID(7), "A");
	CheckSameScene(*scene, expected);

	// One warning for every value: the ambient color, the activity, 3 of the transform and
	// 13, 7, 10, 5, 10, 9, 8, 8, 8, 8 and 1 of the components.
	CHECK(warnings.GetWarningCount() == 92);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("A component that is not an object is not added", "[scene][serializer]")
{
	const ScopedWarningCounter warnings;

	const Ref<Scene> scene = ReadEntity(R"("SpriteRenderer": [], "Camera": 5, "Transform": "here", "Light2D": {})");
	REQUIRE(scene);

	const Entity entity = scene->FindEntityByName("A");
	REQUIRE(entity.IsValid());
	CHECK_FALSE(entity.HasComponent<SpriteRendererComponent>());
	CHECK_FALSE(entity.HasComponent<CameraComponent>());
	CHECK(entity.HasComponent<Light2DComponent>());
	CHECK(entity.GetComponent<TransformComponent>().GetTransform() == glm::mat4(1.0f));
	CHECK(warnings.GetWarningCount() == 3);
}

TEST_CASE("Camera clip distances of a scene file have to be in order", "[scene][serializer]")
{
	const CameraComponent defaults;
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	SECTION("distances in order are taken as they are")
	{
		const CameraComponent camera = ReadCamera(ReadEntity(R"("Camera": { "NearClip": -5, "FarClip": 5 })"));
		CHECK(camera.Camera.GetNearClip() == -5.0f);
		CHECK(camera.Camera.GetFarClip() == 5.0f);
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("one distance is checked against the default of the other")
	{
		const CameraComponent tooNear = ReadCamera(ReadEntity(R"("Camera": { "NearClip": 2000 })"));
		CHECK(tooNear.Camera.GetNearClip() == defaults.Camera.GetNearClip());
		CHECK(tooNear.Camera.GetFarClip() == defaults.Camera.GetFarClip());
		CHECK(warnings.GetWarningCount() == 1);

		const CameraComponent tooFar = ReadCamera(ReadEntity(R"("Camera": { "FarClip": -2000 })"));
		CHECK(tooFar.Camera.GetNearClip() == defaults.Camera.GetNearClip());
		CHECK(tooFar.Camera.GetFarClip() == defaults.Camera.GetFarClip());
		CHECK(warnings.GetWarningCount() == 2);
	}

	SECTION("of two that are the wrong way round, the near one gives way")
	{
		const CameraComponent camera = ReadCamera(ReadEntity(R"("Camera": { "NearClip": 5, "FarClip": 2 })"));
		CHECK(camera.Camera.GetNearClip() == defaults.Camera.GetNearClip());
		CHECK(camera.Camera.GetFarClip() == 2.0f);
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(warnings.GetLastWarning() == "Test.stscene, entity 'A', Camera: 'NearClip' is 5, not a number smaller than 'FarClip'; the default is used");
	}

	SECTION("and the far one as well where that is not enough")
	{
		const CameraComponent camera = ReadCamera(ReadEntity(R"("Camera": { "NearClip": 3000, "FarClip": -3000 })"));
		CHECK(camera.Camera.GetNearClip() == defaults.Camera.GetNearClip());
		CHECK(camera.Camera.GetFarClip() == defaults.Camera.GetFarClip());
		CHECK(warnings.GetWarningCount() == 2);
		CHECK(warnings.GetLastWarning() == "Test.stscene, entity 'A', Camera: 'FarClip' is -3000, not a number greater than 'NearClip'; the default is used");
	}

	SECTION("a distance that is no number is named once")
	{
		const CameraComponent camera = ReadCamera(ReadEntity(R"("Camera": { "NearClip": "near", "FarClip": -2000 })"));
		CHECK(camera.Camera.GetNearClip() == defaults.Camera.GetNearClip());
		CHECK(camera.Camera.GetFarClip() == defaults.Camera.GetFarClip());
		CHECK(warnings.GetWarningCount() == 2);
		CHECK(warnings.GetLastWarning() == "Test.stscene, entity 'A', Camera: 'FarClip' is -2000, not a number greater than 'NearClip'; the default is used");
	}

	SECTION("a size that is none leaves the size alone")
	{
		const CameraComponent camera = ReadCamera(ReadEntity(R"("Camera": { "OrthographicSize": 0, "FarClip": 50 })"));
		CHECK(camera.Camera.GetOrthographicSize() == defaults.Camera.GetOrthographicSize());
		CHECK(camera.Camera.GetFarClip() == 50.0f);
		CHECK(warnings.GetWarningCount() == 1);
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Entities of a scene file get an identifier when they have none of their own", "[scene][serializer]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	SECTION("entities without an identifier")
	{
		const Ref<Scene> scene = ReadScene(R"({ "Entities": [{ "Name": "A" }, { "Name": "B" }, { "Name": "C", "ID": "5" }] })");
		REQUIRE(scene);
		REQUIRE(scene->GetEntityCount() == 3);

		const UUID a = scene->FindEntityByName("A").GetUUID();
		const UUID b = scene->FindEntityByName("B").GetUUID();
		CHECK(a.IsValid());
		CHECK(b.IsValid());
		CHECK((uint64_t)a != (uint64_t)b);
		CHECK((uint64_t)a != 5);
		CHECK((uint64_t)b != 5);
		CHECK(scene->FindEntity(UUID(5)).GetName() == "C");
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("entities with the identifier of an earlier one")
	{
		const Ref<Scene> scene = ReadScene(R"({
			"Entities": [
				{ "Name": "First", "ID": "5" },
				{ "Name": "Second", "ID": "5" },
				{ "Name": "Child", "ID": "6", "Parent": "5" },
				{ "Name": "Third", "ID": "5" }
			]
		})");
		REQUIRE(scene);
		REQUIRE(scene->GetEntityCount() == 4);

		// The first one keeps the identifier, and with it what refers to it.
		const Entity first = scene->FindEntity(UUID(5));
		CHECK(first.GetName() == "First");
		CHECK(scene->FindEntityByName("Child").GetParent() == first);

		const Entity second = scene->FindEntityByName("Second");
		const Entity third = scene->FindEntityByName("Third");
		CHECK(second.GetUUID().IsValid());
		CHECK(third.GetUUID().IsValid());
		CHECK((uint64_t)second.GetUUID() != 5);
		CHECK((uint64_t)third.GetUUID() != 5);
		CHECK((uint64_t)second.GetUUID() != (uint64_t)third.GetUUID());
		CHECK(second.GetChildCount() == 0);
		CHECK(GetAllNames(*scene) == Names{ "First", "Child", "Second", "Third" });

		CHECK(warnings.GetWarningCount() == 2);
		CHECK(warnings.GetLastWarning() == "Test.stscene: the identifier 5 belongs to more than one entity; 'Third' gets a new one");
	}

	SECTION("entities with something else for an identifier")
	{
		const Ref<Scene> scene = ReadScene(R"({ "Entities": [{ "Name": "A", "ID": 12 }, { "Name": "B", "ID": "0" }] })");
		REQUIRE(scene);
		REQUIRE(scene->GetEntityCount() == 2);
		CHECK(scene->FindEntityByName("A").GetUUID().IsValid());
		CHECK(scene->FindEntityByName("B").GetUUID().IsValid());
		CHECK_FALSE(scene->FindEntity(UUID(12)).IsValid());
		CHECK(warnings.GetWarningCount() == 2);
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Entities of a scene file can come in any order", "[scene][serializer]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	// Children before their parents, and the children of one entity apart.
	const Ref<Scene> scene = ReadScene(R"({
		"Entities": [
			{ "Name": "Child", "ID": "2", "Parent": "1" },
			{ "Name": "Root", "ID": "3" },
			{ "Name": "Grandchild", "ID": "4", "Parent": "2" },
			{ "Name": "Parent", "ID": "1" },
			{ "Name": "Sibling", "ID": "5", "Parent": "1" }
		]
	})");
	REQUIRE(scene);

	// Roots are in the order of the file, and so are the children of each entity.
	CHECK(GetNames(scene->GetRootEntities()) == Names{ "Root", "Parent" });
	CHECK(GetNames(scene->FindEntity(UUID(1)).GetChildren()) == Names{ "Child", "Sibling" });
	CHECK(GetNames(scene->FindEntity(UUID(2)).GetChildren()) == Names{ "Grandchild" });
	CHECK(GetAllNames(*scene) == Names{ "Root", "Parent", "Child", "Grandchild", "Sibling" });

	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("Entities of a scene file with a parent that cannot be one are left without", "[scene][serializer]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	SECTION("a parent that is not in the file")
	{
		const Ref<Scene> scene = ReadScene(R"({
			"Entities": [
				{ "Name": "Root", "ID": "1" },
				{ "Name": "Orphan", "ID": "2", "Parent": "99" },
				{ "Name": "Child", "ID": "3", "Parent": "2" }
			]
		})");
		REQUIRE(scene);

		CHECK(GetNames(scene->GetRootEntities()) == Names{ "Root", "Orphan" });
		CHECK(GetAllNames(*scene) == Names{ "Root", "Orphan", "Child" });
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(warnings.GetLastWarning() == "Test.stscene: 'Orphan' names the parent 99, which no entity of the file has; it is left without a parent");
	}

	SECTION("an entity that names itself")
	{
		const Ref<Scene> scene = ReadScene(R"({
			"Entities": [
				{ "Name": "Selfish", "ID": "2", "Parent": "2" },
				{ "Name": "Child", "ID": "3", "Parent": "2" }
			]
		})");
		REQUIRE(scene);

		CHECK(GetNames(scene->GetRootEntities()) == Names{ "Selfish" });
		CHECK(GetNames(scene->FindEntity(UUID(2)).GetChildren()) == Names{ "Child" });
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(warnings.GetLastWarning() == "Test.stscene: 'Selfish' is its own parent, directly or through others; it is left without a parent");
	}

	SECTION("two entities that name each other")
	{
		// The tail hangs on the second of the two: the search for the loop starts there.
		const Ref<Scene> scene = ReadScene(R"({
			"Entities": [
				{ "Name": "Tail", "ID": "3", "Parent": "2" },
				{ "Name": "A", "ID": "1", "Parent": "2" },
				{ "Name": "B", "ID": "2", "Parent": "1" },
				{ "Name": "Root", "ID": "4" }
			]
		})");
		REQUIRE(scene);
		REQUIRE(scene->GetEntityCount() == 4);

		// The loop is opened at the entity that comes first in the file. Everything else
		// stays where the file has it.
		CHECK(GetNames(scene->GetRootEntities()) == Names{ "A", "Root" });
		CHECK(GetAllNames(*scene) == Names{ "A", "B", "Tail", "Root" });
		CHECK(scene->FindEntity(UUID(2)).GetParent() == scene->FindEntity(UUID(1)));
		CHECK(scene->FindEntity(UUID(3)).GetParent() == scene->FindEntity(UUID(2)));
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(warnings.GetLastWarning() == "Test.stscene: 'A' is its own parent, directly or through others; it is left without a parent");
	}

	SECTION("three entities in a ring")
	{
		const Ref<Scene> scene = ReadScene(R"({
			"Entities": [
				{ "Name": "Before", "ID": "9" },
				{ "Name": "X", "ID": "1", "Parent": "3" },
				{ "Name": "Between", "ID": "8" },
				{ "Name": "Y", "ID": "2", "Parent": "1" },
				{ "Name": "Z", "ID": "3", "Parent": "2" }
			]
		})");
		REQUIRE(scene);

		// The entity that is left without a parent takes its place among the roots where
		// the file has it.
		CHECK(GetNames(scene->GetRootEntities()) == Names{ "Before", "X", "Between" });
		CHECK(GetAllNames(*scene) == Names{ "Before", "X", "Y", "Z", "Between" });
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(warnings.GetLastWarning() == "Test.stscene: 'X' is its own parent, directly or through others; it is left without a parent");
	}

	SECTION("several loops")
	{
		const Ref<Scene> scene = ReadScene(R"({
			"Entities": [
				{ "Name": "P", "ID": "1", "Parent": "2" },
				{ "Name": "Q", "ID": "2", "Parent": "1" },
				{ "Name": "R", "ID": "3", "Parent": "4" },
				{ "Name": "S", "ID": "4", "Parent": "3" }
			]
		})");
		REQUIRE(scene);

		CHECK(GetNames(scene->GetRootEntities()) == Names{ "P", "R" });
		CHECK(GetAllNames(*scene) == Names{ "P", "Q", "R", "S" });
		CHECK(warnings.GetWarningCount() == 2);
		CHECK(warnings.GetLastWarning() == "Test.stscene: 'R' is its own parent, directly or through others; it is left without a parent");
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scene files that cannot be used are refused", "[scene][serializer]")
{
	const ScopedErrorCounter errors;

	SECTION("no text at all")
	{
		CHECK(ReadScene("") == nullptr);
	}

	SECTION("text that is not JSON")
	{
		CHECK(ReadScene("{ \"Entities\": [") == nullptr);
	}

	SECTION("JSON that is not an object")
	{
		CHECK(ReadScene("[{ \"Name\": \"A\" }]") == nullptr);
	}

	SECTION("a scene of a newer version of the engine")
	{
		CHECK(ReadScene(R"({ "Version": 2, "Entities": [] })") == nullptr);
	}

	SECTION("a version that never existed")
	{
		CHECK(ReadScene(R"({ "Version": 0 })") == nullptr);
	}

	SECTION("values nested deeper than any scene has them")
	{
		const std::string deep = "{ \"Entities\": " + std::string(JsonUtils::MaxDepth, '[') + std::string(JsonUtils::MaxDepth, ']') + " }";
		CHECK(ReadScene(deep) == nullptr);
	}

	CHECK(errors.GetErrorCount() == 1);
}

TEST_CASE("Scene files follow the folders and files that move", "[scene][serializer]")
{
	Scene scene;
	CreateEntityWithEverything(scene, "Ship", 1);
	scene.CreateEntity("Rock").AddComponent<SpriteRendererComponent>().Texture = "Rocks/Rock.png";
	const std::string text = SceneSerializer::Serialize(scene);

	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;
	const std::optional<std::string> followed = SceneSerializer::FollowAssets(text, "textures", "Art/Pictures", c_FileName);
	REQUIRE(followed.has_value());
	// The text is what the engine writes for the scene whose references followed.
	REQUIRE(AssetReferences::Follow(scene, "Textures", "Art/Pictures") == 1);
	CHECK(*followed == SceneSerializer::Serialize(scene));

	// What nothing refers to leaves the text as it is, however it is written.
	CHECK(SceneSerializer::FollowAssets(text, "Sounds", "Audio", c_FileName) == text);
	const std::string compact = R"({"Entities":[{"Name":"A","SpriteRenderer":{"Texture":"Rocks/Rock.png"}}]})";
	CHECK(SceneSerializer::FollowAssets(compact, "Textures", "Art", c_FileName) == compact);
	CHECK(SceneSerializer::FollowAssets(R"({ "Version": 1 })", "Textures", "Art", c_FileName) == R"({ "Version": 1 })");

	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("Scene files keep what they hold besides the references that follow", "[scene][serializer]")
{
	const std::string text = R"({ "Version": 1, "Comment": "kept", "Entities": [
		{ "Name": "A", "SpriteRenderer": { "Texture": "textures\\ship.png", "NormalMap": 5, "Glow": true, "Color": "red" }, "Hologram": { "Texture": "Textures/Ship.png" } },
		"not an entity",
		{ "Name": "B", "Text": 7, "AudioSource": { "Clip": "Textures/Hum.ogg", "Volume": "loud" },
			"Script": { "File": "Textures/B.py", "Fields": { "Next": { "Type": "String", "Value": "Textures/C.py" }, "Bad": 3 } } },
		{ "Name": "C", "SpriteRenderer": { "Texture": "rocks\\rock.png" } }
	] })";

	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;
	const std::optional<std::string> followed = SceneSerializer::FollowAssets(text, "Textures", "Art", c_FileName);
	REQUIRE(followed.has_value());

	// Members that cannot be used, members and components that this build does not know,
	// and paths that do not follow stay as they are written.
	Json expected = Json::parse(text);
	expected["Entities"][0]["SpriteRenderer"]["Texture"] = "Art/ship.png";
	expected["Entities"][2]["AudioSource"]["Clip"] = "Art/Hum.ogg";
	expected["Entities"][2]["Script"]["File"] = "Art/B.py";
	CHECK(Json::parse(*followed) == expected);

	// What cannot be used is said when the file is read.
	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("Scene files that cannot be used do not follow the files", "[scene][serializer]")
{
	const ScopedErrorCounter errors;

	SECTION("text that is not JSON")
	{
		CHECK_FALSE(SceneSerializer::FollowAssets("{ \"Entities\": [", "Textures", "Art", c_FileName).has_value());
	}

	SECTION("a scene of a newer version of the engine")
	{
		CHECK_FALSE(SceneSerializer::FollowAssets(R"({ "Version": 2, "Entities": [] })", "Textures", "Art", c_FileName).has_value());
	}

	SECTION("a prefab that is no object")
	{
		CHECK_FALSE(SceneSerializer::FollowAssetsInPrefab("[]", "Textures", "Art", "Test.stprefab").has_value());
	}

	CHECK(errors.GetErrorCount() == 1);
}

TEST_CASE("Scenes are saved to files and loaded from the assets of a project", "[scene][serializer]")
{
	const ScopedAssetDirectory assets("SceneSerializer-Files");

	Scene scene;
	scene.SetAmbientColor({ 0.5f, 0.5f, 1.0f });
	const Entity parent = CreateEntityWithEverything(scene, "Parent", 1);
	CreateEntityWithEverything(scene, "Child", 2).SetParent(parent, false);

	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	// Not even the directory has to be there.
	const std::filesystem::path file = assets.GetDirectory() / "Scenes" / "Main.stscene";
	REQUIRE(SceneSerializer::Save(scene, file));
	CHECK(FileSystem::ReadFileText(file) == SceneSerializer::Serialize(scene));
	AssetManager::Refresh();

	SECTION("a saved scene is loaded by its asset path")
	{
		const Ref<Scene> loaded = SceneSerializer::Load("Scenes/Main.stscene");
		REQUIRE(loaded);
		CheckSameScene(*loaded, scene);

		// However the path is written, and every time as a scene of its own.
		const Ref<Scene> again = SceneSerializer::Load("scenes\\MAIN.stscene");
		REQUIRE(again);
		CHECK(again != loaded);
		CheckSameScene(*again, scene);

		CHECK(errors.GetErrorCount() == 0);
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("saving again replaces the file")
	{
		scene.DestroyEntity(parent);
		scene.CreateEntity("Newcomer");
		REQUIRE(SceneSerializer::Save(scene, file));

		const Ref<Scene> loaded = SceneSerializer::Load("Scenes/Main.stscene");
		REQUIRE(loaded);
		CHECK(GetAllNames(*loaded) == Names{ "Newcomer" });
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("a file with a byte order mark is a scene file all the same")
	{
		assets.WriteFile("Scenes/Marked.stscene", "\xEF\xBB\xBF{ \"Entities\": [{ \"Name\": \"Marked\" }] }");

		const Ref<Scene> loaded = SceneSerializer::Load("Scenes/Marked.stscene");
		REQUIRE(loaded);
		CHECK(loaded->FindEntityByName("Marked").IsValid());
		CHECK(errors.GetErrorCount() == 0);
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("warnings name the file the way the project spells it")
	{
		assets.WriteFile("Scenes/Odd.stscene", R"({ "Lighting": 5 })");

		CHECK(SceneSerializer::Load("scenes/ODD.stscene") != nullptr);
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(warnings.GetLastWarning() == "Scenes/Odd.stscene: 'Lighting' is 5, not an object; the default is used");
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("a file that does not exist is reported")
	{
		CHECK(SceneSerializer::Load("Scenes/Missing.stscene") == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("so is a path that leads out of the assets")
	{
		CHECK(SceneSerializer::Load("../Scenes/Main.stscene") == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("and a file that is no scene")
	{
		assets.WriteFile("Scenes/Broken.stscene", "This is not a scene.");

		CHECK(SceneSerializer::Load("Scenes/Broken.stscene") == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("without a project there is nothing to load from")
	{
		AssetManager::SetSource(nullptr);

		CHECK(SceneSerializer::Load("Scenes/Main.stscene") == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("a scene that cannot be written is reported")
	{
		// A file is in the way of the directory.
		CHECK_FALSE(SceneSerializer::Save(scene, file / "Scene.stscene"));
		CHECK(errors.GetErrorCount() == 1);
		CHECK(FileSystem::ReadFileText(file) == SceneSerializer::Serialize(scene));
	}
}

TEST_CASE("Hierarchies deeper than the call stack are saved and loaded", "[scene][serializer]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	// On a stack this small, nothing that calls itself once for every level of these
	// hierarchies gets to the bottom of them.
	SECTION("a scene of the engine")
	{
		RunWithSmallStack([]()
		{
			Scene scene;
			CreateChain(scene, SmallStackDepth);

			const std::string text = SceneSerializer::Serialize(scene);
			const Ref<Scene> loaded = ReadScene(text);
			REQUIRE(loaded);

			CHECK(loaded->GetEntityCount() == SmallStackDepth);
			CHECK(loaded->GetRootEntities().size() == 1);
			CHECK(loaded->FindEntityByName("Bottom").GetWorldTransform()[3].x == (float)(SmallStackDepth - 1));
			CHECK(SceneSerializer::Serialize(*loaded) == text);
		});

		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("a file that lists the bottom first")
	{
		RunWithSmallStack([]()
		{
			std::string text = "{ \"Entities\": [";
			for (size_t i = SmallStackDepth; i > 1; i--)
				text += "{ \"ID\": \"" + std::to_string(i) + "\", \"Parent\": \"" + std::to_string(i - 1) + "\" }, ";
			text += "{ \"ID\": \"1\", \"Name\": \"Top\" }] }";

			const Ref<Scene> loaded = ReadScene(text);
			REQUIRE(loaded);

			CHECK(loaded->GetEntityCount() == SmallStackDepth);
			CHECK(GetNames(loaded->GetRootEntities()) == Names{ "Top" });
			CHECK(loaded->FindEntity(UUID(SmallStackDepth)).IsDescendantOf(loaded->FindEntity(UUID(1))));
			CHECK(loaded->FindEntity(UUID(SmallStackDepth)).GetChildCount() == 0);
		});

		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("a file in which all entities form one ring")
	{
		RunWithSmallStack([]()
		{
			std::string text = "{ \"Entities\": [";
			for (size_t i = 1; i < SmallStackDepth; i++)
				text += "{ \"ID\": \"" + std::to_string(i) + "\", \"Parent\": \"" + std::to_string(i + 1) + "\" }, ";
			text += "{ \"ID\": \"" + std::to_string(SmallStackDepth) + "\", \"Parent\": \"1\" }] }";

			const Ref<Scene> loaded = ReadScene(text);
			REQUIRE(loaded);

			// Opened at the first entity of the file, the ring is a chain that ends with the
			// second.
			CHECK(loaded->GetEntityCount() == SmallStackDepth);
			REQUIRE(loaded->GetRootEntities().size() == 1);
			CHECK(loaded->GetRootEntities()[0].GetUUID() == UUID(1));
			CHECK(loaded->FindEntity(UUID(2)).IsDescendantOf(loaded->FindEntity(UUID(1))));
			CHECK(loaded->FindEntity(UUID(2)).GetChildCount() == 0);
		});

		CHECK(warnings.GetWarningCount() == 1);
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scenes with a great many entities are saved and loaded", "[scene][serializer]")
{
	constexpr size_t c_Count = 10000;

	Scene scene;
	for (size_t i = 0; i < c_Count; i++)
	{
		const Entity entity = scene.CreateEntity("Entity " + std::to_string(i));
		entity.GetComponent<TransformComponent>().Translation = { (float)i, (float)i * 0.5f, 0.0f };
		entity.AddComponent<SpriteRendererComponent>().OrderInLayer = (int32_t)i;
	}

	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	const std::string text = SceneSerializer::Serialize(scene);
	const Ref<Scene> loaded = ReadScene(text);
	REQUIRE(loaded);

	CHECK(loaded->GetEntityCount() == c_Count);
	CHECK(loaded->GetRootEntities().size() == c_Count);
	CHECK(loaded->GetRootEntities().back().GetName() == "Entity " + std::to_string(c_Count - 1));
	CHECK(loaded->GetRootEntities().back().GetComponent<SpriteRendererComponent>().OrderInLayer == (int32_t)(c_Count - 1));
	CHECK(SceneSerializer::Serialize(*loaded) == text);

	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("The components of an entity are written as scene files hold them", "[scene][serializer]")
{
	Scene scene;
	const Entity entity = CreateEntityWithEverything(scene, "Everything");
	const Json components = SceneSerializer::SerializeComponents(entity);

	// The members of the entity in a scene file, but those that are no components.
	Json file;
	std::string error;
	REQUIRE(JsonUtils::Parse(SceneSerializer::Serialize(scene), file, error));
	Json expected = file.at("Entities")[0];
	for (const char* member : { "ID", "Name", "Parent", "Active" })
		expected.erase(member);
	CHECK(components == expected);

	std::vector<std::string> names;
	for (auto it = components.begin(); it != components.end(); ++it)
		names.push_back(it.key());
	CHECK(names == std::vector<std::string>{ "Transform", "SpriteRenderer", "CircleRenderer", "Text", "Camera", "Light2D", "Rigidbody2D",
		"BoxCollider2D", "CircleCollider2D", "CapsuleCollider2D", "AudioSource", "AudioListener", "Script" });

	// An entity has a transform whatever else it has.
	CHECK(SceneSerializer::SerializeComponents(scene.CreateEntity("Bare")) == ParseOrFail(R"json({
		"Transform": { "Translation": [0, 0, 0], "Rotation": 0, "Scale": [1, 1] } })json"));
}

TEST_CASE("Components are read into entities, which keep what they are not given", "[scene][serializer]")
{
	Scene scene;
	const Entity entity = scene.CreateEntity("Ship");
	entity.GetComponent<TransformComponent>().Translation = { 1.0f, 2.0f, 3.0f };
	SpriteRendererComponent& sprite = entity.AddComponent<SpriteRendererComponent>();
	sprite.Texture = "Textures/Ship.png";
	sprite.OrderInLayer = 4;
	ScriptComponent& script = entity.AddComponent<ScriptComponent>();
	script.File = "Scripts/Ship.py";
	script.ClassName = "Ship";
	script.Fields["speed"] = 2.0;

	const ScopedWarningCounter warnings;
	CHECK(SceneSerializer::DeserializeComponents(entity, ParseOrFail(R"json({
		"Transform": { "Rotation": 0.5 },
		"SpriteRenderer": { "Color": [0, 1, 0, 1] },
		"Rigidbody2D": { "Type": "Static" },
		"Script": { "Fields": { "lives": { "Type": "Int", "Value": 3 } } },
		"Nothing": { "Speed": 1 }
	})json"), "Request").empty());
	CHECK(warnings.GetWarningCount() == 0);

	const TransformComponent& transform = entity.GetComponent<TransformComponent>();
	CHECK(transform.Translation == glm::vec3(1.0f, 2.0f, 3.0f));
	CHECK(transform.Rotation == 0.5f);
	CHECK(sprite.Color == glm::vec4(0.0f, 1.0f, 0.0f, 1.0f));
	CHECK(sprite.Texture.GetPath() == "Textures/Ship.png");
	CHECK(sprite.OrderInLayer == 4);
	CHECK(script.File == "Scripts/Ship.py");
	CHECK(script.ClassName == "Ship");
	CHECK(script.Fields == std::map<std::string, ScriptFieldValue>{ { "lives", (int64_t)3 }, { "speed", 2.0 } });

	// A component that the entity lacked starts out with its defaults.
	Rigidbody2DComponent expected;
	expected.Type = RigidbodyType::Static;
	REQUIRE(entity.HasComponent<Rigidbody2DComponent>());
	CHECK(entity.GetComponent<Rigidbody2DComponent>() == expected);

	// Text members are replaced like any other, by empty ones too.
	CHECK(SceneSerializer::DeserializeComponents(entity, ParseOrFail(R"json({ "SpriteRenderer": { "Texture": "" }, "Script": { "Class": "Rocket" } })json"), "Request").empty());
	CHECK(sprite.Texture.GetPath().empty());
	CHECK(script.ClassName == "Rocket");
	CHECK(script.File == "Scripts/Ship.py");
}

TEST_CASE("Components read into a fresh entity are those that were written", "[scene][serializer]")
{
	Scene scene;
	const Entity original = CreateEntityWithEverything(scene, "Everything");

	Scene other;
	const Entity copy = other.CreateEntity("Everything");
	copy.SetActive(original.IsActive());
	const ScopedWarningCounter warnings;
	CHECK(SceneSerializer::DeserializeComponents(copy, SceneSerializer::SerializeComponents(original), "Copy").empty());
	CHECK(warnings.GetWarningCount() == 0);
	CheckSameEntities({ copy }, { original }, false);
}

TEST_CASE("Components that cannot be used are given back rather than logged", "[scene][serializer]")
{
	Scene scene;
	const Entity entity = scene.CreateEntity("Ship");
	entity.GetComponent<TransformComponent>().Rotation = 0.25f;
	const Json components = ParseOrFail(R"json({
		"Transform": { "Rotation": 1e39 },
		"Camera": { "OrthographicSize": 0, "NearClip": "near", "FarClip": -2000 }
	})json");

	// Not even a context around the call that would collect them hears of them: the caller
	// decides what becomes of the change.
	const ScopedWarningCounter warnings;
	const JsonContext context("Tool", JsonContext::Problems::Collect);
	CHECK(SceneSerializer::DeserializeComponents(entity, components, "Request") == std::vector<std::string>{
		"Request, Transform: 'Rotation' is 1e+39, not a number from -3.4028235e+38 to 3.4028235e+38",
		"Request, Camera: 'OrthographicSize' is 0, not a number greater than 0",
		"Request, Camera: 'NearClip' is \"near\", not a number",
		"Request, Camera: 'FarClip' is -2000, not a number greater than 'NearClip'" });
	CHECK(context.GetProblems().empty());
	CHECK(warnings.GetWarningCount() == 0);

	// What could not be used keeps the value it had, which for a new component is its default.
	const SceneCamera defaults;
	CHECK(entity.GetComponent<TransformComponent>().Rotation == 0.25f);
	CHECK(entity.GetComponent<CameraComponent>().Camera.GetOrthographicSize() == defaults.GetOrthographicSize());
	CHECK(entity.GetComponent<CameraComponent>().Camera.GetNearClip() == defaults.GetNearClip());
	CHECK(entity.GetComponent<CameraComponent>().Camera.GetFarClip() == defaults.GetFarClip());
}

TEST_CASE("Only components of entities that exist are written and read", "[scene][serializer]")
{
	Scene scene;
	const Entity entity = scene.CreateEntity("Ship");
	scene.DestroyEntity(entity);

	const ScopedErrorCounter errors;
	CHECK_THROWS_AS(SceneSerializer::SerializeComponents(entity), AssertionException);
	CHECK_THROWS_AS(SceneSerializer::DeserializeComponents(entity, Json::object(), "Request"), AssertionException);
	CHECK_THROWS_AS(SceneSerializer::SerializeComponents(Entity()), AssertionException);
	CHECK(errors.GetErrorCount() == 3);
}
