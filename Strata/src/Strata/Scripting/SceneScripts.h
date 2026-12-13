#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Scene/Entity.h"

#include <cstddef>

namespace Strata {

	class Scene;
	class ScriptRun;

	/// The scripts of a running scene: an instance of the class of every ScriptComponent of
	/// its active entities, which the scene tells about what happens to it. A running scene has
	/// one (Scene::GetScripts).
	///
	/// An instance is made when the scene starts, for the active entities that have a script,
	/// and for those that get one, appear or become active later, at the start of the next
	/// update: in each case in the order of the hierarchy. A script also makes the instance of
	/// another entity as soon as it asks for it (Entity.script). The instance has its entity and
	/// the values of its fields before its __init__ runs. Then the methods of its class are
	/// called, as far as it has them:
	/// - on_create() once, before any other: when the scene starts for the instances made then,
	///   once all of them are made; for later ones at the start of the next update, or before
	///   the instance hears of a contact if that comes first;
	/// - on_fixed_update(timestep) before every physics step, and the contact methods after it:
	///   on_collision_begin(contact), on_collision_end(contact), on_trigger_enter(contact) and
	///   on_trigger_exit(contact), for the collider's entity and the body's (see ContactEvent2D);
	/// - on_update(timestep) once in every update, after the physics;
	/// - on_destroy() when the entity is destroyed, its script removed or replaced, or the scene
	///   stops, for instances that had on_create.
	///
	/// Instances hear of updates in the order they were made, and only while their entities
	/// are active. An instance whose method raises an exception is stopped: the exception is
	/// logged as an error with its traceback, and the instance hears of nothing more. A class
	/// that cannot be imported or found is logged as an error once in a run, and the entities
	/// that name it get no instance.
	///
	/// Entities that scripts destroy (Entity.destroy) stay valid until every instance has had
	/// the call that the scene is making: they are destroyed once the instances of a start,
	/// or of the start of an update, have had on_create, at the end of the fixed update, of
	/// the contacts of a step and of the update, and when the scene stops.
	///
	/// Nothing runs without a script engine (see ScriptEngine): a scene that starts while the
	/// engine does not run logs an error, once, when it has scripts. Scripts run on the thread
	/// of the script engine, which is that of the scene.
	class SceneScripts
	{
	public:
		~SceneScripts();

		SceneScripts(const SceneScripts&) = delete;
		SceneScripts& operator=(const SceneScripts&) = delete;

		/// How many entities have an instance of their script that has not failed.
		size_t GetInstanceCount() const;
		/// Whether the script of an entity failed in this run, and was stopped.
		bool HasFailed(Entity entity) const;
	private:
		// The scripts of @p scene, which has to outlive them. They run when the script engine
		// runs on the thread of the caller.
		static Scope<SceneScripts> Create(Scene& scene);
		explicit SceneScripts(Scope<ScriptRun> run);

		// What the scene calls, in this order. Start makes the first instances.
		void Start();
		// At the start of every update, before the physics: makes new instances and calls
		// their on_create.
		void BeginUpdate(float timestep);
		// Before every physics step.
		void FixedUpdate(float timestep);
		// After every physics step, with the contacts it found.
		void OnPhysicsStep();
		// After the physics of the update.
		void Update(float timestep);
		// Before an entity and everything below it are destroyed.
		void OnDestroyEntity(Entity entity);
		// When the scene stops: every instance ends.
		void Stop();
	private:
		Scope<ScriptRun> m_Run;

		friend class Scene;
	};

}
