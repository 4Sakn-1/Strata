#include "stpch.h"
#include "Strata/Scripting/ScriptRun.h"

#include "Strata/Asset/AssetPath.h"
#include "Strata/Physics/PhysicsWorld2D.h"
#include "Strata/Scene/Scene.h"
#include "Strata/Scripting/ScriptEngine.h"

#include <algorithm>
#include <unordered_map>

namespace Strata {

	namespace {

		// The key the classes of a run are kept by: the file as asset paths compare, and the
		// name of the class. A path that is not valid stands for itself: it is never loaded.
		std::pair<std::string, std::string> GetClassKey(const std::string& file, const std::string& className)
		{
			std::string key = AssetPath::ToKey(file);
			return { key.empty() ? file : std::move(key), className };
		}

		// A method of a script, or null when its class has none.
		py::object FindMethod(const py::object& object, const char* name)
		{
			py::object method = py::getattr(object, name, py::none());
			return method.is_none() ? py::object() : method;
		}

		// The entity and everything below it, in the order of the hierarchy.
		std::vector<Entity> GetSubtree(Entity entity)
		{
			std::vector<Entity> entities;
			std::vector<Entity> stack = { entity };
			while (!stack.empty())
			{
				const Entity next = stack.back();
				stack.pop_back();
				entities.push_back(next);

				const std::vector<Entity> children = next.GetChildren();
				stack.insert(stack.end(), children.rbegin(), children.rend());
			}

			return entities;
		}

	}

	ScriptRun::ScriptRun(Scene& scene)
		: m_Scene(scene)
	{
		if (!ScriptEngine::IsInitialized())
			return;

		ST_CORE_VERIFY(IsScriptThread(), "A scene runs on the thread of the script engine");
		if (IsScriptThread())
			m_ID = BeginScriptRun(*this);
	}

	ScriptRun::~ScriptRun()
	{
		Stop();
	}

	void ScriptRun::Start()
	{
		if (!IsActive())
		{
			ReportInactive();
			return;
		}

		Synchronize();
	}

	void ScriptRun::BeginUpdate(float timestep)
	{
		if (!IsActive())
		{
			ReportInactive();
			return;
		}

		m_Time += timestep;
		Synchronize();
	}

	void ScriptRun::FixedUpdate(float timestep)
	{
		if (!IsActive())
			return;

		m_Dispatching++;
		const size_t count = m_Instances.size();
		for (size_t i = 0; i < count; i++)
		{
			Instance& instance = *m_Instances[i];
			if (instance.State == InstanceState::Created && instance.OnFixedUpdate && instance.Handle.IsActiveInHierarchy())
				Call(instance, instance.OnFixedUpdate, "on_fixed_update", timestep);
		}
		m_Dispatching--;

		DestroyPendingEntities();
	}

	void ScriptRun::OnPhysicsStep()
	{
		PhysicsWorld2D* physics = m_Scene.GetPhysicsWorld();
		if (!IsActive() || !physics)
			return;

		// The events stay those of the step, whatever the scripts do.
		const std::vector<ContactEvent2D> events = physics->GetContactEvents();
		m_Dispatching++;
		for (const ContactEvent2D& event : events)
		{
			DispatchContact(event, true);
			DispatchContact(event, false);
		}
		m_Dispatching--;

		DestroyPendingEntities();
	}

	void ScriptRun::Update(float timestep)
	{
		if (!IsActive())
			return;

		m_Dispatching++;
		const size_t count = m_Instances.size();
		for (size_t i = 0; i < count; i++)
		{
			Instance& instance = *m_Instances[i];
			if (instance.State == InstanceState::Created && instance.OnUpdate && instance.Handle.IsActiveInHierarchy())
				Call(instance, instance.OnUpdate, "on_update", timestep);
		}
		m_Dispatching--;

		DestroyPendingEntities();
	}

