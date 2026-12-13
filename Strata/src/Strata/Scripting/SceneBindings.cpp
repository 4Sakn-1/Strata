#include "stpch.h"
#include "Strata/Scripting/ScriptGlue.h"

#include "Strata/Asset/AssetManager.h"
#include "Strata/Audio/AudioClip.h"
#include "Strata/Audio/SceneAudio.h"
#include "Strata/Audio/Sound.h"
#include "Strata/Physics/PhysicsWorld2D.h"
#include "Strata/Scene/Prefab.h"
#include "Strata/Scene/Scene.h"
#include "Strata/Scripting/ScriptRun.h"

#include <cmath>
#include <limits>

namespace Strata {

	namespace {

		// An entity that a script passes, which has to be one of the scene of @p run.
		Entity ResolveEntityOf(const ScriptEntity& entity, const ScriptRun& run, const char* name)
		{
			const Entity resolved = ResolveEntity(entity);
			if (entity.RunID != run.GetID())
				throw py::value_error(fmt::format("{0} is an entity of another scene", name));

			return resolved;
		}

		uint32_t ToLayers(int64_t layers)
		{
			if (layers < 0 || layers > (int64_t)std::numeric_limits<uint32_t>::max())
				throw py::value_error(fmt::format("layers are the bits of a number from 0 to {0}, not {1}", std::numeric_limits<uint32_t>::max(), layers));

			return (uint32_t)layers;
		}

		py::list WrapAll(const ScriptRun& run, const std::vector<Entity>& entities)
		{
			py::list list;
			for (const Entity entity : entities)
				list.append(run.Wrap(entity));

			return list;
		}

		PhysicsWorld2D& GetPhysics(ScriptRun& run)
		{
			PhysicsWorld2D* physics = run.GetScene().GetPhysicsWorld();
			ST_CORE_ASSERT(physics, "A scene whose scripts run has physics");
			return *physics;
		}

		bool IsAlive(const ScriptEntity& entity)
		{
			return FindScriptRun(entity.RunID) && entity.Handle.IsValid();
		}

		void SetParent(const ScriptEntity& entity, const std::optional<ScriptEntity>& parent, bool keepWorldTransform)
		{
			ScriptRun& run = ResolveRun(entity.RunID);
			const Entity child = ResolveEntity(entity);
			Entity newParent;
			if (parent)
			{
				newParent = ResolveEntityOf(*parent, run, "the parent");
				if (newParent == child)
					throw py::value_error("an entity cannot be its own parent");
				if (newParent.IsDescendantOf(child))
					throw py::value_error("an entity cannot become a child of one below it");
			}

			child.SetParent(newParent, keepWorldTransform);
		}

		std::string RepresentEntity(const ScriptEntity& entity)
		{
			if (!IsAlive(entity))
				return "<strata.Entity that no longer exists>";

			return fmt::format("<strata.Entity '{0}' {1}>", entity.Handle.GetName(), (uint64_t)entity.Handle.GetUUID());
		}

