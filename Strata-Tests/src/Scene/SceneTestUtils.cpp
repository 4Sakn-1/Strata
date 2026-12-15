#include "SceneTestUtils.h"

#include <Strata/Scene/Components.h>

#include <catch2/catch_test_macros.hpp>

#include <unordered_map>
#include <unordered_set>

namespace Strata::Tests {

	namespace {

		constexpr size_t c_NotListed = (size_t)-1;

		void CheckSame(const TransformComponent& actual, const TransformComponent& expected)
		{
			CHECK(actual.Translation == expected.Translation);
			CHECK(actual.Rotation == expected.Rotation);
			CHECK(actual.Scale == expected.Scale);
		}

		void CheckSame(const SpriteRendererComponent& actual, const SpriteRendererComponent& expected)
		{
			CHECK(actual.Color == expected.Color);
			CHECK(actual.Texture.GetPath() == expected.Texture.GetPath());
			CHECK(actual.Texture == expected.Texture);
			CHECK(actual.NormalMap.GetPath() == expected.NormalMap.GetPath());
			CHECK(actual.NormalMap == expected.NormalMap);
			CHECK(actual.UVMin == expected.UVMin);
			CHECK(actual.UVMax == expected.UVMax);
			CHECK(actual.Tiling == expected.Tiling);
			CHECK(actual.PixelsPerUnit == expected.PixelsPerUnit);
			CHECK(actual.FlipX == expected.FlipX);
			CHECK(actual.FlipY == expected.FlipY);
			CHECK(actual.Lit == expected.Lit);
			CHECK(actual.Visible == expected.Visible);
			CHECK(actual.SortingLayer == expected.SortingLayer);
			CHECK(actual.OrderInLayer == expected.OrderInLayer);
		}

		void CheckSame(const CircleRendererComponent& actual, const CircleRendererComponent& expected)
		{
			CHECK(actual.Color == expected.Color);
			CHECK(actual.Thickness == expected.Thickness);
			CHECK(actual.Fade == expected.Fade);
			CHECK(actual.Lit == expected.Lit);
			CHECK(actual.Visible == expected.Visible);
			CHECK(actual.SortingLayer == expected.SortingLayer);
			CHECK(actual.OrderInLayer == expected.OrderInLayer);
		}

		void CheckSame(const TextComponent& actual, const TextComponent& expected)
		{
			CHECK(actual.TextString == expected.TextString);
			CHECK(actual.FontAsset.GetPath() == expected.FontAsset.GetPath());
			CHECK(actual.FontAsset == expected.FontAsset);
			CHECK(actual.Color == expected.Color);
			CHECK(actual.Kerning == expected.Kerning);
			CHECK(actual.LineSpacing == expected.LineSpacing);
			CHECK(actual.Alignment == expected.Alignment);
			CHECK(actual.VerticalAlignment == expected.VerticalAlignment);
			CHECK(actual.Visible == expected.Visible);
			CHECK(actual.SortingLayer == expected.SortingLayer);
			CHECK(actual.OrderInLayer == expected.OrderInLayer);
		}

		// The aspect ratio is left out: it is not part of what a camera is set to but
		// follows what the camera last drew into.
		void CheckSame(const CameraComponent& actual, const CameraComponent& expected)
		{
			CHECK(actual.Camera.GetOrthographicSize() == expected.Camera.GetOrthographicSize());
			CHECK(actual.Camera.GetNearClip() == expected.Camera.GetNearClip());
			CHECK(actual.Camera.GetFarClip() == expected.Camera.GetFarClip());
			CHECK(actual.Primary == expected.Primary);
			CHECK(actual.BackgroundColor == expected.BackgroundColor);
		}

		void CheckSame(const Light2DComponent& actual, const Light2DComponent& expected)
		{
			CHECK(actual.Type == expected.Type);
			CHECK(actual.Color == expected.Color);
			CHECK(actual.Intensity == expected.Intensity);
			CHECK(actual.Radius == expected.Radius);
			CHECK(actual.Falloff == expected.Falloff);
			CHECK(actual.Height == expected.Height);
			CHECK(actual.InnerAngle == expected.InnerAngle);
			CHECK(actual.OuterAngle == expected.OuterAngle);
			CHECK(actual.Elevation == expected.Elevation);
			CHECK(actual.Enabled == expected.Enabled);
		}

