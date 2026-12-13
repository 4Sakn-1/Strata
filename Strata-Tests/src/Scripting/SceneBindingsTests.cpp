#include "ScriptTestUtils.h"
#include "Audio/AudioTestUtils.h"
#include "Scene/SceneTestUtils.h"

#include <Strata/Audio/SceneAudio.h>
#include <Strata/Physics/PhysicsSettings.h>
#include <Strata/Physics/PhysicsWorld2D.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Lines = std::vector<std::string>;

	// Steps of a sixty-fourth of a second, which floats hold exactly.
	PhysicsSettings GetExactSettings()
	{
		PhysicsSettings settings;
		settings.StepsPerSecond = 64;
		return settings;
	}

	Entity CreateAt(Scene& scene, const std::string& name, const glm::vec2& position)
	{
		const Entity entity = scene.CreateEntity(name);
		entity.GetComponent<TransformComponent>().Translation = { position, 0.0f };
		return entity;
	}

}

TEST_CASE("Scripts see the entities of their scene", "[scripting][bindings][scene]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene scene;
	const Entity player = scene.CreateEntityWithUUID(UUID(42), "Player");
	const Entity off = scene.CreateEntity("Off");
	off.SetActive(false);
	scene.CreateEntity("Below").SetParent(off, false);
	REQUIRE(scene.OnRuntimeStart());

	CHECK(RunPython(R"py(
		import strata
		from strata import Entity, Scene
		from strata_tests import check_raises

		scene, = strata.scenes()
		assert isinstance(scene, Scene)
		player = scene.find_entity_by_name("Player")
		assert isinstance(player, Entity) and player.id == 42 and player.name == "Player"
		assert player.is_valid and bool(player) and player.scene == scene
		assert repr(player) == "<strata.Entity 'Player' 42>", repr(player)

		player.name = "Hero ✓"
		assert player.name == "Hero ✓" and scene.find_entity_by_name("Player") is None

		# Every look-up gives an equal object.
		assert scene.find_entity(42) == player and hash(scene.find_entity(42)) == hash(player)
		assert len({player, scene.find_entity(42), scene.find_entity_by_name("Off")}) == 2
		assert player != scene.find_entity_by_name("Off") and player != 42

		off = scene.find_entity_by_name("Off")
		below = scene.find_entity_by_name("Below")
		assert not off.active and not off.active_in_hierarchy
		assert below.active and not below.active_in_hierarchy
		off.active = True
		assert off.active_in_hierarchy and below.active_in_hierarchy

		# Entities and scenes come from the engine only.
		check_raises(TypeError, None, Entity)
		check_raises(TypeError, None, Scene)
	)py"));

	CHECK(player.GetName() == "Hero ✓");
	CHECK(off.IsActive());
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts arrange the hierarchy of their scene", "[scripting][bindings][scene]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene scene;
	CreateAt(scene, "A", { 10.0f, 0.0f });
	CreateAt(scene, "B", { 1.0f, 2.0f });
	scene.CreateEntity("C");
	REQUIRE(scene.OnRuntimeStart());

	CHECK(RunPython(R"py(
		import strata
		from strata import Vec3
		from strata_tests import check_raises

		scene, = strata.scenes()
		a, b, c = (scene.find_entity_by_name(name) for name in "ABC")
		assert scene.root_entities == [a, b, c] and a.parent is None and a.children == []

		# Setting the parent keeps the entity where it is in the world.
		b.parent = a
		assert b.parent == a and a.children == [b] and scene.root_entities == [a, c]
		assert b.transform.position == Vec3(-9, 2, 0) and b.transform.world_position == Vec3(1, 2, 0)

		# Without keeping its place in the world, the entity moves with its parent.
		c.set_parent(a, keep_world_transform=False)
		assert a.children == [b, c] and c.transform.world_position == Vec3(10, 0, 0)
		assert scene.entities == [a, b, c]

		assert b.sibling_index == 0 and c.sibling_index == 1
		c.sibling_index = 0
		assert a.children == [c, b]
		c.sibling_index = 100
		assert a.children == [b, c] and c.sibling_index == 1
		check_raises(ValueError, "sibling_index cannot be negative, not -1", setattr, c, "sibling_index", -1)

		check_raises(ValueError, "an entity cannot be its own parent", setattr, a, "parent", a)
		check_raises(ValueError, "an entity cannot become a child of one below it", a.set_parent, b)
		check_raises(TypeError, None, setattr, a, "parent", "B")
		assert scene.root_entities == [a]

		b.parent = None
		assert b.parent is None and scene.root_entities == [a, b] and b.transform.position == Vec3(1, 2, 0)
		c.set_parent(None)
		assert scene.root_entities == [a, b, c] and scene.entities == [a, b, c]
	)py"));

	CHECK(GetNames(scene.GetRootEntities()) == Lines{ "A", "B", "C" });
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts create, copy and find entities", "[scripting][bindings][scene]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene scene;
	scene.CreateEntity("Sprite").AddComponent<SpriteRendererComponent>();
	scene.CreateEntity("Body").AddComponent<Rigidbody2DComponent>();
	const Entity both = scene.CreateEntityWithUUID(UUID(7), "Both");
	both.AddComponent<SpriteRendererComponent>().Color = { 1.0f, 0.5f, 0.25f, 1.0f };
	both.AddComponent<Rigidbody2DComponent>();
	scene.CreateEntity("Camera").AddComponent<CameraComponent>();
	scene.CreateEntity("Listener").AddComponent<AudioListenerComponent>();
	REQUIRE(scene.OnRuntimeStart());

	CHECK(RunPython(R"py(
		import strata
		from strata import Rigidbody2D, SpriteRenderer, Vec3, Vec4
		from strata_tests import check_raises

		scene, = strata.scenes()
		assert scene.entity_count == 5

		created = scene.create_entity()
		assert created.name == "Entity" and created.parent is None and created.transform.position == Vec3.ZERO
		child = scene.create_entity("Child", parent=created)
		assert child.parent == created and created.children == [child] and scene.entity_count == 7
		assert [entity.name for entity in scene.root_entities] == ["Sprite", "Body", "Both", "Camera", "Listener", "Entity"]

		assert [entity.name for entity in scene.entities_with(SpriteRenderer)] == ["Sprite", "Both"]
		assert [entity.name for entity in scene.entities_with(SpriteRenderer, Rigidbody2D)] == ["Both"]
		assert scene.entities_with() == scene.entities
		check_raises(TypeError, "<class 'int'> is not a component: components are classes of strata such as strata.SpriteRenderer",
			scene.entities_with, SpriteRenderer, int)

		assert scene.primary_camera.name == "Camera" and scene.audio_listener.name == "Listener"

		# Identifiers are 64-bit numbers without a sign; there is no entity for any other.
		both = scene.find_entity(7)
		assert both.name == "Both"
		for missing in (0, 8, -7, 2 ** 64 + 7):
			assert scene.find_entity(missing) is None, missing
		check_raises(TypeError, None, scene.find_entity, "7")
		assert scene.find_entity_by_name("Nobody") is None

		# A copy comes right after what it copies, with all of its components.
		copy = scene.duplicate_entity(both)
		assert copy != both and copy.name == "Both" and copy.id != both.id
		assert copy.get_component(SpriteRenderer).color == Vec4(1, 0.5, 0.25, 1) and copy.has_component(Rigidbody2D)
		assert [entity.name for entity in scene.root_entities][2:4] == ["Both", "Both"]
		assert scene.entity_count == 8
	)py"));

	CHECK(scene.GetEntityCount() == 8);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts put prefabs into their scene", "[scripting][bindings][scene]")
{
	const ScopedAssetDirectory assets("SceneBindings-Prefabs");
	assets.WriteFile("Prefabs/Crate.stprefab", R"({
		"Entities": [
			{ "ID": "1", "Name": "Crate", "SpriteRenderer": {} },
			{ "ID": "2", "Name": "Lid", "Parent": "1" }
		]
	})");
	const ScopedScriptEngine engine;

	Scene scene;
	scene.CreateEntity("Holder");
	REQUIRE(scene.OnRuntimeStart());

	const PythonResult result = RunPython(R"py(
		import strata
		from strata import SpriteRenderer
		from strata_tests import check_raises

		scene, = strata.scenes()
		crate = scene.instantiate("Prefabs/Crate.stprefab")
		assert crate.name == "Crate" and crate.has_component(SpriteRenderer) and crate.parent is None
		assert [entity.name for entity in crate.children] == ["Lid"]

		holder = scene.find_entity_by_name("Holder")
		second = scene.instantiate("prefabs\\crate.STPREFAB", parent=holder)
		assert second.parent == holder and second != crate and second.id != crate.id

		# What cannot be loaded puts nothing into the scene, and the log says why.
		assert scene.instantiate("Prefabs/Missing.stprefab") is None
		check_raises(ValueError, "'../Crate.stprefab' is not an asset path", scene.instantiate, "../Crate.stprefab")
		check_raises(ValueError, "'' is not an asset path", scene.instantiate, "")
		assert scene.entity_count == 5
	)py");
	CHECK(result);
	REQUIRE(result.Errors.size() == 1);
	CHECK(result.Errors[0].starts_with("Asset 'Prefabs/Missing.stprefab' does not exist in "));
	CHECK(scene.GetEntityCount() == 5);
}

TEST_CASE("Scripts are told when the entities and scenes they hold are gone", "[scripting][bindings][scene]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene scene;
	scene.CreateEntity("Victim");
	scene.CreateEntity("Survivor").AddComponent<SpriteRendererComponent>();
	REQUIRE(scene.OnRuntimeStart());

	// The objects stay in the module of the tests from one piece of code to the next.
	CHECK(RunPython(R"py(
		import strata
		import strata_tests
		from strata import SpriteRenderer

		scene, = strata.scenes()
		victim = scene.find_entity_by_name("Victim")
		survivor = scene.find_entity_by_name("Survivor")
		strata_tests.held = (scene, victim, survivor, survivor.get_component(SpriteRenderer), survivor.transform)

		# Destroyed once the code that destroys it is done.
		victim.destroy()
		victim.destroy()
		assert victim.is_valid and victim.name == "Victim"
	)py"));
	CHECK(scene.GetEntityCount() == 1);

	scene.FindEntityByName("Survivor").RemoveComponent<SpriteRendererComponent>();

	CHECK(RunPython(R"py(
		import strata_tests
		from strata import SpriteRenderer, Vec4
		from strata_tests import check_raises

		scene, victim, survivor, sprite, transform = strata_tests.held
		assert not victim.is_valid and not victim and repr(victim) == "<strata.Entity that no longer exists>"
		assert victim != survivor and victim == victim
		for attribute in ("id", "name", "active", "active_in_hierarchy", "parent", "children", "sibling_index", "scene", "transform", "script"):
			check_raises(RuntimeError, "the entity was destroyed", getattr, victim, attribute)
		check_raises(RuntimeError, "the entity was destroyed", setattr, victim, "name", "Ghost")
		check_raises(RuntimeError, "the entity was destroyed", victim.has_component, SpriteRenderer)
		check_raises(RuntimeError, "the entity was destroyed", victim.add_component, SpriteRenderer)
		check_raises(RuntimeError, "the entity was destroyed", victim.destroy)
		check_raises(RuntimeError, "the entity was destroyed", survivor.set_parent, victim)
		check_raises(RuntimeError, "the entity was destroyed", scene.duplicate_entity, victim)

		# A component that its entity no longer has.
		assert sprite.entity == survivor and repr(sprite) == "<SpriteRenderer of <strata.Entity 'Survivor' %d>>" % survivor.id
		check_raises(RuntimeError, "the entity 'Survivor' no longer has a SpriteRenderer", getattr, sprite, "color")
		check_raises(RuntimeError, "the entity 'Survivor' no longer has a SpriteRenderer", setattr, sprite, "color", Vec4.ONE)
		assert survivor.get_component(SpriteRenderer) is None
	)py"));

	scene.OnRuntimeStop();

	CHECK(RunPython(R"py(
		import strata
		import strata_tests
		from strata_tests import check_raises

		scene, victim, survivor, sprite, transform = strata_tests.held
		assert strata.scenes() == []
		assert repr(scene) == "<strata.Scene that no longer runs>" and repr(survivor) == "<strata.Entity that no longer exists>"
		assert not survivor.is_valid
		for attribute in ("entities", "entity_count", "time", "gravity", "ambient_color"):
			check_raises(RuntimeError, "the scene no longer runs", getattr, scene, attribute)
		check_raises(RuntimeError, "the scene no longer runs", scene.create_entity)
		check_raises(RuntimeError, "the scene no longer runs", getattr, survivor, "name")
		check_raises(RuntimeError, "the scene no longer runs", getattr, transform, "position")
		del strata_tests.held
	)py"));

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts use the entities of their own scene only", "[scripting][bindings][scene]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene first;
	first.CreateEntity("First");
	Scene second;
	second.CreateEntity("Second");
	REQUIRE(first.OnRuntimeStart());
	REQUIRE(second.OnRuntimeStart());

	CHECK(RunPython(R"py(
		import strata
		from strata_tests import check_raises

		first, second = strata.scenes()
		assert first != second and len({first, second, strata.scenes()[0]}) == 2
		assert repr(first).startswith("<strata.Scene ") and repr(first) != repr(second)
		mine = first.find_entity_by_name("First")
		theirs = second.find_entity_by_name("Second")
		assert mine.scene == first and theirs.scene == second and mine != theirs

		check_raises(ValueError, "the parent is an entity of another scene", mine.set_parent, theirs)
		check_raises(ValueError, "the parent is an entity of another scene", setattr, mine, "parent", theirs)
		check_raises(ValueError, "the parent is an entity of another scene", first.create_entity, "Child", theirs)
		check_raises(ValueError, "the entity is an entity of another scene", first.duplicate_entity, theirs)
		assert first.entity_count == 1 and second.entity_count == 1
	)py"));

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts see and change the values of their scene", "[scripting][bindings][scene]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene scene;
	REQUIRE(scene.OnRuntimeStart(GetExactSettings()));
	scene.OnUpdateRuntime(1.0f / 64.0f);
	scene.OnUpdateRuntime(1.0f / 64.0f);

	CHECK(RunPython(R"py(
		import strata
		from strata import Vec2, Vec3
		from strata_tests import check_raises

		scene, = strata.scenes()
		assert scene.time == 0.03125 and scene.fixed_timestep == 0.015625

		assert scene.ambient_color == Vec3(1, 1, 1)
		scene.ambient_color = (0.25, 0.5, 0.75)
		assert scene.ambient_color == Vec3(0.25, 0.5, 0.75)
		check_raises(ValueError, "ambient_color has to be made of finite numbers, not Vec3(nan, 0, 0)",
			setattr, scene, "ambient_color", Vec3(float("nan"), 0, 0))

		assert scene.gravity == Vec2(0, -9.81)
		scene.gravity = Vec2(1, -20)
		assert scene.gravity == Vec2(1, -20)
		check_raises(ValueError, "gravity has to be made of finite numbers, not Vec2(0, -inf)", setattr, scene, "gravity", (0, float("-inf")))
		check_raises(AttributeError, None, setattr, scene, "time", 0)
	)py"));

	CHECK(scene.GetAmbientColor() == glm::vec3(0.25f, 0.5f, 0.75f));
	CHECK(scene.GetPhysicsWorld()->GetGravity() == glm::vec2(1.0f, -20.0f));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts query the physics of their scene", "[scripting][bindings][scene][physics]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	// A floor whose top is at y = 0.5, a trigger on layer 2 above it from 2.5 to 3.5, and a
	// collider below a body.
	Scene scene;
	const Entity ground = scene.CreateEntity("Ground");
	ground.AddComponent<Rigidbody2DComponent>().Type = RigidbodyType::Static;
	ground.AddComponent<BoxCollider2DComponent>().Size = { 20.0f, 1.0f };
	const Entity zone = CreateAt(scene, "Zone", { 0.0f, 3.0f });
	zone.AddComponent<Rigidbody2DComponent>().Type = RigidbodyType::Static;
	BoxCollider2DComponent& trigger = zone.AddComponent<BoxCollider2DComponent>();
	trigger.Size = { 4.0f, 1.0f };
	trigger.IsTrigger = true;
	trigger.CollisionLayers = 0b10;
	const Entity crate = CreateAt(scene, "Crate", { 8.0f, 6.0f });
	crate.AddComponent<Rigidbody2DComponent>().Type = RigidbodyType::Static;
	CreateAt(scene, "Side", { 0.0f, 0.0f }).SetParent(crate, false);
	scene.FindEntityByName("Side").AddComponent<CircleCollider2DComponent>();
	REQUIRE(scene.OnRuntimeStart(GetExactSettings()));
	scene.OnUpdateRuntime(1.0f / 64.0f);

	// Box2D works out where rays hit in floats, relative to the bodies they hit: the points
	// and distances are as precise as floats of the size of the scene.
	CHECK(RunPython(R"py(
		import math
		import strata
		from strata import ALL_LAYERS, RaycastHit, Vec2
		from strata_tests import check_raises

		def close(a, b):
			return all(math.isclose(x, y, abs_tol=1e-5) for x, y in zip(a, b))

		scene, = strata.scenes()
		ground, zone, crate, side = (scene.find_entity_by_name(name) for name in ("Ground", "Zone", "Crate", "Side"))
		assert ALL_LAYERS == 0xFFFFFFFF

		hit = scene.raycast((0, 8.5), (0, -16))
		assert isinstance(hit, RaycastHit) and hit.entity == ground and hit.body == ground
		assert close(hit.point, (0, 0.5)) and close(hit.normal, (0, 1)) and math.isclose(hit.distance, 8, abs_tol=1e-5), hit
		assert repr(hit) == f"<strata.RaycastHit {ground!r} at {hit.point!r}>", repr(hit)

		hit = scene.raycast(Vec2(0, 8.5), Vec2(0, -16), include_triggers=True)
		assert hit.entity == zone and close(hit.point, (0, 3.5)) and math.isclose(hit.distance, 5, abs_tol=1e-5), hit
		assert scene.raycast((0, 8.5), (0, -16), layers=0b10) is None
		assert scene.raycast((0, 8.5), (0, -16), 0b10, True).entity == zone
		assert scene.raycast((0, 8.5), (0, -4)) is None

		# The body of a collider is the nearest entity at or above it with a Rigidbody2D.
		hit = scene.raycast((8, 10), (0, -10))
		assert hit.entity == side and hit.body == crate, hit

		assert scene.overlap_point((0, 0)) == [ground]
		assert scene.overlap_point((0, 3)) == [] and scene.overlap_point((0, 3), include_triggers=True) == [zone]
		assert scene.overlap_point((0, 3), layers=1, include_triggers=True) == []
		assert scene.overlap_circle((0, 1), 0.75) == [ground] and scene.overlap_circle((0, 1.5), 0.75) == []
		assert scene.overlap_box((0, 2), (1, 2)) == [] and scene.overlap_box((0, 2), (1, 2), include_triggers=True) == [zone]
		assert scene.overlap_box((0, 1.5), (6, 0.2)) == []
		assert sorted(e.name for e in scene.overlap_box((0, 1.5), (6, 0.2), rotation=math.pi / 2, include_triggers=True)) == ["Ground", "Zone"]

		check_raises(ValueError, "origin has to be within 1000000 of the origin on each axis", scene.raycast, (2e6, 0), (1, 0))
		check_raises(ValueError, "origin has to be made of finite numbers, not Vec2(nan, 0)", scene.raycast, (float("nan"), 0), (1, 0))
		check_raises(ValueError, "translation has to be made of finite numbers, not Vec2(inf, 0)", scene.raycast, (0, 0), (float("inf"), 0))
		check_raises(ValueError, "layers are the bits of a number from 0 to 4294967295, not -1", scene.raycast, (0, 0), (1, 0), -1)
		check_raises(ValueError, "layers are the bits of a number from 0 to 4294967295, not 4294967296", scene.overlap_point, (0, 0), 2 ** 32)
		check_raises(ValueError, "point has to be within 1000000 of the origin on each axis", scene.overlap_point, (0, -1e7))
		check_raises(ValueError, "center has to be within 1000000 of the origin on each axis", scene.overlap_circle, (0, -2e6), 1)
		check_raises(ValueError, "radius has to be from 0 to 1000000, not -1", scene.overlap_circle, (0, 0), -1)
		check_raises(ValueError, "radius has to be from 0 to 1000000, not inf", scene.overlap_circle, (0, 0), float("inf"))
		check_raises(ValueError, "the parts of size have to be from 0 to 1000000", scene.overlap_box, (0, 0), (1, -1))
		check_raises(ValueError, "the parts of size have to be from 0 to 1000000", scene.overlap_box, (0, 0), (2e6, 1))
		check_raises(ValueError, "rotation has to be a finite number, not nan", scene.overlap_box, (0, 0), (1, 1), float("nan"))
		check_raises(TypeError, None, scene.raycast, (0, 0, 0, 0), (1, 0))
	)py"));

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts play sounds once", "[scripting][bindings][scene][audio]")
{
	const ScopedAssetDirectory assets("SceneBindings-OneShots");
	assets.WriteFile("Audio/Beep.wav", CreateFloatWav(std::vector<float>(480, 0.5f)));
	const ScopedAudioEngine audio;
	const ScopedScriptEngine engine;

	Scene scene;
	REQUIRE(scene.OnRuntimeStart());

	const PythonResult result = RunPython(R"py(
		import strata
		from strata_tests import check_raises

		scene, = strata.scenes()
		scene.play_one_shot("Audio/Beep.wav")
		scene.play_one_shot("audio\\BEEP.wav", volume=0.5, pitch=2)
		scene.play_one_shot("Audio/Beep.wav", 10, 0.0625)
		scene.play_one_shot("Audio/Missing.wav")

		check_raises(ValueError, "volume has to be from 0 to 10, not -1", scene.play_one_shot, "Audio/Beep.wav", -1)
		check_raises(ValueError, "volume has to be from 0 to 10, not 10.5", scene.play_one_shot, "Audio/Beep.wav", 10.5)
		check_raises(ValueError, "volume has to be from 0 to 10, not nan", scene.play_one_shot, "Audio/Beep.wav", float("nan"))
		check_raises(ValueError, "pitch has to be from 0.0625 to 16, not 0", scene.play_one_shot, "Audio/Beep.wav", 1, 0)
		check_raises(ValueError, "pitch has to be from 0.0625 to 16, not 17", scene.play_one_shot, "Audio/Beep.wav", pitch=17)
		check_raises(ValueError, "'/Audio/Beep.wav' is not an asset path", scene.play_one_shot, "/Audio/Beep.wav")
	)py");
	CHECK(result);
	REQUIRE(result.Errors.size() == 1);
	CHECK(result.Errors[0].starts_with("Asset 'Audio/Missing.wav' does not exist in "));

	// The three that could be loaded play.
	CHECK(scene.GetAudio()->GetSoundCount() == 3);
}
