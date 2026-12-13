#include "stpch.h"
#include "Strata/Scripting/SceneScripts.h"

#include "Strata/Scripting/ScriptRun.h"

namespace Strata {

	Scope<SceneScripts> SceneScripts::Create(Scene& scene)
	{
		return Scope<SceneScripts>(new SceneScripts(CreateScope<ScriptRun>(scene)));
	}

	SceneScripts::SceneScripts(Scope<ScriptRun> run)
		: m_Run(std::move(run))
	{
	}

	SceneScripts::~SceneScripts() = default;

	size_t SceneScripts::GetInstanceCount() const
	{
		return m_Run->GetInstanceCount();
	}

	bool SceneScripts::HasFailed(Entity entity) const
	{
		return m_Run->HasFailed(entity);
	}

	void SceneScripts::Start()
	{
		m_Run->Start();
	}

	void SceneScripts::BeginUpdate(float timestep)
	{
		m_Run->BeginUpdate(timestep);
	}

	void SceneScripts::FixedUpdate(float timestep)
	{
		m_Run->FixedUpdate(timestep);
	}

	void SceneScripts::OnPhysicsStep()
	{
		m_Run->OnPhysicsStep();
	}

	void SceneScripts::Update(float timestep)
	{
		m_Run->Update(timestep);
	}

	void SceneScripts::OnDestroyEntity(Entity entity)
	{
		m_Run->OnDestroyEntity(entity);
	}

	void SceneScripts::Stop()
	{
		m_Run->Stop();
	}

}