		void CheckSame(const Rigidbody2DComponent& actual, const Rigidbody2DComponent& expected)
		{
			CHECK(actual.Type == expected.Type);
			CHECK(actual.LinearVelocity == expected.LinearVelocity);
			CHECK(actual.AngularVelocity == expected.AngularVelocity);
			CHECK(actual.GravityScale == expected.GravityScale);
			CHECK(actual.LinearDamping == expected.LinearDamping);
			CHECK(actual.AngularDamping == expected.AngularDamping);
			CHECK(actual.FixedRotation == expected.FixedRotation);
			CHECK(actual.Bullet == expected.Bullet);
			CHECK(actual.AllowSleep == expected.AllowSleep);
		}

		// The members every kind of collider has.
		template<typename Collider>
		void CheckSameColliderMembers(const Collider& actual, const Collider& expected)
		{
			CHECK(actual.Offset == expected.Offset);
			CHECK(actual.Density == expected.Density);
			CHECK(actual.Friction == expected.Friction);
			CHECK(actual.Restitution == expected.Restitution);
			CHECK(actual.IsTrigger == expected.IsTrigger);
			CHECK(actual.CollisionLayers == expected.CollisionLayers);
			CHECK(actual.CollisionMask == expected.CollisionMask);
		}

		void CheckSame(const BoxCollider2DComponent& actual, const BoxCollider2DComponent& expected)
		{
			CHECK(actual.Size == expected.Size);
			CheckSameColliderMembers(actual, expected);
		}

		void CheckSame(const CircleCollider2DComponent& actual, const CircleCollider2DComponent& expected)
		{
			CHECK(actual.Radius == expected.Radius);
			CheckSameColliderMembers(actual, expected);
		}

		void CheckSame(const CapsuleCollider2DComponent& actual, const CapsuleCollider2DComponent& expected)
		{
			CHECK(actual.Size == expected.Size);
			CheckSameColliderMembers(actual, expected);
		}

		void CheckSame(const AudioSourceComponent& actual, const AudioSourceComponent& expected)
		{
			CHECK(actual.Clip.GetPath() == expected.Clip.GetPath());
			CHECK(actual.Clip == expected.Clip);
			CHECK(actual.Volume == expected.Volume);
			CHECK(actual.Pitch == expected.Pitch);
			CHECK(actual.Loop == expected.Loop);
			CHECK(actual.PlayOnStart == expected.PlayOnStart);
			CHECK(actual.Spatial == expected.Spatial);
			CHECK(actual.MinDistance == expected.MinDistance);
			CHECK(actual.MaxDistance == expected.MaxDistance);
		}

		void CheckSame(const AudioListenerComponent& actual, const AudioListenerComponent& expected)
		{
			CHECK(actual.PanDistance == expected.PanDistance);
		}

		void CheckSame(const ScriptComponent& actual, const ScriptComponent& expected)
		{
			CHECK(actual.File == expected.File);
			CHECK(actual.ClassName == expected.ClassName);
			CHECK(actual.Fields.size() == expected.Fields.size());
			for (const auto& [name, value] : expected.Fields)
			{
				INFO("Field " << name);
				const auto found = actual.Fields.find(name);
				CHECK((found != actual.Fields.end() && found->second == value));
			}
		}

		// Fills in the members every kind of collider has, each with a value it does not
		// start out with.
		template<typename Collider>
		void FillColliderMembers(Collider& collider, float offset, uint32_t layer)
		{
			collider.Offset = { 0.25f + offset, -0.5f };
			collider.Density = 2.5f + offset;
			collider.Friction = 0.125f;
			collider.Restitution = 0.75f;
			collider.IsTrigger = true;
			collider.CollisionLayers = 1u << layer;
			collider.CollisionMask = 0xFFFF0000u | layer;
		}

		template<typename... Component>
		void CheckSameComponents(ComponentGroup<Component...>, Entity actual, Entity expected)
		{
			([&]()
			{
				INFO("Component " << ComponentName<Component>);
				REQUIRE(actual.HasComponent<Component>() == expected.HasComponent<Component>());
				if (expected.HasComponent<Component>())
					CheckSame(actual.GetComponent<Component>(), expected.GetComponent<Component>());
			}(), ...);
		}

		// Where the parent of every entity of a list stands in that list, if it does. Found
		// with a table rather than a search per entity: the lists of some tests are long.
		std::vector<size_t> FindParents(const std::vector<Entity>& entities)
		{
			std::unordered_map<UUID, size_t> places;
			for (size_t i = 0; i < entities.size(); i++)
				places[entities[i].GetUUID()] = i;

			std::vector<size_t> parents;
			parents.reserve(entities.size());
			for (const Entity entity : entities)
			{
				const Entity parent = entity.GetParent();
				const auto found = parent ? places.find(parent.GetUUID()) : places.end();
				parents.push_back(found != places.end() ? found->second : c_NotListed);
			}

			return parents;
		}

	}