		void BindEntity(py::class_<ScriptEntity>& type)
		{
			type.def_property_readonly("id", [](const ScriptEntity& entity) { return (uint64_t)ResolveEntity(entity).GetUUID(); },
				"The identifier of the entity, which scene files name it by.");
			type.def_property("name",
				[](const ScriptEntity& entity) { return ResolveEntity(entity).GetName(); },
				[](const ScriptEntity& entity, const std::string& name) { ResolveEntity(entity).SetName(name); },
				"The name of the entity.");
			type.def_property("active",
				[](const ScriptEntity& entity) { return ResolveEntity(entity).IsActive(); },
				[](const ScriptEntity& entity, bool active) { ResolveEntity(entity).SetActive(active); },
				"Whether the entity itself is switched on. Entities that are off, or below one that is, are not drawn, simulated or heard, and their scripts hear of no frames.");
			type.def_property_readonly("active_in_hierarchy", [](const ScriptEntity& entity) { return ResolveEntity(entity).IsActiveInHierarchy(); },
				"Whether the entity and every entity above it are switched on.");
			type.def_property_readonly("is_valid", &IsAlive, "Whether the entity still exists: it was not destroyed, and its scene still runs.");
			type.def("__bool__", &IsAlive);

			type.def_property("parent",
				[](const ScriptEntity& entity)
				{
					return ResolveRun(entity.RunID).Wrap(ResolveEntity(entity).GetParent());
				},
				[](const ScriptEntity& entity, const std::optional<ScriptEntity>& parent) { SetParent(entity, parent, true); },
				"The entity this one is a child of, or None. Setting it keeps the entity where it is in the world, as set_parent does.");
			type.def("set_parent", &SetParent, py::arg("parent"), py::arg("keep_world_transform") = true,
				"Makes the entity the last child of another one of its scene, or the last root for None. With keep_world_transform it stays where it is in the world; without, it keeps its transform and moves with its parent.");
			type.def_property_readonly("children", [](const ScriptEntity& entity)
			{
				return WrapAll(ResolveRun(entity.RunID), ResolveEntity(entity).GetChildren());
			}, "The children of the entity, in their order.");
			type.def_property("sibling_index",
				[](const ScriptEntity& entity) { return ResolveEntity(entity).GetSiblingIndex(); },
				[](const ScriptEntity& entity, int64_t index)
				{
					const Entity resolved = ResolveEntity(entity);
					if (index < 0)
						throw py::value_error(fmt::format("sibling_index cannot be negative, not {0}", index));

					resolved.SetSiblingIndex((size_t)index);
				},
				"The place of the entity among the children of its parent, or among the roots. Places past the end are the end.");
			type.def_property_readonly("scene", [](const ScriptEntity& entity)
			{
				ResolveEntity(entity);
				return ScriptScene{ entity.RunID };
			}, "The scene of the entity.");

			type.def_property_readonly("transform", &GetTransform, "The transform of the entity, which every entity has.");
			type.def("has_component", [](const ScriptEntity& entity, const py::handle& componentType)
			{
				return HasComponent(ResolveEntity(entity), componentType);
			}, py::arg("type"), "Whether the entity has a component of a class of strata, such as strata.SpriteRenderer.");
			type.def("get_component", &GetComponent, py::arg("type"), "The component of a class of strata that the entity has, or None.");
			type.def("add_component", &AddComponent, py::arg("type"),
				"Gives the entity a new component of a class of strata, which it must not have, and returns it.");
			type.def("remove_component", &RemoveComponent, py::arg("type"), "Removes a component of a class of strata that the entity has.");

			type.def_property_readonly("script", [](const ScriptEntity& entity)
			{
				const Entity resolved = ResolveEntity(entity);
				return ResolveRun(entity.RunID).GetInstance(resolved);
			}, "The instance of the script of the entity, made now when it has none yet. None without a script, and for a script that failed.");
			type.def("add_script", [](const ScriptEntity& entity, const py::handle& scriptClass)
			{
				const Entity resolved = ResolveEntity(entity);
				return ResolveRun(entity.RunID).AddScript(resolved, scriptClass);
			}, py::arg("script_class"),
				"Gives the entity a script, in place of the one it has, which hears of its end first. The class has to be defined at the top of a script file of the game. Returns the instance, or None when its __init__ failed.");
			type.def("remove_script", [](const ScriptEntity& entity)
			{
				const Entity resolved = ResolveEntity(entity);
				ResolveRun(entity.RunID).RemoveScript(resolved);
			}, "Removes the script of the entity, which hears of its end first.");

			type.def("destroy", [](const ScriptEntity& entity)
			{
				const Entity resolved = ResolveEntity(entity);
				ResolveRun(entity.RunID).QueueDestroy(resolved);
			}, "Destroys the entity and everything below it once every script has had the call that the engine is making, such as on_update of the frame: they are valid until then. Their scripts hear of it first.");

			type.def("__eq__", [](const ScriptEntity& entity, const py::object& other) -> py::object
			{
				if (!py::isinstance<ScriptEntity>(other))
					return py::reinterpret_borrow<py::object>(Py_NotImplemented);

				return py::bool_(entity == other.cast<const ScriptEntity&>());
			}, py::is_operator());
			type.def("__hash__", [](const ScriptEntity& entity)
			{
				return py::hash(py::make_tuple((uint32_t)(EntityHandle)entity.Handle, entity.RunID));
			});
			type.def("__repr__", &RepresentEntity);
		}

