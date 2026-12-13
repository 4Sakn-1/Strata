#include "ScriptTestUtils.h"
#include "Scene/SceneTestUtils.h"

#include <Strata/Physics/PhysicsSettings.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scripting/SceneScripts.h>
#include <Strata/Scripting/ScriptEngine.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Lines = std::vector<std::string>;

	// Steps of a sixty-fourth of a second, which floats hold exactly.
	constexpr float c_Step = 1.0f / 64.0f;

	PhysicsSettings GetExactSettings()
	{
		PhysicsSettings settings;
		settings.StepsPerSecond = 64;
		return settings;
	}

	Entity AddScript(Entity entity, std::string_view file, std::string_view className, std::map<std::string, ScriptFieldValue> fields = {})
	{
		ScriptComponent& script = entity.AddComponent<ScriptComponent>();
		script.File = file;
		script.ClassName = className;
		script.Fields = std::move(fields);
		return entity;
	}

	// What scripts print while a scene starts, moves on by a frame or stops.
	Lines Start(Scene& scene)
	{
		const ScopedLogCapture log;
		REQUIRE(scene.OnRuntimeStart(GetExactSettings()));
		return log.GetClientTexts(LogLevel::Info);
	}

	Lines Update(Scene& scene, float seconds = c_Step)
	{
		const ScopedLogCapture log;
		scene.OnUpdateRuntime(seconds);
		return log.GetClientTexts(LogLevel::Info);
	}

	Lines Stop(Scene& scene)
	{
		const ScopedLogCapture log;
		scene.OnRuntimeStop();
		return log.GetClientTexts(LogLevel::Info);
	}

	Lines Sorted(Lines lines)
	{
		std::sort(lines.begin(), lines.end());
		return lines;
	}

	bool Contains(std::string_view text, std::string_view part)
	{
		return text.find(part) != std::string_view::npos;
	}

	constexpr std::string_view c_Recorder = R"(
		from strata import Script

		class Recorder(Script):
			def __init__(self):
				print(f"{self.entity.name} init")

			def on_create(self):
				print(f"{self.entity.name} create")

			def on_fixed_update(self, timestep):
				print(f"{self.entity.name} fixed {timestep}")

			def on_update(self, timestep):
				print(f"{self.entity.name} update {timestep}")

			def on_destroy(self):
				print(f"{self.entity.name} destroy")
	)";

}