	Entity CreateEntityWithEverything(Scene& scene, std::string_view name, int seed)
	{
		const float offset = (float)seed;

		const Entity entity = scene.CreateEntity(name);
		entity.SetActive(seed % 2 != 0);

		TransformComponent& transform = entity.GetComponent<TransformComponent>();
		transform.Translation = { 1.5f + offset, -2.25f, 0.125f * (offset + 1.0f) };
		transform.Rotation = 0.3f + 0.1f * offset;
		transform.Scale = { 2.0f, 0.5f + offset };

		SpriteRendererComponent& sprite = entity.AddComponent<SpriteRendererComponent>();
		sprite.Color = { 0.1f, 0.2f, 0.3f, 0.4f + 0.01f * offset };
		sprite.Texture = "Textures/Player.png";
		sprite.NormalMap = "Textures/Player.normal.png";
		sprite.UVMin = { 0.25f, 0.125f };
		sprite.UVMax = { 0.75f, 0.5f };
		sprite.Tiling = { 2.0f, 3.0f };
		sprite.PixelsPerUnit = 16.0f + offset;
		sprite.FlipX = true;
		sprite.FlipY = true;
		sprite.Lit = false;
		sprite.Visible = false;
		sprite.SortingLayer = 3 + seed;
		sprite.OrderInLayer = -7;

		CircleRendererComponent& circle = entity.AddComponent<CircleRendererComponent>();
		circle.Color = { 0.9f, 0.8f, 0.7f, 0.6f };
		circle.Thickness = 0.35f;
		circle.Fade = 0.02f + 0.001f * offset;
		circle.Lit = true;
		circle.Visible = false;
		circle.SortingLayer = -2;
		circle.OrderInLayer = 9 + seed;

		TextComponent& text = entity.AddComponent<TextComponent>();
		text.TextString = "Score: " + std::to_string(seed) + "\nLives: 3";
		text.FontAsset = "Fonts/Title.ttf";
		text.Color = { 0.5f, 0.25f, 0.125f, 0.75f };
		text.Kerning = 0.05f;
		text.LineSpacing = 0.25f + offset;
		text.Alignment = TextAlignment::Right;
		text.VerticalAlignment = TextVerticalAlignment::Bottom;
		text.Visible = false;
		text.SortingLayer = 5;
		text.OrderInLayer = 1 - seed;

		CameraComponent& camera = entity.AddComponent<CameraComponent>();
		camera.Camera.SetOrthographic(24.0f + offset, -5.0f, 50.0f);
		camera.Primary = false;
		camera.BackgroundColor = { 0.2f, 0.4f, 0.6f, 0.8f };

		Light2DComponent& light = entity.AddComponent<Light2DComponent>();
		light.Type = seed % 2 == 0 ? LightType::Spot : LightType::Directional;
		light.Color = { 1.0f, 0.5f, 0.25f };
		light.Intensity = 2.5f + offset;
		light.Radius = 12.0f;
		light.Falloff = 2.0f;
		light.Height = 3.5f;
		light.InnerAngle = 0.2f;
		light.OuterAngle = 0.6f;
		light.Elevation = 1.1f;
		light.Enabled = false;

		Rigidbody2DComponent& body = entity.AddComponent<Rigidbody2DComponent>();
		body.Type = seed % 2 == 0 ? RigidbodyType::Kinematic : RigidbodyType::Static;
		body.LinearVelocity = { -3.5f, 1.25f + offset };
		body.AngularVelocity = 0.75f;
		body.GravityScale = -0.5f + offset;
		body.LinearDamping = 0.25f;
		body.AngularDamping = 1.5f;
		body.FixedRotation = true;
		body.Bullet = true;
		body.AllowSleep = false;

		BoxCollider2DComponent& boxCollider = entity.AddComponent<BoxCollider2DComponent>();
		boxCollider.Size = { 3.0f + offset, 0.25f };
		FillColliderMembers(boxCollider, offset, 2);

		CircleCollider2DComponent& circleCollider = entity.AddComponent<CircleCollider2DComponent>();
		circleCollider.Radius = 1.75f + offset;
		FillColliderMembers(circleCollider, offset, 7);

		// The highest layer, whose bit does not fit into a signed number.
		CapsuleCollider2DComponent& capsuleCollider = entity.AddComponent<CapsuleCollider2DComponent>();
		capsuleCollider.Size = { 2.0f, 0.75f + offset };
		FillColliderMembers(capsuleCollider, offset, 31);

		AudioSourceComponent& source = entity.AddComponent<AudioSourceComponent>();
		source.Clip = "Audio/Theme.ogg";
		source.Volume = 0.5f + 0.125f * offset;
		source.Pitch = 1.5f;
		source.Loop = true;
		source.PlayOnStart = false;
		source.Spatial = true;
		source.MinDistance = 2.5f + offset;
		source.MaxDistance = 40.0f;

		AudioListenerComponent& listener = entity.AddComponent<AudioListenerComponent>();
		listener.PanDistance = 6.5f + offset;

		// A field of every kind. The entities they name are not in the scene, so that copies
		// name them as well.
		ScriptComponent& script = entity.AddComponent<ScriptComponent>();
		script.File = "Scripts/Player.py";
		script.ClassName = "Player";
		script.Fields["Jumps"] = seed % 2 == 0;
		script.Fields["Score"] = -(int64_t(1) << 62) - seed;
		script.Fields["Speed"] = 2.5 + 0.1 * offset;
		script.Fields["Title"] = std::string("Hero é ") + std::to_string(seed);
		script.Fields["Spawn"] = glm::vec2(1.25f, -3.5f + offset);
		script.Fields["Tint"] = glm::vec3(0.5f, 0.25f, 0.125f * offset);
		script.Fields["Glow"] = glm::vec4(1.0f, 0.75f, 0.5f, 0.25f + offset);
		script.Fields["Target"] = UUID(0x5EED000000000000ull + (uint64_t)seed);
		script.Fields["Nobody"] = UUID::Null();

		return entity;
	}