		void BindSceneClass(py::class_<ScriptScene>& type)
		{
			type.def("create_entity", [](const ScriptScene& scene, const std::string& name, const std::optional<ScriptEntity>& parent)
			{
				ScriptRun& run = ResolveRun(scene.RunID);
				const Entity parentEntity = parent ? ResolveEntityOf(*parent, run, "the parent") : Entity();
				const Entity entity = run.GetScene().CreateEntity(name);
				if (parentEntity)
					entity.SetParent(parentEntity, false);

				return run.Wrap(entity);
			}, py::arg("name") = "Entity", py::arg("parent") = py::none(),
				"Creates an entity, the last root or the last child of a parent, at the place of the parent.");
			type.def("duplicate_entity", [](const ScriptScene& scene, const ScriptEntity& entity)
			{
				ScriptRun& run = ResolveRun(scene.RunID);
				return run.Wrap(run.GetScene().DuplicateEntity(ResolveEntityOf(entity, run, "the entity")));
			}, py::arg("entity"),
				"Copies an entity with everything below it, scripts with the values of their fields included, and returns the copy, which comes right after it. Fields that name entities that were copied along name the copies.");
			type.def("instantiate", [](const ScriptScene& scene, const std::string& prefab, const std::optional<ScriptEntity>& parent) -> py::object
			{
				ScriptRun& run = ResolveRun(scene.RunID);
				const Entity parentEntity = parent ? ResolveEntityOf(*parent, run, "the parent") : Entity();
				const Ref<Prefab> loaded = AssetManager::Get<Prefab>(ToAssetPath(prefab));
				if (!loaded)
					return py::none();

				return run.Wrap(loaded->Instantiate(run.GetScene(), parentEntity));
			}, py::arg("prefab"), py::arg("parent") = py::none(),
				"Puts a copy of a prefab, named by its asset path, into the scene, as the last root or the last child of a parent, and returns the entity at its top. Returns None when the prefab cannot be loaded, and the log says why.");
			type.def("find_entity", [](const ScriptScene& scene, const py::int_& id) -> py::object
			{
				ScriptRun& run = ResolveRun(scene.RunID);
				// Identifiers are 64-bit numbers without a sign: no other number names one.
				const unsigned long long value = PyLong_AsUnsignedLongLong(id.ptr());
				if (value == (unsigned long long)-1 && PyErr_Occurred())
				{
					PyErr_Clear();
					return py::none();
				}

				return run.Wrap(run.GetScene().FindEntity(UUID((uint64_t)value)));
			}, py::arg("id"), "The entity with an identifier, or None.");
			type.def("find_entity_by_name", [](const ScriptScene& scene, const std::string& name)
			{
				ScriptRun& run = ResolveRun(scene.RunID);
				return run.Wrap(run.GetScene().FindEntityByName(name));
			}, py::arg("name"), "The first entity of the hierarchy with a name, or None.");
			type.def("entities_with", [](const ScriptScene& scene, const py::args& types)
			{
				ScriptRun& run = ResolveRun(scene.RunID);
				for (const py::handle componentType : types)
					RequireComponentType(componentType);

				py::list entities;
				for (const Entity entity : run.GetScene().GetEntitiesInOrder())
				{
					bool matches = true;
					for (const py::handle componentType : types)
						matches = matches && HasComponent(entity, componentType);

					if (matches)
						entities.append(run.Wrap(entity));
				}

				return entities;
			}, "The entities that have a component of each of the given classes, in the order of the hierarchy.");
			type.def_property_readonly("root_entities", [](const ScriptScene& scene)
			{
				ScriptRun& run = ResolveRun(scene.RunID);
				return WrapAll(run, run.GetScene().GetRootEntities());
			}, "The entities without a parent, in their order.");
			type.def_property_readonly("entities", [](const ScriptScene& scene)
			{
				ScriptRun& run = ResolveRun(scene.RunID);
				return WrapAll(run, run.GetScene().GetEntitiesInOrder());
			}, "Every entity in the order of the hierarchy: each root followed by everything below it.");
			type.def_property_readonly("entity_count", [](const ScriptScene& scene)
			{
				return ResolveRun(scene.RunID).GetScene().GetEntityCount();
			}, "How many entities the scene has.");
			type.def_property_readonly("primary_camera", [](const ScriptScene& scene)
			{
				ScriptRun& run = ResolveRun(scene.RunID);
				return run.Wrap(run.GetScene().GetPrimaryCameraEntity());
			}, "The entity whose camera the scene is seen through, or None.");
			type.def_property_readonly("audio_listener", [](const ScriptScene& scene)
			{
				ScriptRun& run = ResolveRun(scene.RunID);
				return run.Wrap(run.GetScene().GetAudioListenerEntity());
			}, "The entity the scene is heard from, or None.");
			type.def_property("ambient_color",
				[](const ScriptScene& scene) { return ResolveRun(scene.RunID).GetScene().GetAmbientColor(); },
				[](const ScriptScene& scene, const glm::vec3& color)
				{
					ScriptRun& run = ResolveRun(scene.RunID);
					RequireFinite(color, "ambient_color");
					run.GetScene().SetAmbientColor(color);
				},
				"The light that reaches every lit sprite: red, green and blue from 0 to 1.");
			type.def_property_readonly("time", [](const ScriptScene& scene) { return ResolveRun(scene.RunID).GetTime(); },
				"How long the scene has run, in seconds.");

			type.def_property("gravity",
				[](const ScriptScene& scene) { return GetPhysics(ResolveRun(scene.RunID)).GetGravity(); },
				[](const ScriptScene& scene, const glm::vec2& gravity)
				{
					ScriptRun& run = ResolveRun(scene.RunID);
					RequireFinite(gravity, "gravity");
					GetPhysics(run).SetGravity(gravity);
				},
				"The acceleration of gravity, in units per second squared.");
			type.def_property_readonly("fixed_timestep", [](const ScriptScene& scene) { return GetPhysics(ResolveRun(scene.RunID)).GetFixedTimestep(); },
				"The length of a step of the physics, in seconds.");
			type.def("raycast", [](const ScriptScene& scene, const glm::vec2& origin, const glm::vec2& translation, int64_t layers, bool includeTriggers) -> py::object
			{
				ScriptRun& run = ResolveRun(scene.RunID);
				RequireWithinReach(origin, "origin");
				RequireFinite(translation, "translation");
				const std::optional<RayCastHit2D> hit = GetPhysics(run).RayCast(origin, translation, ToLayers(layers), includeTriggers);
				if (!hit)
					return py::none();

				return py::cast(ScriptRaycastHit{ run.Wrap(hit->Collider), run.Wrap(hit->Body), hit->Point, hit->Normal, hit->Distance });
			}, py::arg("origin"), py::arg("translation"), py::arg("layers") = (int64_t)AllCollisionLayers, py::arg("include_triggers") = false,
				"The first collider on the layers that a ray from origin to origin + translation hits, as the world was after the last step of the physics, or None.");
			type.def("overlap_point", [](const ScriptScene& scene, const glm::vec2& point, int64_t layers, bool includeTriggers)
			{
				ScriptRun& run = ResolveRun(scene.RunID);
				RequireWithinReach(point, "point");
				return WrapAll(run, GetPhysics(run).OverlapPoint(point, ToLayers(layers), includeTriggers));
			}, py::arg("point"), py::arg("layers") = (int64_t)AllCollisionLayers, py::arg("include_triggers") = false,
				"The entities of the colliders on the layers that contain a point.");
			type.def("overlap_circle", [](const ScriptScene& scene, const glm::vec2& center, float radius, int64_t layers, bool includeTriggers)
			{
				ScriptRun& run = ResolveRun(scene.RunID);
				RequireWithinReach(center, "center");
				if (!std::isfinite(radius) || radius < 0.0f || radius > PhysicsWorld2D::QueryLimit)
					throw py::value_error(fmt::format("radius has to be from 0 to {0}, not {1}", PhysicsWorld2D::QueryLimit, radius));

				return WrapAll(run, GetPhysics(run).OverlapCircle(center, radius, ToLayers(layers), includeTriggers));
			}, py::arg("center"), py::arg("radius"), py::arg("layers") = (int64_t)AllCollisionLayers, py::arg("include_triggers") = false,
				"The entities of the colliders on the layers that overlap a circle.");
			type.def("overlap_box", [](const ScriptScene& scene, const glm::vec2& center, const glm::vec2& size, float rotation, int64_t layers, bool includeTriggers)
			{
				ScriptRun& run = ResolveRun(scene.RunID);
				RequireWithinReach(center, "center");
				if (!std::isfinite(size.x) || !std::isfinite(size.y) || size.x < 0.0f || size.y < 0.0f
					|| size.x > PhysicsWorld2D::QueryLimit || size.y > PhysicsWorld2D::QueryLimit)
					throw py::value_error(fmt::format("the parts of size have to be from 0 to {0}", PhysicsWorld2D::QueryLimit));
				RequireFinite(rotation, "rotation");

				return WrapAll(run, GetPhysics(run).OverlapBox(center, size, rotation, ToLayers(layers), includeTriggers));
			}, py::arg("center"), py::arg("size"), py::arg("rotation") = 0.0f, py::arg("layers") = (int64_t)AllCollisionLayers,
				py::arg("include_triggers") = false, "The entities of the colliders on the layers that overlap a box, turned by rotation in radians.");

			type.def("play_one_shot", [](const ScriptScene& scene, const std::string& clip, float volume, float pitch)
			{
				ScriptRun& run = ResolveRun(scene.RunID);
				if (!std::isfinite(volume) || volume < 0.0f || volume > Sound::MaxVolume)
					throw py::value_error(fmt::format("volume has to be from 0 to {0}, not {1}", Sound::MaxVolume, volume));
				if (!std::isfinite(pitch) || pitch < Sound::MinPitch || pitch > Sound::MaxPitch)
					throw py::value_error(fmt::format("pitch has to be from {0} to {1}, not {2}", Sound::MinPitch, Sound::MaxPitch, pitch));

				const Ref<AudioClip> loaded = AssetManager::Get<AudioClip>(ToAssetPath(clip));
				SceneAudio* audio = run.GetScene().GetAudio();
				if (loaded && audio)
					audio->PlayOneShot(loaded, volume, pitch);
			}, py::arg("clip"), py::arg("volume") = 1.0f, py::arg("pitch") = 1.0f,
				"Plays a sound file, named by its asset path, once, as loud as volume and as fast as pitch. Plays nothing when the file cannot be loaded, and the log says why.");

			type.def("__eq__", [](const ScriptScene& scene, const py::object& other) -> py::object
			{
				if (!py::isinstance<ScriptScene>(other))
					return py::reinterpret_borrow<py::object>(Py_NotImplemented);

				return py::bool_(scene.RunID == other.cast<const ScriptScene&>().RunID);
			}, py::is_operator());
			type.def("__hash__", [](const ScriptScene& scene) { return py::hash(py::int_(scene.RunID)); });
			type.def("__repr__", [](const ScriptScene& scene)
			{
				if (!FindScriptRun(scene.RunID))
					return std::string("<strata.Scene that no longer runs>");

				return fmt::format("<strata.Scene {0}>", scene.RunID);
			});
		}

	}