	void ScriptRun::OnDestroyEntity(Entity entity)
	{
		// While the run stops, every instance has ended already.
		if (!IsActive() || m_Stopping)
			return;

		// Everything that goes ends before the first on_destroy runs, so that no script gets
		// hold of a new instance of an entity on its way out.
		std::vector<Instance*> ending;
		for (const Entity subtreeEntity : GetSubtree(entity))
		{
			if (const auto found = m_InstanceMap.find(subtreeEntity); found != m_InstanceMap.end())
			{
				ending.push_back(found->second);
				continue;
			}

			if (!subtreeEntity.HasComponent<ScriptComponent>())
				continue;

			Scope<Instance> placeholder = CreateScope<Instance>();
			placeholder->Handle = subtreeEntity;
			placeholder->State = InstanceState::Ended;
			m_InstanceMap[subtreeEntity] = placeholder.get();
			m_Instances.push_back(std::move(placeholder));
		}

		for (Instance* instance : ending)
			End(*instance);
	}

	void ScriptRun::Stop()
	{
		if (!IsActive())
		{
			m_Stopped = true;
			return;
		}

		DestroyPendingEntities();

		m_Stopping = true;
		m_Dispatching++;
		for (size_t i = 0; i < m_Instances.size(); i++)
			End(*m_Instances[i]);
		m_Dispatching--;

		DestroyPendingEntities();

		m_Stopped = true;
		m_PendingDestroy.clear();
		m_InstanceMap.clear();
		m_Instances.clear();
		m_Classes.clear();
		EndScriptRun(m_ID);
	}

	size_t ScriptRun::GetInstanceCount() const
	{
		return (size_t)std::count_if(m_InstanceMap.begin(), m_InstanceMap.end(), [](const auto& entry)
		{
			return entry.second->State == InstanceState::Made || entry.second->State == InstanceState::Created;
		});
	}

	bool ScriptRun::HasFailed(Entity entity) const
	{
		const auto found = m_InstanceMap.find(entity);
		return found != m_InstanceMap.end() && found->second->State == InstanceState::Failed;
	}

	py::object ScriptRun::GetInstance(Entity entity)
	{
		Instance* instance = Find(entity);
		if (!instance || (instance->State != InstanceState::Made && instance->State != InstanceState::Created))
			return py::none();

		return instance->Object;
	}

	py::object ScriptRun::AddScript(Entity entity, const py::handle& scriptClass)
	{
		if (m_Stopping)
			throw std::runtime_error("no script can be added while the scene stops");

		const auto [file, className] = GetScriptName(scriptClass);
		std::optional<std::vector<ScriptField>> fields = ReadScriptFields(scriptClass, file, className);

		// The entity's script ends first. Its on_destroy can give the entity yet another one.
		while (true)
		{
			const auto found = m_InstanceMap.find(entity);
			if (found == m_InstanceMap.end() || found->second->State == InstanceState::Ended)
				break;

			End(*found->second);
		}

		ScriptComponent& component = entity.AddOrReplaceComponent<ScriptComponent>();
		component.File = file;
		component.ClassName = className;
		component.Fields.clear();

		// Other entities that name the class in this run get it as well.
		std::optional<ScriptClass>& cached = m_Classes[GetClassKey(file, className)];
		if (fields)
			cached = ScriptClass{ py::reinterpret_borrow<py::object>(scriptClass), std::move(*fields) };
		else
			cached.reset();

		Instance* instance = Make(entity, file, className, cached ? &*cached : nullptr);
		if (!instance || (instance->State != InstanceState::Made && instance->State != InstanceState::Created))
			return py::none();

		return instance->Object;
	}

	void ScriptRun::RemoveScript(Entity entity)
	{
		if (!entity.HasComponent<ScriptComponent>())
			throw py::value_error(fmt::format("the entity '{0}' has no script", entity.GetName()));

		if (const auto found = m_InstanceMap.find(entity); found != m_InstanceMap.end())
			End(*found->second);

		// on_destroy may have removed it already.
		if (entity.HasComponent<ScriptComponent>())
			entity.RemoveComponent<ScriptComponent>();
	}

	void ScriptRun::QueueDestroy(Entity entity)
	{
		m_PendingDestroy.push_back(entity);
	}

	void ScriptRun::DestroyPendingEntities()
	{
		// What on_destroy destroys joins the queue as it is gone through.
		for (size_t i = 0; i < m_PendingDestroy.size(); i++)
		{
			const Entity entity = m_PendingDestroy[i];
			if (entity.IsValid())
				m_Scene.DestroyEntity(entity);
		}

		m_PendingDestroy.clear();
	}