	std::vector<Entity> GetHierarchy(Entity root)
	{
		std::vector<Entity> entities;
		std::vector<Entity> pending = { root };
		while (!pending.empty())
		{
			const Entity entity = pending.back();
			pending.pop_back();
			entities.push_back(entity);

			const std::vector<Entity> children = entity.GetChildren();
			pending.insert(pending.end(), children.rbegin(), children.rend());
		}

		return entities;
	}

	std::vector<Entity> GetAllEntities(Scene& scene)
	{
		std::vector<Entity> entities;
		for (const Entity root : scene.GetRootEntities())
		{
			const std::vector<Entity> hierarchy = GetHierarchy(root);
			entities.insert(entities.end(), hierarchy.begin(), hierarchy.end());
		}

		return entities;
	}

	std::vector<std::string> GetNames(const std::vector<Entity>& entities)
	{
		std::vector<std::string> names;
		for (const Entity entity : entities)
			names.push_back(entity.GetName());

		return names;
	}

	void CheckSameEntities(const std::vector<Entity>& actual, const std::vector<Entity>& expected, bool sameIdentifiers)
	{
		REQUIRE(actual.size() == expected.size());

		const std::vector<size_t> actualParents = FindParents(actual);
		const std::vector<size_t> expectedParents = FindParents(expected);

		std::unordered_set<UUID> expectedIdentifiers;
		for (const Entity entity : expected)
			expectedIdentifiers.insert(entity.GetUUID());

		// Checked without a line in the test report for every entity that is as it should
		// be: some of the lists are long.
		bool sameParents = true;
		bool identifiersAsExpected = true;
		for (size_t i = 0; i < expected.size(); i++)
		{
			sameParents &= actualParents[i] == expectedParents[i];
			if (sameIdentifiers)
				identifiersAsExpected &= actual[i].GetUUID() == expected[i].GetUUID();
			else
				identifiersAsExpected &= !expectedIdentifiers.contains(actual[i].GetUUID());
		}

		CHECK(sameParents);
		CHECK(identifiersAsExpected);

		for (size_t i = 0; i < expected.size(); i++)
		{
			INFO("Entity " << i << " '" << expected[i].GetName() << "'");
			CHECK(actual[i].GetName() == expected[i].GetName());
			CHECK(actual[i].IsActive() == expected[i].IsActive());
			CHECK(actual[i].GetChildCount() == expected[i].GetChildCount());
			CheckSame(actual[i].GetComponent<TransformComponent>(), expected[i].GetComponent<TransformComponent>());
			CheckSameComponents(OptionalComponents(), actual[i], expected[i]);
		}
	}

	void CheckSameScene(Scene& actual, Scene& expected)
	{
		CHECK(actual.GetEntityCount() == expected.GetEntityCount());
		CHECK(actual.GetAmbientColor() == expected.GetAmbientColor());
		CHECK(actual.GetRootEntities().size() == expected.GetRootEntities().size());
		CheckSameEntities(GetAllEntities(actual), GetAllEntities(expected), true);
	}

}