TEST_CASE("Scripts hear of the frames of their scene in order", "[scripting][scene]")
{
	const ScopedAssetDirectory assets("SceneScripts-Order");
	WriteScript(assets, "Scripts/Recorder.py", c_Recorder);
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	// Made in another order than that of the hierarchy, which is A, B below it, Off and C.
	Scene scene;
	const Entity c = AddScript(scene.CreateEntity("C"), "Scripts/Recorder.py", "Recorder");
	const Entity a = AddScript(scene.CreateEntity("A"), "Scripts/Recorder.py", "Recorder");
	const Entity off = AddScript(scene.CreateEntity("Off"), "Scripts/Recorder.py", "Recorder");
	const Entity b = AddScript(scene.CreateEntity("B"), "Scripts/Recorder.py", "Recorder");
	b.SetParent(a);
	c.SetSiblingIndex(2);
	off.SetActive(false);
	scene.CreateEntity("Plain");
	REQUIRE(GetNames(scene.GetEntitiesInOrder()) == Lines{ "A", "B", "Off", "C", "Plain" });

	// Every instance is made before the first on_create runs.
	CHECK(Start(scene) == Lines{ "A init", "B init", "C init", "A create", "B create", "C create" });
	REQUIRE(scene.GetScripts());
	CHECK(scene.GetScripts()->GetInstanceCount() == 3);

	CHECK(Update(scene) == Lines{
		"A fixed 0.015625", "B fixed 0.015625", "C fixed 0.015625",
		"A update 0.015625", "B update 0.015625", "C update 0.015625" });

	// Frames with two steps of the physics, and with none.
	CHECK(Update(scene, 2.0f * c_Step) == Lines{
		"A fixed 0.015625", "B fixed 0.015625", "C fixed 0.015625",
		"A fixed 0.015625", "B fixed 0.015625", "C fixed 0.015625",
		"A update 0.03125", "B update 0.03125", "C update 0.03125" });
	CHECK(Update(scene, 0.0f) == Lines{ "A update 0.0", "B update 0.0", "C update 0.0" });

	// An entity that becomes active gets its instance at the start of the next frame.
	off.SetActive(true);
	CHECK(Update(scene) == Lines{
		"Off init", "Off create",
		"A fixed 0.015625", "B fixed 0.015625", "C fixed 0.015625", "Off fixed 0.015625",
		"A update 0.015625", "B update 0.015625", "C update 0.015625", "Off update 0.015625" });
	CHECK(scene.GetScripts()->GetInstanceCount() == 4);

	// Inactive entities, and those below them, hear of nothing, but keep their instances.
	a.SetActive(false);
	CHECK(Update(scene) == Lines{ "C fixed 0.015625", "Off fixed 0.015625", "C update 0.015625", "Off update 0.015625" });
	CHECK(scene.GetScripts()->GetInstanceCount() == 4);

	a.SetActive(true);
	CHECK(Update(scene) == Lines{
		"A fixed 0.015625", "B fixed 0.015625", "C fixed 0.015625", "Off fixed 0.015625",
		"A update 0.015625", "B update 0.015625", "C update 0.015625", "Off update 0.015625" });

	CHECK(Stop(scene) == Lines{ "A destroy", "B destroy", "C destroy", "Off destroy" });
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts that fail stop and are reported once in every run", "[scripting][scene]")
{
	const ScopedAssetDirectory assets("SceneScripts-Failures");
	WriteScript(assets, "Scripts/Faulty.py", R"(
		from strata import Script

		class Faulty(Script):
			fail_in: str = ""

			def __init__(self):
				self.updates = 0
				self.fail("__init__")

			def fail(self, method):
				if self.fail_in == method:
					raise RuntimeError(f"{self.entity.name} breaks")

			def on_create(self):
				self.fail("on_create")

			def on_fixed_update(self, timestep):
				self.fail("on_fixed_update")

			def on_update(self, timestep):
				self.updates += 1
				print(f"{self.entity.name} update {self.updates}")
				if self.updates == 2:
					self.fail("on_update")

			def on_destroy(self):
				print(f"{self.entity.name} destroy")
	)");
	const ScopedScriptEngine engine;

	Scene scene;
	const auto addFaulty = [&scene](std::string_view name, std::string_view method)
	{
		return AddScript(scene.CreateEntity(name), "Scripts/Faulty.py", "Faulty", { { "fail_in", std::string(method) } });
	};
	const Entity init = addFaulty("Init", "__init__");
	const Entity create = addFaulty("Create", "on_create");
	const Entity fixed = addFaulty("Fixed", "on_fixed_update");
	const Entity update = addFaulty("Update", "on_update");
	const Entity healthy = addFaulty("Healthy", "");
	const Entity lost = AddScript(scene.CreateEntity("Lost"), "Scripts/Lost.py", "Lost");
	const Entity alsoLost = AddScript(scene.CreateEntity("AlsoLost"), "Scripts/Lost.py", "Lost");

	for (int run = 0; run < 2; run++)
	{
		INFO("Run " << run);
		{
			const ScopedLogCapture log;
			CHECK(Start(scene).empty());

			const Lines errors = log.GetTexts(LogLevel::Error);
			REQUIRE(errors.size() == 3);
			CHECK(errors[0].starts_with("The script Faulty of the entity 'Init' failed in __init__ and stops:\nTraceback (most recent call last):\n"));
			CHECK(Contains(errors[0], "File \"Scripts/Faulty.py\", line 12, in fail\n    raise RuntimeError(f\"{self.entity.name} breaks\")\n"));
			CHECK(errors[0].ends_with("\nRuntimeError: Init breaks"));
			// The file is looked for once, although two entities name it.
			CHECK(errors[1] == "The script file 'Scripts/Lost.py' does not exist");
			CHECK(errors[2].starts_with("The script Faulty of the entity 'Create' failed in on_create and stops:\n"));
			CHECK(errors[2].ends_with("\nRuntimeError: Create breaks"));
		}

		{
			const ScopedLogCapture log;
			CHECK(Update(scene) == Lines{ "Update update 1", "Healthy update 1" });

			const Lines errors = log.GetTexts(LogLevel::Error);
			REQUIRE(errors.size() == 1);
			CHECK(errors[0].starts_with("The script Faulty of the entity 'Fixed' failed in on_fixed_update and stops:\n"));
		}

		{
			const ScopedLogCapture log;
			CHECK(Update(scene) == Lines{ "Update update 2", "Healthy update 2" });

			const Lines errors = log.GetTexts(LogLevel::Error);
			REQUIRE(errors.size() == 1);
			CHECK(errors[0].starts_with("The script Faulty of the entity 'Update' failed in on_update and stops:\n"));
			CHECK(errors[0].ends_with("\nRuntimeError: Update breaks"));
		}

		const ScopedErrorCounter errors;
		CHECK(Update(scene) == Lines{ "Healthy update 3" });

		const SceneScripts& scripts = *scene.GetScripts();
		for (const Entity entity : { init, create, fixed, update, lost, alsoLost })
		{
			INFO("Entity " << entity.GetName());
			CHECK(scripts.HasFailed(entity));
		}
		CHECK_FALSE(scripts.HasFailed(healthy));
		CHECK(scripts.GetInstanceCount() == 1);

		// Scripts that failed hear of nothing more, not even of their end.
		CHECK(Stop(scene) == Lines{ "Healthy destroy" });
		CHECK(errors.GetErrorCount() == 0);
	}
}

TEST_CASE("Entities that scripts destroy go once every script has had its turn", "[scripting][scene]")
{
	const ScopedAssetDirectory assets("SceneScripts-Destroy");
	WriteScript(assets, "Scripts/Destroy.py", R"(
		from strata import Entity, Script

		class Destroyer(Script):
			victim: Entity | None = None

			def on_update(self, timestep):
				victim = self.victim
				if victim is not None and victim.is_valid:
					victim.destroy()
					victim.destroy()
					print(f"{victim.name} is still there: {victim.is_valid}")

		class Witness(Script):
			victim: Entity | None = None

			def on_update(self, timestep):
				victim = self.victim
				found = victim.name if victim is not None and victim.is_valid else "nobody"
				print(f"The witness finds {found}")

		class Mourner(Script):
			also: Entity | None = None

			def on_destroy(self):
				parent = self.entity.parent
				print(f"{self.entity.name} goes from {parent.name if parent else None}")
				if self.also is not None:
					self.also.destroy()
	)");
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene scene;
	const Entity victim = AddScript(scene.CreateEntity("Victim"), "Scripts/Destroy.py", "Mourner");
	const Entity bystander = AddScript(scene.CreateEntity("Bystander"), "Scripts/Destroy.py", "Mourner");
	const Entity child = AddScript(scene.CreateEntity("Child"), "Scripts/Destroy.py", "Mourner", { { "also", bystander.GetUUID() } });
	child.SetParent(victim);
	const Entity plain = AddScript(scene.CreateEntity("Plain"), "Scripts/Destroy.py", "Mourner");
	const Entity destroyer = AddScript(scene.CreateEntity("Destroyer"), "Scripts/Destroy.py", "Destroyer", { { "victim", victim.GetUUID() } });
	const Entity witness = AddScript(scene.CreateEntity("Witness"), "Scripts/Destroy.py", "Witness", { { "victim", victim.GetUUID() } });

	CHECK(Start(scene).empty());

	// The victim is still there for the script that comes after the one that destroys it:
	// what is destroyed in an update is there for every script of that update, whatever
	// their order. It goes when all of them have had theirs, and what on_destroy destroys
	// goes as well.
	CHECK(Update(scene) == Lines{ "Victim is still there: True", "The witness finds Victim",
		"Victim goes from None", "Child goes from Victim", "Bystander goes from None" });
	CHECK_FALSE(victim.IsValid());
	CHECK_FALSE(child.IsValid());
	CHECK_FALSE(bystander.IsValid());
	CHECK(destroyer.IsValid());
	CHECK(witness.IsValid());
	CHECK(scene.GetEntityCount() == 3);
	CHECK(Update(scene) == Lines{ "The witness finds nobody" });

	// So do the scripts of entities that the engine destroys.
	{
		const ScopedLogCapture log;
		scene.DestroyEntity(plain);
		CHECK(log.GetClientTexts(LogLevel::Info) == Lines{ "Plain goes from None" });
	}

	CHECK(Stop(scene).empty());
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Entities that scripts destroy go once every script has had the call, whichever it is", "[scripting][scene][physics]")
{
	const ScopedAssetDirectory assets("SceneScripts-DestroyCalls");
	WriteScript(assets, "Scripts/Destroy.py", R"py(
		from strata import Entity, Script

		class Destroyer(Script):
			victim: Entity | None = None
			method: str = ""

			def meet(self, method):
				victim = self.victim
				if method == self.method and victim is not None:
					self.victim = None
					print(f"{self.entity.name} finds {victim.name if victim.is_valid else 'nobody'}")
					if victim.is_valid:
						victim.destroy()

			def on_create(self):
				self.meet("on_create")

			def on_fixed_update(self, timestep):
				self.meet("on_fixed_update")

			def on_trigger_enter(self, contact):
				self.meet("on_trigger_enter")

		class Mourner(Script):
			def on_destroy(self):
				print(f"{self.entity.name} goes")
	)py");
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	// Two scripts destroy the same entity in the same call of the engine. Whichever of them
	// comes second still finds it: it goes when both have had the call.
	Scene scene;
	const Entity victim = AddScript(scene.CreateEntity("Victim"), "Scripts/Destroy.py", "Mourner");
	const auto addDestroyer = [&scene, victim](const std::string& name, const std::string& method)
	{
		return AddScript(scene.CreateEntity(name), "Scripts/Destroy.py", "Destroyer", { { "victim", victim.GetUUID() }, { "method", method } });
	};
	const auto checkMet = [&victim](const Lines& lines)
	{
		REQUIRE(lines.size() == 3);
		CHECK(Sorted({ lines[0], lines[1] }) == Lines{ "First finds Victim", "Second finds Victim" });
		CHECK(lines[2] == "Victim goes");
		CHECK_FALSE(victim.IsValid());
	};

	SECTION("on_create, when the scene starts")
	{
		addDestroyer("First", "on_create");
		addDestroyer("Second", "on_create");
		checkMet(Start(scene));
		CHECK(Update(scene).empty());
	}

	SECTION("on_create, at the start of an update")
	{
		CHECK(Start(scene).empty());
		addDestroyer("First", "on_create");
		addDestroyer("Second", "on_create");
		checkMet(Update(scene));
	}

	SECTION("on_fixed_update")
	{
		addDestroyer("First", "on_fixed_update");
		addDestroyer("Second", "on_fixed_update");
		CHECK(Start(scene).empty());
		checkMet(Update(scene));
		CHECK(Update(scene).empty());
	}

	SECTION("The contacts of a step")
	{
		// A visitor moves into a zone, and both hear of it in the same step, in an order
		// that the physics chooses.
		const Entity zone = addDestroyer("First", "on_trigger_enter");
		zone.AddComponent<Rigidbody2DComponent>().Type = RigidbodyType::Static;
		BoxCollider2DComponent& trigger = zone.AddComponent<BoxCollider2DComponent>();
		trigger.Size = { 4.0f, 1.0f };
		trigger.IsTrigger = true;

		const Entity visitor = addDestroyer("Second", "on_trigger_enter");
		visitor.GetComponent<TransformComponent>().Translation = { 0.0f, 3.0f, 0.0f };
		Rigidbody2DComponent& body = visitor.AddComponent<Rigidbody2DComponent>();
		body.GravityScale = 0.0f;
		body.LinearVelocity = { 0.0f, -8.0f };
		visitor.AddComponent<BoxCollider2DComponent>();

		CHECK(Start(scene).empty());
		Lines lines;
		for (int frame = 0; frame < 300 && lines.empty(); frame++)
			lines = Update(scene);
		checkMet(lines);
	}

	CHECK(Stop(scene).empty());
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts hear of the contacts of the colliders of their entities", "[scripting][scene][physics]")
{
	const ScopedAssetDirectory assets("SceneScripts-Contacts");
	WriteScript(assets, "Scripts/Listener.py", R"(
		from strata import Script, Vec2

		class Listener(Script):
			def describe(self, contact):
				return f"{self.entity.name}: {contact.entity.name} of {contact.body.name}"

			def on_collision_begin(self, contact):
				assert abs(contact.normal.x) < 1e-3, contact.normal
				print(f"{self.describe(contact)} hit at {contact.point.y:.1f}, normal {round(contact.normal.y):+d}")

			def on_collision_end(self, contact):
				assert contact.point == Vec2.ZERO and contact.normal == Vec2.ZERO
				print(f"{self.describe(contact)} parted")

			def on_trigger_enter(self, contact):
				assert contact.point == Vec2.ZERO and contact.normal == Vec2.ZERO
				print(f"{self.describe(contact)} entered")

			def on_trigger_exit(self, contact):
				print(f"{self.describe(contact)} left")
	)");
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	// A crate falls through a trigger onto the ground. Its body is on one entity and its
	// collider on another below it, which hear of the contacts both.
	Scene scene;
	const Entity ground = AddScript(scene.CreateEntity("Ground"), "Scripts/Listener.py", "Listener");
	ground.AddComponent<Rigidbody2DComponent>().Type = RigidbodyType::Static;
	ground.AddComponent<BoxCollider2DComponent>().Size = { 20.0f, 1.0f };

	const Entity zone = AddScript(scene.CreateEntity("Zone"), "Scripts/Listener.py", "Listener");
	zone.GetComponent<TransformComponent>().Translation = { 0.0f, 3.0f, 0.0f };
	zone.AddComponent<Rigidbody2DComponent>().Type = RigidbodyType::Static;
	BoxCollider2DComponent& trigger = zone.AddComponent<BoxCollider2DComponent>();
	trigger.Size = { 4.0f, 1.0f };
	trigger.IsTrigger = true;

	const Entity crate = AddScript(scene.CreateEntity("Crate"), "Scripts/Listener.py", "Listener");
	crate.GetComponent<TransformComponent>().Translation = { 0.0f, 6.0f, 0.0f };
	crate.AddComponent<Rigidbody2DComponent>();
	const Entity bottom = AddScript(scene.CreateEntity("Bottom"), "Scripts/Listener.py", "Listener");
	bottom.SetParent(crate, false);
	bottom.AddComponent<BoxCollider2DComponent>();

	CHECK(Start(scene).empty());

	const auto runUntil = [&scene](std::string_view last)
	{
		Lines lines;
		for (int frame = 0; frame < 300 && std::find(lines.begin(), lines.end(), last) == lines.end(); frame++)
		{
			const Lines frameLines = Update(scene);
			lines.insert(lines.end(), frameLines.begin(), frameLines.end());
		}

		return lines;
	};

	CHECK(Sorted(runUntil("Ground: Bottom of Crate hit at 0.5, normal +1")) == Sorted({
		"Zone: Bottom of Crate entered", "Bottom: Zone of Zone entered", "Crate: Zone of Zone entered",
		"Zone: Bottom of Crate left", "Bottom: Zone of Zone left", "Crate: Zone of Zone left",
		"Ground: Bottom of Crate hit at 0.5, normal +1",
		"Bottom: Ground of Ground hit at 0.5, normal -1",
		"Crate: Ground of Ground hit at 0.5, normal -1" }));

	crate.GetComponent<Rigidbody2DComponent>().LinearVelocity = { 0.0f, 8.0f };
	CHECK(Sorted(runUntil("Ground: Bottom of Crate parted")) == Sorted({
		"Ground: Bottom of Crate parted", "Bottom: Ground of Ground parted", "Crate: Ground of Ground parted" }));

	CHECK(Stop(scene).empty());
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Script fields start out with the values of their component", "[scripting][scene]")
{
	const ScopedAssetDirectory assets("SceneScripts-Fields");
	WriteScript(assets, "Scripts/Settings.py", R"(
		from strata import Entity, Script, Vec2, Vec3, Vec4

		class Settings(Script):
			speed: float = 1.0
			lives: int = 3
			title: str = "default"
			jumps: bool = False
			spawn: Vec2 = Vec2(0, 0)
			tint: Vec3 = Vec3(1, 1, 1)
			glow: Vec4 = Vec4(0, 0, 0, 0)
			target: Entity | None = None
			ratio: float = 0.5

			def __init__(self):
				target = self.target.name if self.target else None
				print(f"{self.entity.name}: {self.speed!r} {self.lives!r} {self.title!r} {self.jumps!r} {self.spawn!r} {self.tint!r} {self.glow!r} {target} {self.ratio!r}")
	)");
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	Scene scene;
	const Entity defaults = AddScript(scene.CreateEntity("Defaults"), "Scripts/Settings.py", "Settings");
	AddScript(scene.CreateEntity("Custom"), "Scripts/Settings.py", "Settings", {
		{ "speed", 2.5 },
		{ "lives", int64_t(-7) },
		{ "title", std::string("Grüße") },
		{ "jumps", true },
		{ "spawn", glm::vec2(1.0f, 2.0f) },
		{ "tint", glm::vec3(0.5f, 0.25f, 0.0f) },
		{ "glow", glm::vec4(1.0f, 2.0f, 3.0f, 4.0f) },
		{ "target", defaults.GetUUID() },
		// A whole number does for a float.
		{ "ratio", int64_t(2) }
	});
	// Values of another kind than their fields, values for fields there are not, and
	// entities that are not in the scene are not used.
	AddScript(scene.CreateEntity("Mismatched"), "Scripts/Settings.py", "Settings", {
		{ "speed", std::string("fast") },
		{ "lives", 2.5 },
		{ "spawn", glm::vec3(1.0f) },
		{ "target", UUID(12345) },
		{ "extra", int64_t(1) }
	});

	CHECK(Start(scene) == Lines{
		"Defaults: 1.0 3 'default' False Vec2(0, 0) Vec3(1, 1, 1) Vec4(0, 0, 0, 0) None 0.5",
		"Custom: 2.5 -7 'Grüße' True Vec2(1, 2) Vec3(0.5, 0.25, 0) Vec4(1, 2, 3, 4) Defaults 2.0",
		"Mismatched: 1.0 3 'default' False Vec2(0, 0) Vec3(1, 1, 1) Vec4(0, 0, 0, 0) None 0.5" });

	CHECK(Stop(scene).empty());
	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("Scripts reach the instances of other entities", "[scripting][scene]")
{
	const ScopedAssetDirectory assets("SceneScripts-Instances");
	WriteScript(assets, "Scripts/Team.py", R"(
		from strata import Script

		class Leader(Script):
			value: int = 5

		class Follower(Script):
			def on_create(self):
				leader = self.scene.find_entity_by_name("Leader")
				print(f"leader value {leader.script.value}")
				self.spawned = None

			def on_update(self, timestep):
				if self.spawned is None:
					self.spawned = self.scene.instantiate("Prefabs/Late.stprefab")
					print(f"spawned {self.spawned.name}")
					print(f"late value {self.spawned.script.value}")

		class Late(Script):
			value: int = 9

			def __init__(self):
				print("late init")

			def on_create(self):
				print("late create")

			def on_update(self, timestep):
				print("late update")
	)");
	assets.WriteFile("Prefabs/Late.stprefab", R"({
		"Entities": [{
			"Name": "Late",
			"Script": { "File": "Scripts/Team.py", "Class": "Late", "Fields": { "value": { "Type": "Int", "Value": 11 } } }
		}]
	})");
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene scene;
	AddScript(scene.CreateEntity("Leader"), "Scripts/Team.py", "Leader");
	AddScript(scene.CreateEntity("Follower"), "Scripts/Team.py", "Follower");

	CHECK(Start(scene) == Lines{ "leader value 5" });

	// The instance of an entity that has none yet is made when it is asked for, and hears
	// of its creation at the start of the next frame.
	CHECK(Update(scene) == Lines{ "spawned Late", "late init", "late value 11" });
	CHECK(Update(scene) == Lines{ "late create", "late update" });
	CHECK(scene.GetScripts()->GetInstanceCount() == 3);

	CHECK(Stop(scene).empty());
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts follow the script components of their entities", "[scripting][scene]")
{
	const ScopedAssetDirectory assets("SceneScripts-Changes");
	WriteScript(assets, "Scripts/Team.py", R"(
		from strata import Script

		class First(Script):
			def on_create(self):
				print(f"{self.entity.name} first create")

			def on_destroy(self):
				print(f"{self.entity.name} first destroy")

		class Second(Script):
			def on_create(self):
				print(f"{self.entity.name} second create")

			def on_destroy(self):
				print(f"{self.entity.name} second destroy")
	)");
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene scene;
	const Entity entity = AddScript(scene.CreateEntity("E"), "Scripts/Team.py", "First");
	CHECK(Start(scene) == Lines{ "E first create" });

	entity.GetComponent<ScriptComponent>().ClassName = "Second";
	CHECK(Update(scene) == Lines{ "E first destroy", "E second create" });

	entity.RemoveComponent<ScriptComponent>();
	CHECK(Update(scene) == Lines{ "E second destroy" });

	AddScript(entity, "Scripts/Team.py", "First");
	CHECK(Update(scene) == Lines{ "E first create" });

	// The same file, spelled another way, and the same component made anew.
	entity.GetComponent<ScriptComponent>().File = "scripts/TEAM.py";
	CHECK(Update(scene).empty());
	entity.AddOrReplaceComponent<ScriptComponent>(ScriptComponent{ "Scripts/Team.py", "First", {} });
	CHECK(Update(scene).empty());

	CHECK(Stop(scene) == Lines{ "E first destroy" });
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scenes say once that their scripts do not run without the script engine", "[scripting][scene]")
{
	Scene scene;
	AddScript(scene.CreateEntity("E"), "Scripts/Player.py", "Player");

	for (int run = 0; run < 2; run++)
	{
		const ScopedLogCapture log;
		REQUIRE(scene.OnRuntimeStart());
		for (int frame = 0; frame < 3; frame++)
			scene.OnUpdateRuntime(c_Step);
		scene.OnRuntimeStop();

		CHECK(log.GetTexts(LogLevel::Error) == Lines{ "The scripts of the scene do not run: the script engine did not run when the scene started" });
	}

	// A scene without scripts has nothing to say.
	const ScopedErrorCounter errors;
	Scene plain;
	plain.CreateEntity("Plain");
	REQUIRE(plain.OnRuntimeStart());
	plain.OnUpdateRuntime(c_Step);
	plain.OnRuntimeStop();
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts end when the script engine stops before their scene", "[scripting][scene]")
{
	const ScopedAssetDirectory assets("SceneScripts-EngineStops");
	WriteScript(assets, "Scripts/Recorder.py", c_Recorder);
	const ScopedErrorCounter errors;

	std::optional<ScopedScriptEngine> engine;
	engine.emplace();

	Scene scene;
	AddScript(scene.CreateEntity("E"), "Scripts/Recorder.py", "Recorder");
	CHECK(Start(scene) == Lines{ "E init", "E create" });

	{
		const ScopedLogCapture log;
		engine.reset();
		CHECK(log.GetClientTexts(LogLevel::Info) == Lines{ "E destroy" });
	}

	CHECK(Update(scene).empty());
	CHECK(Stop(scene).empty());
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts end when their scene is destroyed while it runs", "[scripting][scene]")
{
	const ScopedAssetDirectory assets("SceneScripts-SceneDestroyed");
	WriteScript(assets, "Scripts/Recorder.py", c_Recorder);
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	std::optional<Scene> scene;
	scene.emplace();
	AddScript(scene->CreateEntity("E"), "Scripts/Recorder.py", "Recorder");
	CHECK(Start(*scene) == Lines{ "E init", "E create" });

	const ScopedLogCapture log;
	scene.reset();
	CHECK(log.GetClientTexts(LogLevel::Info) == Lines{ "E destroy" });
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Python code sees the scenes that run", "[scripting][scene]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene scene;
	const Entity target = scene.CreateEntity("Target");
	scene.CreateEntity("Other");
	REQUIRE(scene.OnRuntimeStart());

	// What the code destroys is gone when it returns.
	CHECK(RunPython(R"(
		import strata
		scenes = strata.scenes()
		assert len(scenes) == 1
		target = scenes[0].find_entity_by_name("Target")
		target.destroy()
		assert target.is_valid
	)"));
	CHECK_FALSE(target.IsValid());
	CHECK(scene.GetEntityCount() == 1);

	scene.OnRuntimeStop();
	CHECK(RunPython("import strata\nassert strata.scenes() == []"));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts handle hierarchies deeper than the call stack", "[scripting][scene]")
{
	const ScopedAssetDirectory assets("SceneScripts-Deep");
	WriteScript(assets, "Scripts/Deep.py", R"(
		from strata import Entity, Script

		class Top(Script):
			bottom: Entity | None = None

			def on_create(self):
				# The copy below hears of its creation as well.
				if self.entity.name != "Top":
					return

				depth = 0
				entity = self.bottom
				while entity is not None:
					depth += 1
					entity = entity.parent
				print(f"depth {depth}, entities {len(self.scene.entities)}")

				# A copy whose field names the bottom of the copy.
				copy = self.scene.duplicate_entity(self.entity)
				copy.name = "Copy"
				copied = copy.script.bottom
				print(f"copy: {copied.name}, {copied != self.bottom}, {len(self.scene.entities)}")
				copy.destroy()

		class Bottom(Script):
			def on_destroy(self):
				print(f"{self.entity.name} ends")
	)");
	const ScopedErrorCounter errors;

	RunWithSmallStack([]()
	{
		const ScopedScriptEngine engine;
		Scene scene;
		Entity parent = scene.CreateEntity("Top");
		const Entity top = parent;
		for (size_t i = 1; i < SmallStackDepth; i++)
		{
			const Entity child = scene.CreateEntity(i + 1 == SmallStackDepth ? "Bottom" : "Link");
			child.SetParent(parent, false);
			parent = child;
		}
		AddScript(parent, "Scripts/Deep.py", "Bottom");
		AddScript(top, "Scripts/Deep.py", "Top", { { "bottom", parent.GetUUID() } });

		const std::string depth = std::to_string(SmallStackDepth);
		CHECK(Start(scene) == Lines{ "depth " + depth + ", entities " + depth, "copy: Bottom, True, " + std::to_string(2 * SmallStackDepth) });
		CHECK(scene.GetEntityCount() == SmallStackDepth);
		CHECK(Update(scene).empty());

		const ScopedLogCapture log;
		scene.DestroyEntity(top);
		CHECK(log.GetClientTexts(LogLevel::Info) == Lines{ "Bottom ends" });
		CHECK(scene.GetEntityCount() == 0);
		CHECK(Stop(scene).empty());
	});

	CHECK(errors.GetErrorCount() == 0);
}