	py::object ScriptRun::Wrap(Entity entity) const
	{
		if (!entity.IsValid())
			return py::none();

		return py::cast(ScriptEntity{ entity, m_ID });
	}

	void ScriptRun::ReportInactive()
	{
		if (m_Stopped || m_ReportedInactive || m_Scene.GetAllEntitiesWith<ScriptComponent>().empty())
			return;

		m_ReportedInactive = true;
		ST_CORE_ERROR("The scripts of the scene do not run: the script engine did not run when the scene started");
	}

	void ScriptRun::Synchronize()
	{
		// End the instances whose entities no longer have the script they were made for.
		for (size_t i = 0; i < m_Instances.size(); i++)
		{
			Instance& instance = *m_Instances[i];
			if (instance.State != InstanceState::Ended && !IsCurrent(instance))
				End(instance);
		}
		Compact();

		// Make the instances that are missing, in the order of the hierarchy.
		std::vector<Entity> missing;
		for (const EntityHandle handle : m_Scene.GetAllEntitiesWith<ScriptComponent>())
		{
			const Entity entity(handle, &m_Scene);
			if (!m_InstanceMap.contains(handle) && entity.IsActiveInHierarchy())
				missing.push_back(entity);
		}

		if (missing.size() > 1)
		{
			std::unordered_map<EntityHandle, size_t> positions;
			const std::vector<Entity> order = m_Scene.GetEntitiesInOrder();
			positions.reserve(order.size());
			for (size_t i = 0; i < order.size(); i++)
				positions[order[i]] = i;

			std::sort(missing.begin(), missing.end(), [&positions](Entity a, Entity b)
			{
				return positions.at(a) < positions.at(b);
			});
		}

		for (const Entity entity : missing)
		{
			// What the instances before it did may have changed the entity.
			if (entity.IsValid() && !m_InstanceMap.contains(entity) && entity.IsActiveInHierarchy() && entity.HasComponent<ScriptComponent>())
				Make(entity);
		}

		// on_create where it is due, in the order the instances were made.
		m_Dispatching++;
		for (size_t i = 0; i < m_Instances.size(); i++)
			Prepare(*m_Instances[i]);
		m_Dispatching--;

		DestroyPendingEntities();
	}

	bool ScriptRun::IsCurrent(const Instance& instance) const
	{
		if (!instance.Handle.IsValid())
			return false;

		const ScriptComponent* component = instance.Handle.TryGetComponent<ScriptComponent>();
		return component && component->ClassName == instance.ClassName
			&& (component->File == instance.File || AssetPath::Equals(component->File, instance.File));
	}

	const ScriptClass* ScriptRun::FindClass(const std::string& file, const std::string& className)
	{
		const auto [found, inserted] = m_Classes.try_emplace(GetClassKey(file, className));
		if (inserted)
			found->second = LoadScriptClass(file, className);

		return found->second ? &*found->second : nullptr;
	}

	ScriptRun::Instance* ScriptRun::Find(Entity entity)
	{
		if (const auto found = m_InstanceMap.find(entity); found != m_InstanceMap.end())
		{
			Instance& instance = *found->second;
			if (instance.State == InstanceState::Ended || instance.State == InstanceState::Failed)
				return nullptr;
			if (IsCurrent(instance))
				return &instance;

			// The entity names another script since the last update.
			End(instance);
			if (const auto again = m_InstanceMap.find(entity); again != m_InstanceMap.end() && again->second == &instance)
				m_InstanceMap.erase(again);

			return Find(entity);
		}

		if (m_Stopping || !entity.HasComponent<ScriptComponent>())
			return nullptr;

		return Make(entity);
	}

	ScriptRun::Instance* ScriptRun::Make(Entity entity)
	{
		// Copies: loading the class runs the code of its file, which can change the entity.
		const ScriptComponent& component = entity.GetComponent<ScriptComponent>();
		const std::string file = component.File;
		const std::string className = component.ClassName;
		const ScriptClass* scriptClass = FindClass(file, className);

		const ScriptComponent* now = entity.TryGetComponent<ScriptComponent>();
		if (!now || now->File != file || now->ClassName != className)
			return nullptr;

		return Make(entity, file, className, scriptClass);
	}