	void BindScene(py::module_& module)
	{
		// The classes first, so that the signatures of the functions name them.
		py::class_<ScriptEntity> entity(module, "Entity",
			"An entity of a running scene. It stays a valid Python object after the entity is destroyed or its scene stops, when using it raises RuntimeError: is_valid says whether it may be used.",
			py::is_final());
		py::class_<ScriptScene> scene(module, "Scene", "A running scene, the scene of an entity (Entity.scene) or one of strata.scenes().", py::is_final());
		py::class_<ScriptContact> contact(module, "Contact",
			"What a script hears of a contact of a collider of its entity with another one.", py::is_final());
		py::class_<ScriptRaycastHit> hit(module, "RaycastHit", "Where a ray hit a collider (see Scene.raycast).", py::is_final());

		BindEntity(entity);
		BindSceneClass(scene);

		contact.def_readonly("entity", &ScriptContact::Collider, "The entity of the other collider, or None when it no longer exists.");
		contact.def_readonly("body", &ScriptContact::Body,
			"The entity of the body of the other collider, as for RaycastHit.body, or None when it no longer exists.");
		contact.def_readonly("point", &ScriptContact::Point, "Where two colliders started touching; zero for the other contacts.");
		contact.def_readonly("normal", &ScriptContact::Normal,
			"The direction from the collider of the script to the other one where they started touching; zero for the other contacts.");
		contact.def("__repr__", [](const ScriptContact& value)
		{
			return fmt::format("<strata.Contact with {0}>", py::repr(value.Collider).cast<std::string>());
		});

		hit.def_readonly("entity", &ScriptRaycastHit::Collider, "The entity of the collider that was hit.");
		hit.def_readonly("body", &ScriptRaycastHit::Body,
			"The entity of the body of the collider: the nearest entity at or above it with a Rigidbody2D, or that of the collider when there is none.");
		hit.def_readonly("point", &ScriptRaycastHit::Point, "Where the ray hit.");
		hit.def_readonly("normal", &ScriptRaycastHit::Normal, "The direction straight out of the collider where the ray hit.");
		hit.def_readonly("distance", &ScriptRaycastHit::Distance, "How far the ray went to the point.");
		hit.def("__repr__", [](const ScriptRaycastHit& value)
		{
			return fmt::format("<strata.RaycastHit {0} at {1}>", py::repr(value.Collider).cast<std::string>(), py::repr(py::cast(value.Point)).cast<std::string>());
		});
	}

	void RequireWithinReach(const glm::vec2& point, const char* name)
	{
		RequireFinite(point, name);
		if (std::abs(point.x) > PhysicsWorld2D::QueryLimit || std::abs(point.y) > PhysicsWorld2D::QueryLimit)
			throw py::value_error(fmt::format("{0} has to be within {1} of the origin on each axis", name, PhysicsWorld2D::QueryLimit));
	}

}
