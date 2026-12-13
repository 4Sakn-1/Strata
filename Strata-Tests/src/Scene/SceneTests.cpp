#include "MathTestUtils.h"
#include "SceneTestUtils.h"
#include "TestUtils.h"

#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Approx;

namespace {

	template<typename T>
	concept CanBeAdded = requires(Entity entity)
	{
		entity.AddComponent<T>();
		entity.AddOrReplaceComponent<T>();
	};

	template<typename T>
	concept CanBeRemoved = requires(Entity entity)
	{
		entity.RemoveComponent<T>();
	};

	template<typename T>
	concept CanBeRead = requires(Entity entity)
	{
		entity.GetComponent<T>();
		entity.TryGetComponent<T>();
		entity.HasComponent<T>();
	};

	struct NotAComponent
	{
		int Value = 0;
	};

	using Names = std::vector<std::string>;

	Entity CreateAt(Scene& scene, std::string_view name, const glm::vec3& translation, float rotation = 0.0f, const glm::vec2& scale = { 1.0f, 1.0f })
	{
		const Entity entity = scene.CreateEntity(name);

		TransformComponent& transform = entity.GetComponent<TransformComponent>();
		transform.Translation = translation;
		transform.Rotation = rotation;
		transform.Scale = scale;
		return entity;
	}

	Names GetChildNames(Entity entity)
	{
		return GetNames(entity.GetChildren());
	}

	Names GetRootNames(Scene& scene)
	{
		return GetNames(scene.GetRootEntities());
	}

	Names GetAllNames(Scene& scene)
	{
		return GetNames(GetAllEntities(scene));
	}

	// Three roots, the middle one with children and a grandchild:
	//
	//   A
	//   B
	//     B1
	//       B1a
	//     B2
	//   C
	struct Family
	{
		explicit Family(Scene& scene)
		{
			A = scene.CreateEntity("A");
			B = scene.CreateEntity("B");
			C = scene.CreateEntity("C");
			B1 = scene.CreateEntity("B1");
			B2 = scene.CreateEntity("B2");
			B1a = scene.CreateEntity("B1a");

			B1.SetParent(B);
			B2.SetParent(B);
			B1a.SetParent(B1);
		}

		Entity A, B, C, B1, B2, B1a;
	};

}

TEST_CASE("Entities are created with a name, an identifier and a transform", "[scene][entity]")
{
	Scene scene;
	CHECK(scene.GetEntityCount() == 0);
	CHECK(scene.GetRootEntities().empty());

	const Entity unnamed = scene.CreateEntity();
	const Entity player = scene.CreateEntity("Player");

	REQUIRE(unnamed.IsValid());
	REQUIRE(player);
	CHECK(unnamed.GetName() == "Entity");
	CHECK(player.GetName() == "Player");
	CHECK(player.GetScene() == &scene);

	CHECK(unnamed.GetUUID().IsValid());
	CHECK(player.GetUUID().IsValid());
	CHECK((uint64_t)unnamed.GetUUID() != (uint64_t)player.GetUUID());

	CHECK(player.HasComponent<IDComponent>());
	CHECK(player.HasComponent<TagComponent>());
	CHECK(player.HasComponent<ActiveComponent>());
	CHECK(player.HasComponent<TransformComponent>());
	CHECK(player.HasComponent<RelationshipComponent>());
	CHECK_FALSE(player.HasComponent<SpriteRendererComponent>());
	CHECK_FALSE(player.HasComponent<CircleRendererComponent>());
	CHECK_FALSE(player.HasComponent<TextComponent>());
	CHECK_FALSE(player.HasComponent<CameraComponent>());
	CHECK_FALSE(player.HasComponent<Light2DComponent>());

	const TransformComponent& transform = player.GetComponent<TransformComponent>();
	CHECK(transform.Translation == glm::vec3(0.0f, 0.0f, 0.0f));
	CHECK(transform.Rotation == 0.0f);
	CHECK(transform.Scale == glm::vec2(1.0f, 1.0f));
	CHECK(transform.GetTransform() == glm::mat4(1.0f));
	CHECK(player.GetWorldTransform() == glm::mat4(1.0f));

	CHECK(player.IsActive());
	CHECK(player.IsActiveInHierarchy());
	CHECK_FALSE(player.GetParent().IsValid());
	CHECK(player.GetChildCount() == 0);
	CHECK(player.GetChildren().empty());

	CHECK(scene.GetEntityCount() == 2);
	CHECK(scene.GetRootEntities() == std::vector<Entity>{ unnamed, player });
	CHECK(scene.FindEntity(player.GetUUID()) == player);
	CHECK(scene.FindEntity(unnamed.GetUUID()) == unnamed);
}

TEST_CASE("Entities can be renamed, to any text", "[scene][entity]")
{
	Scene scene;
	const Entity entity = scene.CreateEntity("");
	CHECK(entity.GetName().empty());

	entity.SetName("Großer Bär \"один\"\n");
	CHECK(entity.GetName() == "Großer Bär \"один\"\n");
	CHECK(entity.GetComponent<TagComponent>().Tag == entity.GetName());

	// The name is a copy: what it was made from can go.
	{
		const std::string temporary = "A name that is long enough not to fit into the string object itself";
		entity.SetName(temporary);
	}
	CHECK(entity.GetName() == "A name that is long enough not to fit into the string object itself");
}

TEST_CASE("Entities can be created with an identifier of the caller's choosing", "[scene][entity]")
{
	Scene scene;
	const Entity loaded = scene.CreateEntityWithUUID(UUID(1234), "Loaded");

	REQUIRE(loaded.IsValid());
	CHECK((uint64_t)loaded.GetUUID() == 1234);
	CHECK(loaded.GetName() == "Loaded");
	CHECK(scene.FindEntity(UUID(1234)) == loaded);
	CHECK(scene.CreateEntityWithUUID(UUID(77)).GetName() == "Entity");

	SECTION("an identifier is used once in a scene")
	{
		CHECK_THROWS_AS(scene.CreateEntityWithUUID(UUID(1234), "Again"), AssertionException);
		CHECK_THROWS_AS(scene.CreateEntityWithUUID(UUID::Null(), "Nobody"), AssertionException);

		CHECK(scene.GetEntityCount() == 2);
		CHECK(scene.FindEntity(UUID(1234)) == loaded);
	}

	SECTION("every scene has identifiers of its own")
	{
		Scene other;
		const Entity twin = other.CreateEntityWithUUID(UUID(1234), "Twin");

		REQUIRE(twin.IsValid());
		CHECK(twin != loaded);
		CHECK(other.FindEntity(UUID(1234)) == twin);
	}

	SECTION("an identifier is free again when its entity is gone")
	{
		scene.DestroyEntity(loaded);
		CHECK_FALSE(scene.FindEntity(UUID(1234)).IsValid());

		const Entity next = scene.CreateEntityWithUUID(UUID(1234), "Next");
		CHECK(scene.FindEntity(UUID(1234)) == next);
	}
}

TEST_CASE("Entities are found by their identifier", "[scene][entity]")
{
	Scene scene;
	const Entity entity = scene.CreateEntity("Here");

	CHECK(scene.FindEntity(entity.GetUUID()) == entity);
	CHECK_FALSE(scene.FindEntity(UUID(42)).IsValid());
	CHECK_FALSE(scene.FindEntity(UUID::Null()).IsValid());

	Scene empty;
	CHECK_FALSE(empty.FindEntity(entity.GetUUID()).IsValid());
}

TEST_CASE("Entity handles are equal when they stand for the same entity", "[scene][entity]")
{
	Scene scene;
	Scene other;

	const Entity first = scene.CreateEntity("First");
	const Entity second = scene.CreateEntity("Second");
	const Entity copy = first;

	CHECK(first == copy);
	CHECK(first != second);
	CHECK(first == Entity((EntityHandle)first, &scene));
	CHECK(Entity() == Entity());
	CHECK(first != Entity());

	// The first entity of another scene has the same place in its registry.
	const Entity stranger = other.CreateEntity("First");
	CHECK((EntityHandle)stranger == (EntityHandle)first);
	CHECK(stranger != first);
}