	ScriptRun::Instance* ScriptRun::Make(Entity entity, const std::string& file, const std::string& className, const ScriptClass* scriptClass)
	{
		// An instance the entity still has ends first.
		while (true)
		{
			const auto found = m_InstanceMap.find(entity);
			if (found == m_InstanceMap.end() || found->second->State == InstanceState::Ended)
				break;

			End(*found->second);
		}

		Scope<Instance> owned = CreateScope<Instance>();
		Instance& instance = *owned;
		instance.Handle = entity;
		instance.File = file;
		instance.ClassName = className;
		m_InstanceMap[entity] = &instance;
		m_Instances.push_back(std::move(owned));

		if (!scriptClass)
		{
			instance.State = InstanceState::Failed;
			return &instance;
		}

		try
		{
			// Everything that comes from the class and the component is taken before Python
			// code runs, which can change both.
			const py::object type = scriptClass->Class;
			const ScriptComponent& component = entity.GetComponent<ScriptComponent>();
			std::vector<std::pair<py::str, py::object>> values;
			values.reserve(scriptClass->Fields.size());
			for (const ScriptField& field : scriptClass->Fields)
			{
				py::object value = ToPython(field.Default);
				if (const auto found = component.Fields.find(field.Name); found != component.Fields.end())
				{
					const ScriptFieldType kind = GetScriptFieldType(found->second);
					if (kind == field.Type)
						value = ToPython(found->second);
					else if (kind == ScriptFieldType::Int && field.Type == ScriptFieldType::Float)
						value = py::float_((double)std::get<int64_t>(found->second));
				}

				values.emplace_back(py::str(field.Name), std::move(value));
			}

			instance.Object = type.attr("__new__")(type);
			py::setattr(instance.Object, "_strata_entity", Wrap(entity));
			for (const auto& [name, value] : values)
				py::setattr(instance.Object, name, value);

			const py::object object = instance.Object;
			object.attr("__init__")();

			// __init__ may have ended its own script.
			if (instance.State != InstanceState::Made)
				return &instance;

			instance.OnCreate = FindMethod(object, "on_create");
			instance.OnFixedUpdate = FindMethod(object, "on_fixed_update");
			instance.OnUpdate = FindMethod(object, "on_update");
			instance.OnDestroy = FindMethod(object, "on_destroy");
			instance.OnCollisionBegin = FindMethod(object, "on_collision_begin");
			instance.OnCollisionEnd = FindMethod(object, "on_collision_end");
			instance.OnTriggerEnter = FindMethod(object, "on_trigger_enter");
			instance.OnTriggerExit = FindMethod(object, "on_trigger_exit");
		}
		catch (const py::error_already_set& error)
		{
			Fail(instance, error, "__init__");
		}

		return &instance;
	}

	bool ScriptRun::Prepare(Instance& instance)
	{
		if (!instance.Handle.IsValid() || !instance.Handle.IsActiveInHierarchy())
			return false;

		if (instance.State == InstanceState::Made && !m_Stopping)
		{
			// Created before on_create runs, which can do anything, including ending it.
			instance.State = InstanceState::Created;
			if (instance.OnCreate)
				Call(instance, instance.OnCreate, "on_create");
		}

		return instance.State == InstanceState::Created && instance.Handle.IsValid() && instance.Handle.IsActiveInHierarchy();
	}

	void ScriptRun::End(Instance& instance)
	{
		if (instance.State == InstanceState::Ended)
			return;

		const bool created = instance.State == InstanceState::Created;
		instance.State = InstanceState::Ended;
		if (created && instance.OnDestroy)
			Call(instance, instance.OnDestroy, "on_destroy");

		Release(instance);
	}

	void ScriptRun::Release(Instance& instance)
	{
		instance.OnCreate = py::object();
		instance.OnFixedUpdate = py::object();
		instance.OnUpdate = py::object();
		instance.OnDestroy = py::object();
		instance.OnCollisionBegin = py::object();
		instance.OnCollisionEnd = py::object();
		instance.OnTriggerEnter = py::object();
		instance.OnTriggerExit = py::object();
		instance.Object = py::object();
	}

