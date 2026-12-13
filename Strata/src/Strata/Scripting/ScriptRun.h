#pragma once

// The scripts of one run of a scene, behind SceneScripts, for the files of Strata/Scripting
// alone: it holds Python objects.

#include "Strata/Core/Base.h"
#include "Strata/Scene/Entity.h"
#include "Strata/Scripting/ScriptGlue.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata {

	class Scene;
	struct ContactEvent2D;

	/// The instances of the scripts of a running scene and what they hear of it, as
	/// SceneScripts describes. A run that began while the script engine did not run does
	/// nothing.
	class ST_CORE_PYTHON_VISIBILITY ScriptRun
	{
	public:
		/// The scripts of @p scene, which has to outlive the run. While the script engine runs,
		/// the run registers itself (see BeginScriptRun); otherwise it does nothing. Making one
		/// on another thread than that of the script engine is a mistake of the caller.
		explicit ScriptRun(Scene& scene);
		~ScriptRun();

		ScriptRun(const ScriptRun&) = delete;
		ScriptRun& operator=(const ScriptRun&) = delete;

		/// The scene whose scripts the run plays.
		Scene& GetScene() { return m_Scene; }
		/// The number of the run (see BeginScriptRun); 0 for a run that does nothing.
		uint64_t GetID() const { return m_ID; }
		/// How long the scene has run: the sum of the time steps of its updates.
		double GetTime() const { return m_Time; }

		/// What the scene tells its SceneScripts, which hand it on: see there.
		void Start();
		/// At the start of every update, before the physics: adds @p timestep to GetTime, makes
		/// new instances and calls their on_create.
		void BeginUpdate(float timestep);
		/// Before every physics step: calls on_fixed_update of the instances whose entities are
		/// active in the hierarchy.
		void FixedUpdate(float timestep);
		/// After every physics step: tells the scripts of both entities of every contact that
		/// the step found.
		void OnPhysicsStep();
		/// After the physics of the update: calls on_update of the instances whose entities are
		/// active in the hierarchy.
		void Update(float timestep);
		/// Before @p entity and everything below it are destroyed: their scripts end and hear
		/// on_destroy, while everything is still there.
		void OnDestroyEntity(Entity entity);
		/// Ends every instance. The run does nothing afterwards.
		void Stop();

		/// As SceneScripts::GetInstanceCount and SceneScripts::HasFailed say.
		size_t GetInstanceCount() const;
		/// Whether the script of @p entity failed in this run, and was stopped.
		bool HasFailed(Entity entity) const;

		/// The instance of the script of an entity of the scene, made now when it has none
		/// yet. None for an entity without a script, one whose script failed or ended, and
		/// while the run stops.
		py::object GetInstance(Entity entity);
		/// Gives an entity of the scene the script class @p scriptClass, in place of the one it
		/// has, and returns its instance. None when the instance failed. Throws TypeError and
		/// ValueError for a class that ScriptComponent cannot name.
		py::object AddScript(Entity entity, const py::handle& scriptClass);
		/// Ends the script of an entity of the scene and removes its component. Throws
		/// ValueError for an entity without a script.
		void RemoveScript(Entity entity);
		/// Has DestroyPendingEntities destroy an entity of the scene.
		void QueueDestroy(Entity entity);
		/// Destroys the entities that QueueDestroy was given. The run does so once every
		/// script has had the method that it is calling: what one of them destroys is still
		/// there for all of them, whatever their order.
		void DestroyPendingEntities();

		/// The entity as scripts hold it, or None for an entity that is not valid.
		py::object Wrap(Entity entity) const;
	private:
		enum class InstanceState
		{
			Made,     // Has its entity, its fields and ran __init__; on_create is due.
			Created,  // Had on_create.
			Failed,   // Raised an exception, or its class could not be loaded.
			Ended     // Had on_destroy, or needed none.
		};

		struct ST_CORE_PYTHON_VISIBILITY Instance
		{
			Entity Handle;
			// What the ScriptComponent named when the instance was made.
			std::string File;
			std::string ClassName;
			InstanceState State = InstanceState::Made;
			py::object Object;
			// The methods of the class, looked up when the instance is made. Null for those
			// it does not have.
			py::object OnCreate;
			py::object OnFixedUpdate;
			py::object OnUpdate;
			py::object OnDestroy;
			py::object OnCollisionBegin;
			py::object OnCollisionEnd;
			py::object OnTriggerEnter;
			py::object OnTriggerExit;
		};
	private:
		bool IsActive() const { return m_ID != 0 && !m_Stopped; }
		// Reports, once, that the scene has scripts that cannot run.
		void ReportInactive();

		// Ends the instances that no longer fit their entities, makes those that are missing
		// and calls on_create where it is due.
		void Synchronize();
		// Whether the entity of an instance still has the script the instance was made for.
		bool IsCurrent(const Instance& instance) const;
		const ScriptClass* FindClass(const std::string& file, const std::string& className);
		// The instance of an entity, made when it has a script and none yet. Null for one
		// without a script, or whose script failed or ended.
		Instance* Find(Entity entity);
		// Makes the instance of the script of an entity that has none. Null when loading the
		// class changed the script of the entity.
		Instance* Make(Entity entity);
		// Makes an instance of a class for an entity whose ScriptComponent names it. A class
		// that could not be loaded makes a failed instance.
		Instance* Make(Entity entity, const std::string& file, const std::string& className, const ScriptClass* scriptClass);
		// Calls on_create when it is due and the entity is active. Returns whether the
		// instance is created.
		bool Prepare(Instance& instance);
		void End(Instance& instance);
		void Release(Instance& instance);
		void Fail(Instance& instance, const py::error_already_set& error, const char* method);
		// Calls a method of an instance. Returns false when it raised an exception.
		template<typename... Args>
		bool Call(Instance& instance, const py::object& method, const char* name, Args&&... args);
		void DispatchContact(const ContactEvent2D& event, bool sideA);
		// Removes ended instances, unless a loop goes through them.
		void Compact();

		py::object ToPython(const ScriptFieldValue& value) const;
	private:
		Scene& m_Scene;
		uint64_t m_ID = 0;
		double m_Time = 0.0;
		bool m_Stopping = false;
		bool m_Stopped = false;
		bool m_ReportedInactive = false;
		// How many loops go through m_Instances right now.
		int m_Dispatching = 0;

		// In the order they were made. Each stays in place while loops go through them.
		std::vector<Scope<Instance>> m_Instances;
		std::unordered_map<EntityHandle, Instance*> m_InstanceMap;
		// The classes the run has loaded, by the key of their file and their name. No value
		// for those that could not be loaded, so that each is reported once.
		std::map<std::pair<std::string, std::string>, std::optional<ScriptClass>> m_Classes;
		std::vector<Entity> m_PendingDestroy;
	};

}