TEST_CASE("Entities can be kept in unordered containers", "[scene][entity]")
{
	Scene scene;
	Scene other;
	const Entity first = scene.CreateEntity("First");
	const Entity second = scene.CreateEntity("Second");
	const Entity stranger = other.CreateEntity("First");

	std::unordered_set<Entity> entities = { first, second, stranger, Entity() };
	CHECK(entities.size() == 4);
	CHECK(entities.contains(Entity((EntityHandle)first, &scene)));
	CHECK(entities.contains(stranger));
	CHECK(entities.contains(Entity()));
	CHECK_FALSE(entities.contains(scene.CreateEntity("Third")));

	// A destroyed entity is found as before.
	scene.DestroyEntity(second);
	CHECK(entities.contains(second));
	CHECK(entities.erase(second) == 1);
	CHECK(entities.size() == 3);
}

TEST_CASE("A handle without an entity can only say that it has none", "[scene][entity]")
{
	Scene scene;
	const Entity none;
	const Entity gone = scene.CreateEntity("Gone");
	scene.DestroyEntity(gone);

	CHECK_FALSE(none.IsValid());
	CHECK_FALSE(none);
	CHECK(none.GetScene() == nullptr);
	CHECK_FALSE(gone.IsValid());
	CHECK_FALSE(gone);

	for (const Entity entity : { none, gone })
	{
		CHECK_THROWS_AS(entity.GetUUID(), AssertionException);
		CHECK_THROWS_AS(entity.GetName(), AssertionException);
		CHECK_THROWS_AS(entity.SetName("Name"), AssertionException);
		CHECK_THROWS_AS(entity.IsActive(), AssertionException);
		CHECK_THROWS_AS(entity.SetActive(true), AssertionException);
		CHECK_THROWS_AS(entity.IsActiveInHierarchy(), AssertionException);

		CHECK_THROWS_AS(entity.HasComponent<TransformComponent>(), AssertionException);
		CHECK_THROWS_AS(entity.GetComponent<TransformComponent>(), AssertionException);
		CHECK_THROWS_AS(entity.TryGetComponent<TransformComponent>(), AssertionException);
		CHECK_THROWS_AS(entity.AddComponent<SpriteRendererComponent>(), AssertionException);
		CHECK_THROWS_AS(entity.AddOrReplaceComponent<SpriteRendererComponent>(), AssertionException);
		CHECK_THROWS_AS(entity.RemoveComponent<SpriteRendererComponent>(), AssertionException);

		CHECK_THROWS_AS(entity.GetParent(), AssertionException);
		CHECK_THROWS_AS(entity.SetParent(Entity()), AssertionException);
		CHECK_THROWS_AS(entity.IsDescendantOf(Entity()), AssertionException);
		CHECK_THROWS_AS(entity.GetChildCount(), AssertionException);
		CHECK_THROWS_AS(entity.GetChild(0), AssertionException);
		CHECK_THROWS_AS(entity.GetChildren(), AssertionException);
		CHECK_THROWS_AS(entity.GetSiblingIndex(), AssertionException);
		CHECK_THROWS_AS(entity.SetSiblingIndex(0), AssertionException);

		CHECK_THROWS_AS(entity.GetWorldTransform(), AssertionException);
		CHECK_THROWS_AS(entity.SetWorldTransform(glm::mat4(1.0f)), AssertionException);
	}

	CHECK(scene.GetEntityCount() == 0);
}

TEST_CASE("Components are added to entities and removed from them", "[scene][entity][components]")
{
	Scene scene;
	const Entity entity = scene.CreateEntity("Sprite");
	const Entity other = scene.CreateEntity("Other");

	SpriteRendererComponent& sprite = entity.AddComponent<SpriteRendererComponent>();
	CHECK(sprite.Color == glm::vec4(1.0f, 1.0f, 1.0f, 1.0f));
	sprite.SortingLayer = 4;

	CHECK(entity.HasComponent<SpriteRendererComponent>());
	CHECK(&entity.GetComponent<SpriteRendererComponent>() == &sprite);
	CHECK(entity.TryGetComponent<SpriteRendererComponent>() == &sprite);
	CHECK(entity.GetComponent<SpriteRendererComponent>().SortingLayer == 4);

	// What one entity has, another does not.
	CHECK_FALSE(other.HasComponent<SpriteRendererComponent>());
	CHECK(other.TryGetComponent<SpriteRendererComponent>() == nullptr);

	entity.RemoveComponent<SpriteRendererComponent>();
	CHECK_FALSE(entity.HasComponent<SpriteRendererComponent>());
	CHECK(entity.TryGetComponent<SpriteRendererComponent>() == nullptr);

	// A component that comes back starts from scratch.
	CHECK(entity.AddComponent<SpriteRendererComponent>().SortingLayer == 0);
}