	void ScriptRun::Fail(Instance& instance, const py::error_already_set& error, const char* method)
	{
		instance.State = InstanceState::Failed;
		const std::string name = instance.Handle.IsValid() ? instance.Handle.GetName() : std::string();
		ST_CORE_ERROR("The script {0} of the entity '{1}' failed in {2} and stops:\n{3}", instance.ClassName, name, method, FormatPythonError(error));
		Release(instance);
	}

	template<typename... Args>
	bool ScriptRun::Call(Instance& instance, const py::object& method, const char* name, Args&&... args)
	{
		// The instance can end, and let go of its methods, while one of them runs.
		const py::object callable = method;
		try
		{
			callable(std::forward<Args>(args)...);
			return true;
		}
		catch (const py::error_already_set& error)
		{
			Fail(instance, error, name);
			return false;
		}
	}

	void ScriptRun::DispatchContact(const ContactEvent2D& event, bool sideA)
	{
		const Entity collider = sideA ? event.ColliderA : event.ColliderB;
		const Entity body = sideA ? event.BodyA : event.BodyB;
		const Entity otherCollider = sideA ? event.ColliderB : event.ColliderA;
		const Entity otherBody = sideA ? event.BodyB : event.BodyA;
		// From the entity of the script to the other one.
		const glm::vec2 normal = sideA ? event.Normal : glm::vec2(0.0f) - event.Normal;

		const char* name = "";
		py::object Instance::* method = nullptr;
		switch (event.Type)
		{
			case ContactEventType::CollisionBegin:
				name = "on_collision_begin";
				method = &Instance::OnCollisionBegin;
				break;
			case ContactEventType::CollisionEnd:
				name = "on_collision_end";
				method = &Instance::OnCollisionEnd;
				break;
			case ContactEventType::TriggerBegin:
				name = "on_trigger_enter";
				method = &Instance::OnTriggerEnter;
				break;
			case ContactEventType::TriggerEnd:
				name = "on_trigger_exit";
				method = &Instance::OnTriggerExit;
				break;
		}

		py::object contact;
		const Entity listeners[] = { collider, body };
		for (size_t i = 0; i < 2; i++)
		{
			const Entity entity = listeners[i];
			// A collider of the body's own entity hears of it once.
			if (i == 1 && body == collider)
				break;
			if (!entity.IsValid() || !entity.HasComponent<ScriptComponent>())
				continue;

			Instance* instance = Find(entity);
			if (!instance || !Prepare(*instance) || !(instance->*method))
				continue;

			if (!contact)
				contact = py::cast(ScriptContact{ Wrap(otherCollider), Wrap(otherBody), event.Point, normal });

			Call(*instance, instance->*method, name, contact);
		}
	}

	void ScriptRun::Compact()
	{
		if (m_Dispatching > 0)
			return;

		std::erase_if(m_InstanceMap, [](const auto& entry) { return entry.second->State == InstanceState::Ended; });
		std::erase_if(m_Instances, [](const Scope<Instance>& instance) { return instance->State == InstanceState::Ended; });
	}

	py::object ScriptRun::ToPython(const ScriptFieldValue& value) const
	{
		switch (GetScriptFieldType(value))
		{
			case ScriptFieldType::Bool:
				return py::bool_(std::get<bool>(value));
			case ScriptFieldType::Int:
				return py::int_(std::get<int64_t>(value));
			case ScriptFieldType::Float:
				return py::float_(std::get<double>(value));
			case ScriptFieldType::String:
				return py::str(std::get<std::string>(value));
			case ScriptFieldType::Vec2:
				return py::cast(std::get<glm::vec2>(value));
			case ScriptFieldType::Vec3:
				return py::cast(std::get<glm::vec3>(value));
			case ScriptFieldType::Vec4:
				return py::cast(std::get<glm::vec4>(value));
			case ScriptFieldType::Entity:
				return Wrap(m_Scene.FindEntity(std::get<UUID>(value)));
		}

		ST_CORE_ASSERT(false, "Unknown kind of script field");
		return py::none();
	}

}