TEST_CASE("Components are created with the values they are given", "[scene][entity][components]")
{
	Scene scene;
	const Entity entity = scene.CreateEntity();

	const CircleRendererComponent& circle = entity.AddComponent<CircleRendererComponent>(glm::vec4(1.0f, 0.0f, 0.0f, 1.0f), 0.25f);
	CHECK(circle.Color == glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
	CHECK(circle.Thickness == 0.25f);
	CHECK(circle.Fade == 0.005f);

	Light2DComponent prepared;
	prepared.Type = LightType::Spot;
	prepared.Radius = 9.0f;

	const Light2DComponent& light = entity.AddComponent<Light2DComponent>(prepared);
	CHECK(light.Type == LightType::Spot);
	CHECK(light.Radius == 9.0f);
}

TEST_CASE("An entity has one component of a kind", "[scene][entity][components]")
{
	Scene scene;
	const Entity entity = scene.CreateEntity("Lamp");

	entity.AddComponent<Light2DComponent>().Radius = 2.0f;
	CHECK_THROWS_AS(entity.AddComponent<Light2DComponent>(), AssertionException);
	CHECK(entity.GetComponent<Light2DComponent>().Radius == 2.0f);

	SECTION("a component can be put in the place of the one that is there")
	{
		Light2DComponent replacement;
		replacement.Radius = 7.0f;

		CHECK(entity.AddOrReplaceComponent<Light2DComponent>(replacement).Radius == 7.0f);
		CHECK(entity.GetComponent<Light2DComponent>().Radius == 7.0f);

		// And where there is none, it is added.
		CHECK(entity.AddOrReplaceComponent<TextComponent>().TextString.empty());
		CHECK(entity.HasComponent<TextComponent>());
	}

	SECTION("a component that is not there cannot be used or removed")
	{
		CHECK_THROWS_AS(entity.GetComponent<CameraComponent>(), AssertionException);
		CHECK_THROWS_AS(entity.RemoveComponent<CameraComponent>(), AssertionException);

		entity.RemoveComponent<Light2DComponent>();
		CHECK_THROWS_AS(entity.RemoveComponent<Light2DComponent>(), AssertionException);
		CHECK_THROWS_AS(entity.GetComponent<Light2DComponent>(), AssertionException);
	}
}

TEST_CASE("Entities hold the components of the engine and nothing else", "[scene][entity][components]")
{
	// What every entity has can be read and changed, not added or taken away.
	STATIC_REQUIRE(CanBeRead<IDComponent>);
	STATIC_REQUIRE(CanBeRead<TagComponent>);
	STATIC_REQUIRE(CanBeRead<ActiveComponent>);
	STATIC_REQUIRE(CanBeRead<TransformComponent>);
	STATIC_REQUIRE(CanBeRead<RelationshipComponent>);
	STATIC_REQUIRE_FALSE(CanBeAdded<IDComponent>);
	STATIC_REQUIRE_FALSE(CanBeAdded<TagComponent>);
	STATIC_REQUIRE_FALSE(CanBeAdded<ActiveComponent>);
	STATIC_REQUIRE_FALSE(CanBeAdded<TransformComponent>);
	STATIC_REQUIRE_FALSE(CanBeAdded<RelationshipComponent>);
	STATIC_REQUIRE_FALSE(CanBeRemoved<IDComponent>);
	STATIC_REQUIRE_FALSE(CanBeRemoved<TagComponent>);
	STATIC_REQUIRE_FALSE(CanBeRemoved<ActiveComponent>);
	STATIC_REQUIRE_FALSE(CanBeRemoved<TransformComponent>);
	STATIC_REQUIRE_FALSE(CanBeRemoved<RelationshipComponent>);

	STATIC_REQUIRE(CanBeRead<SpriteRendererComponent>);
	STATIC_REQUIRE(CanBeAdded<SpriteRendererComponent>);
	STATIC_REQUIRE(CanBeRemoved<SpriteRendererComponent>);
	STATIC_REQUIRE(CanBeAdded<CircleRendererComponent>);
	STATIC_REQUIRE(CanBeAdded<TextComponent>);
	STATIC_REQUIRE(CanBeAdded<CameraComponent>);
	STATIC_REQUIRE(CanBeAdded<Light2DComponent>);
	STATIC_REQUIRE(CanBeRemoved<Light2DComponent>);
	STATIC_REQUIRE(CanBeAdded<Rigidbody2DComponent>);
	STATIC_REQUIRE(CanBeRemoved<Rigidbody2DComponent>);
	STATIC_REQUIRE(CanBeAdded<BoxCollider2DComponent>);
	STATIC_REQUIRE(CanBeAdded<CircleCollider2DComponent>);
	STATIC_REQUIRE(CanBeAdded<CapsuleCollider2DComponent>);
	STATIC_REQUIRE(CanBeRemoved<CapsuleCollider2DComponent>);
	STATIC_REQUIRE(CanBeAdded<AudioSourceComponent>);
	STATIC_REQUIRE(CanBeRemoved<AudioSourceComponent>);
	STATIC_REQUIRE(CanBeAdded<AudioListenerComponent>);
	STATIC_REQUIRE(CanBeRemoved<AudioListenerComponent>);

	// A type of the game's own would not be copied, saved or loaded with its entity.
	STATIC_REQUIRE_FALSE(CanBeRead<NotAComponent>);
	STATIC_REQUIRE_FALSE(CanBeAdded<NotAComponent>);
	STATIC_REQUIRE_FALSE(CanBeRemoved<NotAComponent>);
	STATIC_REQUIRE_FALSE(AnyComponent<NotAComponent>);
	STATIC_REQUIRE_FALSE(AnyComponent<int>);

	STATIC_REQUIRE(ComponentName<IDComponent> == "ID");
	STATIC_REQUIRE(ComponentName<TagComponent> == "Tag");
	STATIC_REQUIRE(ComponentName<ActiveComponent> == "Active");
	STATIC_REQUIRE(ComponentName<TransformComponent> == "Transform");
	STATIC_REQUIRE(ComponentName<RelationshipComponent> == "Relationship");
	STATIC_REQUIRE(ComponentName<SpriteRendererComponent> == "SpriteRenderer");
	STATIC_REQUIRE(ComponentName<CircleRendererComponent> == "CircleRenderer");
	STATIC_REQUIRE(ComponentName<TextComponent> == "Text");
	STATIC_REQUIRE(ComponentName<CameraComponent> == "Camera");
	STATIC_REQUIRE(ComponentName<Light2DComponent> == "Light2D");
	STATIC_REQUIRE(ComponentName<Rigidbody2DComponent> == "Rigidbody2D");
	STATIC_REQUIRE(ComponentName<BoxCollider2DComponent> == "BoxCollider2D");
	STATIC_REQUIRE(ComponentName<CircleCollider2DComponent> == "CircleCollider2D");
	STATIC_REQUIRE(ComponentName<CapsuleCollider2DComponent> == "CapsuleCollider2D");
	STATIC_REQUIRE(ComponentName<AudioSourceComponent> == "AudioSource");
	STATIC_REQUIRE(ComponentName<AudioListenerComponent> == "AudioListener");
}

TEST_CASE("The entities with a component can be gone through", "[scene][components]")
{
	Scene scene;
	const Entity plain = scene.CreateEntity("Plain");
	const Entity sprite = scene.CreateEntity("Sprite");
	const Entity both = scene.CreateEntity("Both");

	sprite.AddComponent<SpriteRendererComponent>();
	both.AddComponent<SpriteRendererComponent>();
	both.AddComponent<CircleRendererComponent>();

	std::vector<Entity> withSprite;
	for (const EntityHandle handle : scene.GetAllEntitiesWith<SpriteRendererComponent>())
		withSprite.emplace_back(handle, &scene);

	CHECK(withSprite.size() == 2);
	CHECK(std::find(withSprite.begin(), withSprite.end(), sprite) != withSprite.end());
	CHECK(std::find(withSprite.begin(), withSprite.end(), both) != withSprite.end());

	std::vector<Entity> withBoth;
	for (const EntityHandle handle : scene.GetAllEntitiesWith<SpriteRendererComponent, CircleRendererComponent>())
		withBoth.emplace_back(handle, &scene);

	CHECK(withBoth == std::vector<Entity>{ both });

	size_t all = 0;
	for (const EntityHandle handle : scene.GetAllEntitiesWith<IDComponent>())
	{
		CHECK(Entity(handle, &scene).IsValid());
		all++;
	}
	CHECK(all == 3);

	size_t cameras = 0;
	for ([[maybe_unused]] const EntityHandle handle : scene.GetAllEntitiesWith<CameraComponent>())
		cameras++;
	CHECK(cameras == 0);

	CHECK(plain.IsValid());
}

TEST_CASE("Destroyed entities are gone", "[scene][entity]")
{
	Scene scene;
	const Entity keep = scene.CreateEntity("Keep");
	const Entity entity = scene.CreateEntity("Doomed");
	const Entity copy = entity;
	const UUID uuid = entity.GetUUID();
	entity.AddComponent<SpriteRendererComponent>();

	scene.DestroyEntity(entity);

	CHECK_FALSE(entity.IsValid());
	CHECK_FALSE(copy.IsValid());
	CHECK(keep.IsValid());
	CHECK(scene.GetEntityCount() == 1);
	CHECK_FALSE(scene.FindEntity(uuid).IsValid());
	CHECK_FALSE(scene.FindEntityByName("Doomed").IsValid());
	CHECK(scene.GetRootEntities() == std::vector<Entity>{ keep });

	size_t sprites = 0;
	for ([[maybe_unused]] const EntityHandle handle : scene.GetAllEntitiesWith<SpriteRendererComponent>())
		sprites++;
	CHECK(sprites == 0);

	SECTION("an entity is destroyed once, by the scene it is in")
	{
		Scene other;
		const Entity stranger = other.CreateEntity("Stranger");

		CHECK_THROWS_AS(scene.DestroyEntity(entity), AssertionException);
		CHECK_THROWS_AS(scene.DestroyEntity(Entity()), AssertionException);
		CHECK_THROWS_AS(scene.DestroyEntity(stranger), AssertionException);

		CHECK(stranger.IsValid());
		CHECK(keep.IsValid());
		CHECK(scene.GetEntityCount() == 1);
		CHECK(other.GetEntityCount() == 1);
	}

	SECTION("the entity created next is another one")
	{
		const Entity next = scene.CreateEntity("Next");

		CHECK(next.IsValid());
		CHECK_FALSE(entity.IsValid());
		CHECK(next != entity);
		CHECK((uint64_t)next.GetUUID() != (uint64_t)uuid);
	}
}

TEST_CASE("The handle of a destroyed entity does not come back to life", "[scene][entity]")
{
	Scene scene;
	const Entity first = scene.CreateEntity("First");
	scene.DestroyEntity(first);

	// Every new entity takes the place of the one before. With handles half as wide the
	// count that tells them apart would have come round after 4096 of them.
	bool cameBack = false;
	for (int i = 0; i < 10000; i++)
	{
		const Entity next = scene.CreateEntity("Next");
		cameBack |= first.IsValid() || next == first;
		scene.DestroyEntity(next);
	}

	CHECK_FALSE(cameBack);
	CHECK(scene.GetEntityCount() == 0);
}

TEST_CASE("Entities are arranged in a hierarchy", "[scene][hierarchy]")
{
	Scene scene;
	const Family family(scene);

	CHECK(GetRootNames(scene) == Names{ "A", "B", "C" });
	CHECK(GetChildNames(family.B) == Names{ "B1", "B2" });
	CHECK(GetChildNames(family.B1) == Names{ "B1a" });
	CHECK(GetAllNames(scene) == Names{ "A", "B", "B1", "B1a", "B2", "C" });

	CHECK(family.B1.GetParent() == family.B);
	CHECK(family.B1a.GetParent() == family.B1);
	CHECK_FALSE(family.B.GetParent().IsValid());
	CHECK(family.B.GetParent() == Entity());

	CHECK(family.B.GetChildCount() == 2);
	CHECK(family.B.GetChild(0) == family.B1);
	CHECK(family.B.GetChild(1) == family.B2);
	CHECK(family.A.GetChildCount() == 0);
	CHECK_THROWS_AS(family.B.GetChild(2), AssertionException);
	CHECK_THROWS_AS(family.A.GetChild(0), AssertionException);

	CHECK(family.B1a.IsDescendantOf(family.B1));
	CHECK(family.B1a.IsDescendantOf(family.B));
	CHECK(family.B2.IsDescendantOf(family.B));
	CHECK_FALSE(family.B1a.IsDescendantOf(family.B2));
	CHECK_FALSE(family.B1a.IsDescendantOf(family.A));
	CHECK_FALSE(family.B.IsDescendantOf(family.B1));
	CHECK_FALSE(family.B.IsDescendantOf(family.B));
	CHECK_FALSE(family.B.IsDescendantOf(Entity()));

	CHECK(scene.GetEntityCount() == 6);
}

TEST_CASE("Entities move to another parent", "[scene][hierarchy]")
{
	Scene scene;
	const Family family(scene);

	SECTION("as its last child")
	{
		family.C.SetParent(family.B);

		CHECK(GetRootNames(scene) == Names{ "A", "B" });
		CHECK(GetChildNames(family.B) == Names{ "B1", "B2", "C" });
		CHECK(family.C.GetParent() == family.B);
	}

	SECTION("taking along what is below them")
	{
		family.B1.SetParent(family.A);

		CHECK(GetChildNames(family.A) == Names{ "B1" });
		CHECK(GetChildNames(family.B) == Names{ "B2" });
		CHECK(GetChildNames(family.B1) == Names{ "B1a" });
		CHECK(family.B1a.IsDescendantOf(family.A));
		CHECK_FALSE(family.B1a.IsDescendantOf(family.B));
		CHECK(GetAllNames(scene) == Names{ "A", "B1", "B1a", "B", "B2", "C" });
	}

	SECTION("or to no parent, as the last root")
	{
		family.B1.SetParent(Entity());

		CHECK(GetRootNames(scene) == Names{ "A", "B", "C", "B1" });
		CHECK(GetChildNames(family.B) == Names{ "B2" });
		CHECK_FALSE(family.B1.GetParent().IsValid());
		CHECK(GetChildNames(family.B1) == Names{ "B1a" });
	}

	SECTION("and keep their place when they have that parent already")
	{
		family.B1.SetParent(family.B);
		CHECK(GetChildNames(family.B) == Names{ "B1", "B2" });

		family.A.SetParent(Entity());
		CHECK(GetRootNames(scene) == Names{ "A", "B", "C" });
	}

	CHECK(scene.GetEntityCount() == 6);
}

TEST_CASE("The hierarchy cannot be tied into a loop", "[scene][hierarchy]")
{
	Scene scene;
	Scene otherScene;
	const Family family(scene);
	const Entity stranger = otherScene.CreateEntity("Stranger");
	const Entity gone = scene.CreateEntity("Gone");
	scene.DestroyEntity(gone);

	CHECK_THROWS_AS(family.B.SetParent(family.B), AssertionException);
	CHECK_THROWS_AS(family.B.SetParent(family.B1), AssertionException);
	CHECK_THROWS_AS(family.B.SetParent(family.B1a), AssertionException);

	// Nor can it take in what is not part of the scene.
	CHECK_THROWS_AS(family.A.SetParent(stranger), AssertionException);
	CHECK_THROWS_AS(family.A.SetParent(gone), AssertionException);
	CHECK_THROWS_AS(stranger.SetParent(family.A), AssertionException);

	CHECK(GetAllNames(scene) == Names{ "A", "B", "B1", "B1a", "B2", "C" });
	CHECK(family.B1.GetParent() == family.B);
	CHECK_FALSE(family.B.GetParent().IsValid());
	CHECK_FALSE(stranger.GetParent().IsValid());
}

TEST_CASE("Siblings have an order that can be changed", "[scene][hierarchy]")
{
	Scene scene;
	const Family family(scene);
	const Entity third = scene.CreateEntity("B3");
	third.SetParent(family.B);

	CHECK(family.B1.GetSiblingIndex() == 0);
	CHECK(family.B2.GetSiblingIndex() == 1);
	CHECK(third.GetSiblingIndex() == 2);
	CHECK(family.A.GetSiblingIndex() == 0);
	CHECK(family.C.GetSiblingIndex() == 2);

	SECTION("among the children of an entity")
	{
		third.SetSiblingIndex(0);
		CHECK(GetChildNames(family.B) == Names{ "B3", "B1", "B2" });
		CHECK(third.GetSiblingIndex() == 0);
		CHECK(family.B2.GetSiblingIndex() == 2);

		third.SetSiblingIndex(1);
		CHECK(GetChildNames(family.B) == Names{ "B1", "B3", "B2" });

		third.SetSiblingIndex(2);
		CHECK(GetChildNames(family.B) == Names{ "B1", "B2", "B3" });

		// A place it has already.
		third.SetSiblingIndex(2);
		CHECK(GetChildNames(family.B) == Names{ "B1", "B2", "B3" });
	}

	SECTION("among the roots")
	{
		family.C.SetSiblingIndex(0);
		CHECK(GetRootNames(scene) == Names{ "C", "A", "B" });
		CHECK(GetAllNames(scene) == Names{ "C", "A", "B", "B1", "B1a", "B2", "B3" });

		family.C.SetSiblingIndex(1);
		CHECK(GetRootNames(scene) == Names{ "A", "C", "B" });
	}

	SECTION("a place past the end is the end")
	{
		family.B1.SetSiblingIndex(3);
		CHECK(GetChildNames(family.B) == Names{ "B2", "B3", "B1" });

		family.B2.SetSiblingIndex(1000);
		CHECK(GetChildNames(family.B) == Names{ "B3", "B1", "B2" });

		family.A.SetSiblingIndex((size_t)-1);
		CHECK(GetRootNames(scene) == Names{ "B", "C", "A" });
	}

	CHECK(scene.GetEntityCount() == 7);
}

TEST_CASE("Every entity is listed in the order of the hierarchy", "[scene][hierarchy]")
{
	Scene scene;
	CHECK(scene.GetEntitiesInOrder().empty());

	const Entity a = scene.CreateEntity("A");
	const Entity b = scene.CreateEntity("B");
	const Entity a2 = scene.CreateEntity("A2");
	const Entity a1 = scene.CreateEntity("A1");
	const Entity a1x = scene.CreateEntity("A1x");
	const Entity b1 = scene.CreateEntity("B1");
	a2.SetParent(a, false);
	a1.SetParent(a, false);
	a1.SetSiblingIndex(0);
	a1x.SetParent(a1, false);
	b1.SetParent(b, false);

	CHECK(GetNames(scene.GetEntitiesInOrder()) == Names{ "A", "A1", "A1x", "A2", "B", "B1" });
	CHECK(scene.GetEntitiesInOrder() == GetAllEntities(scene));

	// A root that moves takes everything below it along.
	b.SetSiblingIndex(0);
	CHECK(GetNames(scene.GetEntitiesInOrder()) == Names{ "B", "B1", "A", "A1", "A1x", "A2" });
}

TEST_CASE("Destroying an entity destroys everything below it", "[scene][hierarchy]")
{
	Scene scene;
	const Family family(scene);

	SECTION("a child")
	{
		scene.DestroyEntity(family.B1);

		CHECK_FALSE(family.B1.IsValid());
		CHECK_FALSE(family.B1a.IsValid());
		CHECK(family.B.IsValid());
		CHECK(family.B2.IsValid());
		CHECK(GetChildNames(family.B) == Names{ "B2" });
		CHECK(GetAllNames(scene) == Names{ "A", "B", "B2", "C" });
		CHECK(scene.GetEntityCount() == 4);
	}

	SECTION("a root")
	{
		const UUID grandchild = family.B1a.GetUUID();
		scene.DestroyEntity(family.B);

		CHECK_FALSE(family.B.IsValid());
		CHECK_FALSE(family.B1.IsValid());
		CHECK_FALSE(family.B2.IsValid());
		CHECK_FALSE(family.B1a.IsValid());
		CHECK_FALSE(scene.FindEntity(grandchild).IsValid());
		CHECK(GetRootNames(scene) == Names{ "A", "C" });
		CHECK(scene.GetEntityCount() == 2);
	}

	SECTION("every entity in turn")
	{
		scene.DestroyEntity(family.B1a);
		scene.DestroyEntity(family.A);
		scene.DestroyEntity(family.C);
		scene.DestroyEntity(family.B2);
		scene.DestroyEntity(family.B);

		CHECK(scene.GetEntityCount() == 0);
		CHECK(scene.GetRootEntities().empty());
		CHECK_FALSE(family.B1.IsValid());
	}
}

TEST_CASE("World transforms combine the transforms of the hierarchy", "[scene][hierarchy][transform]")
{
	Scene scene;
	const Entity parent = CreateAt(scene, "Parent", { 10.0f, 5.0f, 1.0f }, glm::half_pi<float>(), { 2.0f, 2.0f });
	const Entity child = CreateAt(scene, "Child", { 1.0f, 0.0f, 0.5f });
	const Entity grandchild = CreateAt(scene, "Grandchild", { 0.0f, 3.0f, -0.25f }, 0.0f, { 0.5f, 0.5f });
	child.SetParent(parent, false);
	grandchild.SetParent(child, false);

	const glm::mat4 parentTransform = parent.GetComponent<TransformComponent>().GetTransform();
	const glm::mat4 childTransform = child.GetComponent<TransformComponent>().GetTransform();
	const glm::mat4 grandchildTransform = grandchild.GetComponent<TransformComponent>().GetTransform();

	CHECK(parent.GetWorldTransform() == parentTransform);
	CHECK(child.GetWorldTransform() == parentTransform * childTransform);
	CHECK(grandchild.GetWorldTransform() == parentTransform * (childTransform * grandchildTransform));

	// One unit along the X axis of a parent that is turned a quarter and twice the size is
	// two units up.
	const glm::vec3 childPosition(child.GetWorldTransform()[3]);
	CHECK(childPosition.x == Approx(10.0f));
	CHECK(childPosition.y == Approx(7.0f));
	CHECK(childPosition.z == 1.5f);

	// Three units up from there, in the child's space, is six units to the left.
	const glm::vec3 grandchildPosition(grandchild.GetWorldTransform()[3]);
	CHECK(grandchildPosition.x == Approx(4.0f));
	CHECK(grandchildPosition.y == Approx(7.0f));
	CHECK(grandchildPosition.z == 1.25f);

	// Moving the parent moves everything below it.
	parent.GetComponent<TransformComponent>().Translation.x += 100.0f;
	CHECK(grandchild.GetWorldTransform()[3].x == Approx(104.0f));
}

TEST_CASE("Entities keep their place in the world when they get a new parent", "[scene][hierarchy][transform]")
{
	Scene scene;
	const Entity first = CreateAt(scene, "First", { 10.0f, 0.0f, 1.0f }, glm::half_pi<float>(), { 2.0f, 2.0f });
	const Entity second = CreateAt(scene, "Second", { -5.0f, 3.0f, 0.25f }, -0.5f, { 0.5f, 0.5f });
	const Entity child = CreateAt(scene, "Child", { 1.0f, 2.0f, 0.5f }, 0.4f, { 1.0f, 3.0f });
	child.SetParent(first, false);

	const glm::mat4 world = child.GetWorldTransform();
	const TransformComponent local = child.GetComponent<TransformComponent>();

	SECTION("under another parent")
	{
		child.SetParent(second);

		CHECK(child.GetParent() == second);
		CHECK_MATRIX(child.GetWorldTransform(), world);
		CHECK(child.GetComponent<TransformComponent>().Translation != local.Translation);

		// Depth comes out the same to the last bit: it decides what is in front.
		CHECK(child.GetWorldTransform()[3].z == world[3].z);
	}

	SECTION("under no parent")
	{
		child.SetParent(Entity());

		CHECK_MATRIX(child.GetWorldTransform(), world);
		CHECK_MATRIX(child.GetComponent<TransformComponent>().GetTransform(), world);
		CHECK(child.GetWorldTransform()[3].z == world[3].z);
	}

	SECTION("under a parent that mirrors")
	{
		const Entity mirror = CreateAt(scene, "Mirror", { 3.0f, 3.0f, 0.0f }, 0.3f, { -2.0f, 2.0f });
		child.SetParent(mirror);

		CHECK_MATRIX(child.GetWorldTransform(), world);
	}

	SECTION("unless they are asked to keep their transform instead")
	{
		child.SetParent(second, false);

		const TransformComponent& transform = child.GetComponent<TransformComponent>();
		CHECK(transform.Translation == local.Translation);
		CHECK(transform.Rotation == local.Rotation);
		CHECK(transform.Scale == local.Scale);
		CHECK_FALSE(MatricesMatch(child.GetWorldTransform(), world));
	}

	SECTION("under a parent without size they keep their transform: there is no place to keep")
	{
		const Entity flat = CreateAt(scene, "Flat", { 1.0f, 1.0f, 0.0f }, 0.0f, { 0.0f, 1.0f });
		child.SetParent(flat);

		CHECK(child.GetParent() == flat);

		const TransformComponent& transform = child.GetComponent<TransformComponent>();
		CHECK(transform.Translation == local.Translation);
		CHECK(transform.Rotation == local.Rotation);
		CHECK(transform.Scale == local.Scale);
	}
}

TEST_CASE("Entities can be placed in the world whatever they are children of", "[scene][hierarchy][transform]")
{
	Scene scene;
	const Entity parent = CreateAt(scene, "Parent", { 4.0f, -2.0f, 2.0f }, 1.2f, { 3.0f, 3.0f });
	const Entity child = scene.CreateEntity("Child");
	child.SetParent(parent, false);

	TransformComponent target;
	target.Translation = { -7.0f, 8.0f, 0.5f };
	target.Rotation = -0.9f;
	target.Scale = { 2.0f, 5.0f };

	SECTION("below a parent that keeps shapes")
	{
		REQUIRE(child.SetWorldTransform(target.GetTransform()));
		CHECK_MATRIX(child.GetWorldTransform(), target.GetTransform());
		CHECK(child.GetWorldTransform()[3].z == 0.5f);

		// The parent stays as it is.
		CHECK(parent.GetComponent<TransformComponent>().Translation == glm::vec3(4.0f, -2.0f, 2.0f));
	}

	SECTION("without a parent, where the world transform is the transform")
	{
		REQUIRE(parent.SetWorldTransform(target.GetTransform()));

		const TransformComponent& transform = parent.GetComponent<TransformComponent>();
		CHECK(transform.Translation == target.Translation);
		CHECK(transform.Rotation == Approx(target.Rotation));
		CHECK(transform.Scale.x == Approx(target.Scale.x));
		CHECK(transform.Scale.y == Approx(target.Scale.y));
	}

	SECTION("below a parent that is turned and scaled unevenly, as nearly as a transform can")
	{
		parent.GetComponent<TransformComponent>().Scale = { 4.0f, 1.0f };

		REQUIRE(child.SetWorldTransform(target.GetTransform()));

		// The place is right. The shape is the nearest one a transform has.
		const glm::mat4 world = child.GetWorldTransform();
		CHECK(world[3].x == Approx(target.Translation.x).margin(1e-4));
		CHECK(world[3].y == Approx(target.Translation.y).margin(1e-4));
		CHECK(world[3].z == target.Translation.z);
		CHECK_FALSE(MatricesMatch(world, target.GetTransform()));
	}

	SECTION("except below a parent without size")
	{
		parent.GetComponent<TransformComponent>().Scale = { 0.0f, 0.0f };
		child.GetComponent<TransformComponent>().Translation = { 1.0f, 2.0f, 3.0f };

		CHECK_FALSE(child.SetWorldTransform(target.GetTransform()));
		CHECK(child.GetComponent<TransformComponent>().Translation == glm::vec3(1.0f, 2.0f, 3.0f));
		CHECK(child.GetComponent<TransformComponent>().Rotation == 0.0f);
		CHECK(child.GetComponent<TransformComponent>().Scale == glm::vec2(1.0f, 1.0f));
	}
}

TEST_CASE("Entities take part in a scene while they and everything above them are active", "[scene][hierarchy]")
{
	Scene scene;
	const Family family(scene);

	family.B1.SetActive(false);

	CHECK_FALSE(family.B1.IsActive());
	CHECK_FALSE(family.B1.IsActiveInHierarchy());
	CHECK_FALSE(family.B1.GetComponent<ActiveComponent>().Active);

	// What is below says of itself that it is active, and does not take part all the same.
	CHECK(family.B1a.IsActive());
	CHECK_FALSE(family.B1a.IsActiveInHierarchy());

	// What is above and beside is not affected.
	CHECK(family.B.IsActiveInHierarchy());
	CHECK(family.B2.IsActiveInHierarchy());
	CHECK(family.A.IsActiveInHierarchy());

	family.B.SetActive(false);
	family.B1.SetActive(true);
	CHECK_FALSE(family.B1.IsActiveInHierarchy());
	CHECK_FALSE(family.B1a.IsActiveInHierarchy());
	CHECK_FALSE(family.B2.IsActiveInHierarchy());

	// Taken out from under what is switched off, an entity takes part again.
	family.B1.SetParent(Entity());
	CHECK(family.B1.IsActiveInHierarchy());
	CHECK(family.B1a.IsActiveInHierarchy());

	family.B.SetActive(true);
	CHECK(family.B2.IsActiveInHierarchy());
}

TEST_CASE("Entities are found by name, the first of the hierarchy first", "[scene][hierarchy]")
{
	Scene scene;
	CHECK_FALSE(scene.FindEntityByName("Anything").IsValid());

	const Family family(scene);
	CHECK(scene.FindEntityByName("B1a") == family.B1a);
	CHECK(scene.FindEntityByName("C") == family.C);
	CHECK_FALSE(scene.FindEntityByName("b1a").IsValid());
	CHECK_FALSE(scene.FindEntityByName("B1").GetName().empty());
	CHECK_FALSE(scene.FindEntityByName("").IsValid());

	// Two with one name: the child of an earlier root comes before a later root.
	family.B1a.SetName("Twin");
	family.C.SetName("Twin");
	CHECK(scene.FindEntityByName("Twin") == family.B1a);

	family.C.SetSiblingIndex(0);
	CHECK(scene.FindEntityByName("Twin") == family.C);

	scene.DestroyEntity(family.C);
	CHECK(scene.FindEntityByName("Twin") == family.B1a);

	// Names do not have to be there at all.
	family.A.SetName("");
	CHECK(scene.FindEntityByName("") == family.A);
}

TEST_CASE("The primary camera is the first active one of the hierarchy", "[scene][camera]")
{
	Scene scene;
	const Family family(scene);
	CHECK_FALSE(scene.GetPrimaryCameraEntity().IsValid());

	SECTION("a camera that is not primary does not count")
	{
		family.A.AddComponent<CameraComponent>().Primary = false;
		CHECK_FALSE(scene.GetPrimaryCameraEntity().IsValid());

		family.A.GetComponent<CameraComponent>().Primary = true;
		CHECK(scene.GetPrimaryCameraEntity() == family.A);
	}

	SECTION("a camera that is not active does not count")
	{
		family.B1a.AddComponent<CameraComponent>();
		CHECK(scene.GetPrimaryCameraEntity() == family.B1a);

		family.B1a.SetActive(false);
		CHECK_FALSE(scene.GetPrimaryCameraEntity().IsValid());

		family.B1a.SetActive(true);
		family.B.SetActive(false);
		CHECK_FALSE(scene.GetPrimaryCameraEntity().IsValid());

		family.B.SetActive(true);
		CHECK(scene.GetPrimaryCameraEntity() == family.B1a);
	}

	SECTION("of several, the first in the hierarchy is it")
	{
		// Added in an order that is not that of the hierarchy.
		family.C.AddComponent<CameraComponent>();
		family.B2.AddComponent<CameraComponent>();
		family.B1a.AddComponent<CameraComponent>();
		CHECK(scene.GetPrimaryCameraEntity() == family.B1a);

		family.B1a.GetComponent<CameraComponent>().Primary = false;
		CHECK(scene.GetPrimaryCameraEntity() == family.B2);

		family.B2.SetActive(false);
		CHECK(scene.GetPrimaryCameraEntity() == family.C);

		family.B2.SetActive(true);
		family.C.SetSiblingIndex(0);
		CHECK(scene.GetPrimaryCameraEntity() == family.C);

		scene.DestroyEntity(family.C);
		CHECK(scene.GetPrimaryCameraEntity() == family.B2);

		family.B2.RemoveComponent<CameraComponent>();
		CHECK_FALSE(scene.GetPrimaryCameraEntity().IsValid());
	}
}

TEST_CASE("The scene is heard from its first active listener, or from its primary camera", "[scene][audio]")
{
	Scene scene;
	const Family family(scene);
	CHECK_FALSE(scene.GetAudioListenerEntity().IsValid());

	SECTION("without a listener, the primary camera listens")
	{
		family.C.AddComponent<CameraComponent>();
		CHECK(scene.GetAudioListenerEntity() == family.C);

		family.C.GetComponent<CameraComponent>().Primary = false;
		CHECK_FALSE(scene.GetAudioListenerEntity().IsValid());

		family.C.GetComponent<CameraComponent>().Primary = true;
		family.B2.AddComponent<AudioListenerComponent>();
		CHECK(scene.GetAudioListenerEntity() == family.B2);

		family.B2.RemoveComponent<AudioListenerComponent>();
		CHECK(scene.GetAudioListenerEntity() == family.C);
	}

	SECTION("a listener that is not active does not count")
	{
		family.B1a.AddComponent<AudioListenerComponent>();
		CHECK(scene.GetAudioListenerEntity() == family.B1a);

		family.B.SetActive(false);
		CHECK_FALSE(scene.GetAudioListenerEntity().IsValid());

		family.A.AddComponent<CameraComponent>();
		CHECK(scene.GetAudioListenerEntity() == family.A);

		family.B.SetActive(true);
		CHECK(scene.GetAudioListenerEntity() == family.B1a);
	}

	SECTION("of several, the first in the hierarchy is it")
	{
		// Added in an order that is not that of the hierarchy.
		family.C.AddComponent<AudioListenerComponent>();
		family.B2.AddComponent<AudioListenerComponent>();
		family.B1a.AddComponent<AudioListenerComponent>();
		CHECK(scene.GetAudioListenerEntity() == family.B1a);

		family.B1a.SetActive(false);
		CHECK(scene.GetAudioListenerEntity() == family.B2);

		family.C.SetSiblingIndex(0);
		CHECK(scene.GetAudioListenerEntity() == family.C);

		scene.DestroyEntity(family.C);
		CHECK(scene.GetAudioListenerEntity() == family.B2);
	}
}

TEST_CASE("Duplicating an entity copies it with everything below it", "[scene][hierarchy][copy]")
{
	Scene scene;
	const Entity before = scene.CreateEntity("Before");
	const Entity original = CreateEntityWithEverything(scene, "Original", 1);
	const Entity child = CreateEntityWithEverything(scene, "Child", 2);
	const Entity grandchild = CreateEntityWithEverything(scene, "Grandchild", 3);
	const Entity sibling = scene.CreateEntity("Sibling");
	const Entity after = scene.CreateEntity("After");
	child.SetParent(original, false);
	grandchild.SetParent(child, false);
	sibling.SetParent(original, false);

	SECTION("a root")
	{
		const Entity copy = scene.DuplicateEntity(original);

		REQUIRE(copy.IsValid());
		CHECK(copy != original);
		CHECK(scene.GetEntityCount() == 10);
		CheckSameEntities(GetHierarchy(copy), GetHierarchy(original), false);

		// The copy comes right after what it is a copy of.
		CHECK(GetRootNames(scene) == Names{ "Before", "Original", "Original", "After" });
		CHECK(scene.GetRootEntities()[2] == copy);
		CHECK(GetChildNames(copy) == Names{ "Child", "Sibling" });
		CHECK(before.IsValid());
		CHECK(after.IsValid());
	}

	SECTION("a child")
	{
		const Entity copy = scene.DuplicateEntity(child);

		CHECK(copy.GetParent() == original);
		CHECK(GetChildNames(original) == Names{ "Child", "Child", "Sibling" });
		CHECK(original.GetChild(1) == copy);
		CHECK(scene.GetEntityCount() == 8);
		CheckSameEntities(GetHierarchy(copy), GetHierarchy(child), false);
	}

	SECTION("the last of its siblings")
	{
		const Entity copy = scene.DuplicateEntity(after);

		CHECK(GetRootNames(scene) == Names{ "Before", "Original", "After", "After" });
		CHECK(scene.GetRootEntities()[3] == copy);
	}

	SECTION("the copy and the original lead lives of their own")
	{
		const Entity copy = scene.DuplicateEntity(original);

		copy.SetName("Copy");
		copy.GetComponent<TransformComponent>().Translation = { 99.0f, 99.0f, 99.0f };
		copy.GetComponent<SpriteRendererComponent>().SortingLayer = 99;
		copy.GetComponent<TextComponent>().TextString = "Changed";
		copy.RemoveComponent<Light2DComponent>();
		scene.DestroyEntity(copy.GetChild(0));

		CHECK(original.GetName() == "Original");
		CHECK(original.GetComponent<TransformComponent>().Translation == glm::vec3(2.5f, -2.25f, 0.25f));
		CHECK(original.GetComponent<SpriteRendererComponent>().SortingLayer == 4);
		CHECK(original.GetComponent<TextComponent>().TextString == "Score: 1\nLives: 3");
		CHECK(original.HasComponent<Light2DComponent>());
		CHECK(GetChildNames(original) == Names{ "Child", "Sibling" });
		CHECK(grandchild.IsValid());

		scene.DestroyEntity(original);
		CHECK(copy.IsValid());
		CHECK(GetChildNames(copy) == Names{ "Sibling" });
	}

	SECTION("only an entity of the scene can be duplicated")
	{
		Scene other;
		const Entity stranger = other.CreateEntity("Stranger");

		CHECK_THROWS_AS(scene.DuplicateEntity(stranger), AssertionException);
		CHECK_THROWS_AS(scene.DuplicateEntity(Entity()), AssertionException);
		CHECK(scene.GetEntityCount() == 6);
		CHECK(other.GetEntityCount() == 1);
	}
}

TEST_CASE("Entities are copied from one scene into another", "[scene][hierarchy][copy]")
{
	Scene source;
	const Entity original = CreateEntityWithEverything(source, "Original", 4);
	const Entity child = CreateEntityWithEverything(source, "Child", 5);
	child.SetParent(original, false);

	Scene scene;
	const Entity resident = scene.CreateEntity("Resident");

	SECTION("as a root")
	{
		const Entity copy = scene.CopyEntity(original);

		REQUIRE(copy.IsValid());
		CHECK(copy.GetScene() == &scene);
		CHECK(GetRootNames(scene) == Names{ "Resident", "Original" });
		CHECK(scene.GetEntityCount() == 3);
		CheckSameEntities(GetHierarchy(copy), GetHierarchy(original), false);

		// The source is none the wiser.
		CHECK(source.GetEntityCount() == 2);
		CHECK(original.IsValid());
	}

	SECTION("as a child")
	{
		const Entity copy = scene.CopyEntity(original, resident);

		CHECK(copy.GetParent() == resident);
		CHECK(GetChildNames(resident) == Names{ "Original" });
		CheckSameEntities(GetHierarchy(copy), GetHierarchy(original), false);

		// No entity for a parent is no parent.
		const Entity root = scene.CopyEntity(child, Entity());
		CHECK_FALSE(root.GetParent().IsValid());
		CHECK(GetRootNames(scene) == Names{ "Resident", "Child" });
	}

	SECTION("several times, each copy with identifiers of its own")
	{
		const Entity first = scene.CopyEntity(original);
		const Entity second = scene.CopyEntity(original);

		CHECK(scene.GetEntityCount() == 5);
		CheckSameEntities(GetHierarchy(second), GetHierarchy(first), false);
	}

	SECTION("within a scene, even to below themselves")
	{
		const Entity copy = source.CopyEntity(original, child);

		CHECK(copy.GetParent() == child);
		CHECK(source.GetEntityCount() == 4);
		CHECK(GetNames(GetAllEntities(source)) == Names{ "Original", "Child", "Original", "Child" });
		CHECK(copy.GetChildCount() == 1);
		CHECK(copy.GetChild(0).GetChildCount() == 0);
	}

	SECTION("only what exists is copied, to below what is part of the scene")
	{
		Scene third;
		const Entity stranger = third.CreateEntity("Stranger");
		const Entity gone = source.CreateEntity("Gone");
		source.DestroyEntity(gone);

		CHECK_THROWS_AS(scene.CopyEntity(gone), AssertionException);
		CHECK_THROWS_AS(scene.CopyEntity(Entity()), AssertionException);
		CHECK_THROWS_AS(scene.CopyEntity(original, stranger), AssertionException);
		CHECK_THROWS_AS(scene.CopyEntity(original, gone), AssertionException);
		CHECK_THROWS_AS(scene.CopyEntity(original, original), AssertionException);

		CHECK(scene.GetEntityCount() == 1);
		CHECK(third.GetEntityCount() == 1);
	}
}

TEST_CASE("Copies name the copies of the entities that their scripts name", "[scene][hierarchy][copy]")
{
	// A guard whose script names itself, the entity below it, an entity beside it and
	// entities that do not exist; the one below names the guard.
	Scene scene;
	const Entity outside = scene.CreateEntity("Outside");
	const Entity guard = scene.CreateEntity("Guard");
	const Entity post = scene.CreateEntity("Post");
	post.SetParent(guard, false);

	ScriptComponent& script = guard.AddComponent<ScriptComponent>();
	script.File = "Scripts/Guard.py";
	script.ClassName = "Guard";
	script.Fields["Self"] = guard.GetUUID();
	script.Fields["Post"] = post.GetUUID();
	script.Fields["Outside"] = outside.GetUUID();
	script.Fields["Nobody"] = UUID::Null();
	script.Fields["Missing"] = UUID(12345);
	script.Fields["Count"] = int64_t(3);
	post.AddComponent<ScriptComponent>(ScriptComponent{ "Scripts/Post.py", "Post", { { "Guard", guard.GetUUID() } } });

	const auto checkCopy = [&](Entity copy)
	{
		REQUIRE(copy);
		REQUIRE(copy.GetChildCount() == 1);
		const Entity copiedPost = copy.GetChild(0);
		CHECK(copy.GetUUID() != guard.GetUUID());

		const std::map<std::string, ScriptFieldValue>& fields = copy.GetComponent<ScriptComponent>().Fields;
		CHECK(fields.at("Self") == ScriptFieldValue(copy.GetUUID()));
		CHECK(fields.at("Post") == ScriptFieldValue(copiedPost.GetUUID()));
		CHECK(fields.at("Outside") == ScriptFieldValue(outside.GetUUID()));
		CHECK(fields.at("Nobody") == ScriptFieldValue(UUID::Null()));
		CHECK(fields.at("Missing") == ScriptFieldValue(UUID(12345)));
		CHECK(fields.at("Count") == ScriptFieldValue(int64_t(3)));
		CHECK(copiedPost.GetComponent<ScriptComponent>().Fields.at("Guard") == ScriptFieldValue(copy.GetUUID()));

		// The originals name what they named.
		CHECK(guard.GetComponent<ScriptComponent>().Fields.at("Self") == ScriptFieldValue(guard.GetUUID()));
		CHECK(post.GetComponent<ScriptComponent>().Fields.at("Guard") == ScriptFieldValue(guard.GetUUID()));
	};

	SECTION("duplicated in the scene")
	{
		checkCopy(scene.DuplicateEntity(guard));
	}

	SECTION("copied into another scene")
	{
		Scene other;
		checkCopy(other.CopyEntity(guard));
	}

	SECTION("copied with the whole scene, whose entities keep their identifiers")
	{
		const Ref<Scene> copy = Scene::Copy(scene);
		const Entity copiedGuard = copy->FindEntity(guard.GetUUID());
		REQUIRE(copiedGuard);
		CHECK(copiedGuard.GetComponent<ScriptComponent>().Fields == script.Fields);
	}
}

TEST_CASE("A scene can be copied whole", "[scene][copy]")
{
	Scene scene;
	scene.SetAmbientColor({ 0.25f, 0.5f, 0.75f });

	const Entity first = CreateEntityWithEverything(scene, "First", 1);
	const Entity second = CreateEntityWithEverything(scene, "Second", 2);
	const Entity child = CreateEntityWithEverything(scene, "Child", 3);
	const Entity grandchild = scene.CreateEntity("Grandchild");
	const Entity last = scene.CreateEntity("Last");
	child.SetParent(first, false);
	grandchild.SetParent(child, false);
	last.SetSiblingIndex(0);

	const Ref<Scene> copy = Scene::Copy(scene);

	REQUIRE(copy);
	CheckSameScene(*copy, scene);
	CHECK(GetNames(GetAllEntities(*copy)) == Names{ "Last", "First", "Child", "Grandchild", "Second" });
	CHECK(copy->FindEntity(child.GetUUID()).GetName() == "Child");
	CHECK(copy->FindEntity(child.GetUUID()) != child);

	SECTION("the copy and the original lead lives of their own")
	{
		copy->DestroyEntity(copy->FindEntity(first.GetUUID()));
		copy->FindEntity(second.GetUUID()).SetName("Changed");
		copy->SetAmbientColor({ 0.0f, 0.0f, 0.0f });

		CHECK(scene.GetEntityCount() == 5);
		CHECK(first.IsValid());
		CHECK(second.GetName() == "Second");
		CHECK(scene.GetAmbientColor() == glm::vec3(0.25f, 0.5f, 0.75f));

		const UUID secondID = second.GetUUID();
		scene.DestroyEntity(second);
		CHECK(copy->FindEntity(secondID).IsValid());
	}

	SECTION("an empty scene has an empty copy")
	{
		const Scene empty;
		const Ref<Scene> emptyCopy = Scene::Copy(empty);

		REQUIRE(emptyCopy);
		CHECK(emptyCopy->GetEntityCount() == 0);
		CHECK(emptyCopy->GetRootEntities().empty());
		CHECK(emptyCopy->GetAmbientColor() == glm::vec3(1.0f, 1.0f, 1.0f));
	}
}

TEST_CASE("A scene has an ambient color", "[scene]")
{
	Scene scene;
	CHECK(scene.GetAmbientColor() == glm::vec3(1.0f, 1.0f, 1.0f));

	scene.SetAmbientColor({ 0.1f, 0.2f, 0.3f });
	CHECK(scene.GetAmbientColor() == glm::vec3(0.1f, 0.2f, 0.3f));
}

TEST_CASE("Hierarchies can be deeper than the call stack", "[scene][hierarchy]")
{
	// A function that calls itself once for every level does not get to the bottom of this
	// hierarchy on a stack this small.
	RunWithSmallStack([]()
	{
		Scene scene;
		const Entity top = scene.CreateEntity("Top");

		Entity bottom = top;
		for (size_t i = 1; i < SmallStackDepth; i++)
		{
			const Entity link = scene.CreateEntity("Link");
			link.GetComponent<TransformComponent>().Translation.x = 1.0f;
			link.SetParent(bottom, false);
			bottom = link;
		}
		bottom.SetName("Bottom");

		CHECK(scene.GetEntityCount() == SmallStackDepth);
		CHECK(bottom.IsDescendantOf(top));
		CHECK(bottom.GetWorldTransform()[3].x == (float)(SmallStackDepth - 1));
		CHECK(scene.FindEntityByName("Bottom") == bottom);
		CHECK(scene.GetEntitiesInOrder() == GetAllEntities(scene));

		CHECK(bottom.IsActiveInHierarchy());
		top.SetActive(false);
		CHECK_FALSE(bottom.IsActiveInHierarchy());

		// The bottom cannot become the parent of the top.
		CHECK_THROWS_AS(top.SetParent(bottom), AssertionException);

		bottom.AddComponent<CameraComponent>();
		CHECK_FALSE(scene.GetPrimaryCameraEntity().IsValid());
		top.SetActive(true);
		CHECK(scene.GetPrimaryCameraEntity() == bottom);

		// Two listeners make the scene search its hierarchy for the first one.
		bottom.AddComponent<AudioListenerComponent>();
		bottom.GetParent().AddComponent<AudioListenerComponent>();
		CHECK(scene.GetAudioListenerEntity() == bottom.GetParent());

		const Ref<Scene> copy = Scene::Copy(scene);
		CHECK(copy->GetEntityCount() == SmallStackDepth);
		CHECK(copy->FindEntityByName("Bottom").GetWorldTransform()[3].x == (float)(SmallStackDepth - 1));

		const Entity duplicate = scene.DuplicateEntity(top);
		CHECK(scene.GetEntityCount() == 2 * SmallStackDepth);

		scene.DestroyEntity(top);
		CHECK_FALSE(bottom.IsValid());
		CHECK(scene.GetEntityCount() == SmallStackDepth);

		scene.DestroyEntity(duplicate);
		CHECK(scene.GetEntityCount() == 0);
	});
}

TEST_CASE("A scene holds a great many entities", "[scene]")
{
	constexpr size_t c_Count = 20000;

	Scene scene;
	std::vector<Entity> entities;
	entities.reserve(c_Count);
	for (size_t i = 0; i < c_Count; i++)
		entities.push_back(scene.CreateEntity("Entity"));

	CHECK(scene.GetEntityCount() == c_Count);
	CHECK(scene.GetRootEntities().size() == c_Count);
	CHECK(entities.back().GetSiblingIndex() == c_Count - 1);

	// The oldest first, which is what a game does with bullets and sparks.
	for (size_t i = 0; i < c_Count / 2; i++)
		scene.DestroyEntity(entities[i]);

	CHECK(scene.GetEntityCount() == c_Count / 2);
	CHECK(scene.GetRootEntities().front() == entities[c_Count / 2]);

	// And the newest first.
	for (size_t i = c_Count; i > c_Count / 2; i--)
		scene.DestroyEntity(entities[i - 1]);

	CHECK(scene.GetEntityCount() == 0);
	CHECK(scene.GetRootEntities().empty());
}

TEST_CASE("Components are equal when all their members are", "[scene][components]")
{
	Scene scene;
	const Entity entity = CreateEntityWithEverything(scene, "Entity", 1);
	const Entity same = CreateEntityWithEverything(scene, "Same", 1);
	const Entity different = CreateEntityWithEverything(scene, "Different", 2);

	const auto check = [&]<typename T>()
	{
		INFO(ComponentName<T>);
		CHECK(entity.GetComponent<T>() == same.GetComponent<T>());
		CHECK_FALSE(entity.GetComponent<T>() == different.GetComponent<T>());
		CHECK(T() == T());
	};

	// The transform, and every component that entities can have besides the ones all have.
	check.operator()<TransformComponent>();
	[&]<typename... C>(ComponentGroup<C...>)
	{
		(check.operator()<C>(), ...);
	}(OptionalComponents());

	// One member is enough to tell two components apart.
	SpriteRendererComponent sprite = entity.GetComponent<SpriteRendererComponent>();
	sprite.OrderInLayer++;
	CHECK_FALSE(sprite == entity.GetComponent<SpriteRendererComponent>());

	ScriptComponent script = entity.GetComponent<ScriptComponent>();
	script.Fields["Extra"] = int64_t(1);
	CHECK_FALSE(script == entity.GetComponent<ScriptComponent>());
}
