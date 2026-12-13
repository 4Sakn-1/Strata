#include "stpch.h"
#include "Strata/Game/Game.h"

#include "Strata/Audio/SceneAudio.h"
#include "Strata/Core/FileSystem.h"
#include "Strata/Core/Log.h"
#include "Strata/Physics/PhysicsSettings.h"
#include "Strata/Project/Project.h"
#include "Strata/Renderer/Framebuffer.h"
#include "Strata/Scene/Entity.h"
#include "Strata/Scene/Scene.h"
#include "Strata/Scene/SceneRenderer.h"
#include "Strata/Scene/SceneSerializer.h"

#include <string>
#include <utility>

namespace Strata {

	namespace {

		// The settings that the scenes of a game that starts run with.
		PhysicsSettings GetPhysicsSettings()
		{
			const Ref<Project>& project = Project::GetActive();
			return project ? project->GetSpecification().Physics : PhysicsSettings();
		}

	}

	Game* Game::s_Running = nullptr;

	Game::~Game()
	{
		Stop();
	}

	bool Game::Start()
	{
		ST_CORE_VERIFY(!m_Running, "The game runs already");
		ST_CORE_VERIFY(!s_Running, "Another game runs already");

		const Ref<Project>& project = Project::GetActive();
		if (!project)
		{
			ST_CORE_ERROR("A game cannot start without a project");
			return false;
		}

		const ProjectSpecification& specification = project->GetSpecification();
		if (specification.StartScene.empty())
		{
			ST_CORE_ERROR("The game '{0}' cannot start: its project names no start scene", specification.Name);
			return false;
		}

		const Ref<Scene> scene = SceneSerializer::Load(specification.StartScene);
		if (!scene)
			return false;

		return Begin(scene);
	}

	bool Game::Start(const Ref<Scene>& scene)
	{
		ST_CORE_VERIFY(!m_Running, "The game runs already");
		ST_CORE_VERIFY(!s_Running, "Another game runs already");
		ST_CORE_VERIFY(scene, "A game cannot start without a scene");
		ST_CORE_VERIFY(!scene->IsRunning(), "A game cannot start with a scene that runs already");

		return Begin(scene);
	}

	bool Game::Begin(const Ref<Scene>& scene)
	{
		m_Scene = scene;
		m_NextScene.reset();
		m_Ended = false;
		m_Paused = false;
		m_Held = false;
		m_ExitCode = 0;
		m_CursorMode = CursorMode::Normal;
		m_Physics = GetPhysicsSettings();

		// The game runs before its scene starts: the scripts that start with the scene may
		// change it or end the game straight away.
		m_Running = true;
		s_Running = this;

		if (m_Scene->OnRuntimeStart(m_Physics))
			return true;

		m_Scene.reset();
		m_NextScene.reset();
		m_Running = false;
		s_Running = nullptr;
		return false;
	}

	void Game::Stop()
	{
		if (!m_Running)
			return;

		// The scripts hear of the stop while the game still runs, so that what they do then
		// works as it does at any other time. The scene they ask for is forgotten below.
		if (m_Scene->IsRunning())
			m_Scene->OnRuntimeStop();

		m_Scene.reset();
		m_NextScene.reset();
		m_Running = false;
		m_Paused = false;
		m_Held = false;
		s_Running = nullptr;
	}

	void Game::OnUpdate(Timestep timestep)
	{
		ST_CORE_VERIFY(m_Running, "Only a game that runs can be updated");
		if (!m_Paused && !m_Held)
			Update(timestep);
	}

	void Game::SetPaused(bool paused)
	{
		ST_CORE_VERIFY(m_Running, "Only a game that runs can be paused");
		m_Paused = paused;
		HoldSounds();
	}

	void Game::Step(Timestep timestep)
	{
		ST_CORE_VERIFY(m_Running, "Only a game that runs can be stepped");
		ST_CORE_VERIFY(m_Paused, "Only a game that is paused can be stepped");
		if (m_Paused && !m_Held)
			Update(timestep);
	}

	void Game::SetHeld(bool held)
	{
		ST_CORE_VERIFY(m_Running, "Only a game that runs can be held");
		m_Held = held;
		HoldSounds();
	}

	void Game::HoldSounds()
	{
		if (m_Scene && m_Scene->IsRunning())
		{
			if (SceneAudio* audio = m_Scene->GetAudio())
				audio->SetHeld(AreSoundsHeld());
		}
	}

	void Game::Update(Timestep timestep)
	{
		if (m_Ended)
			return;

		m_Scene->OnUpdateRuntime(timestep);

		if (m_NextScene && !m_Ended)
			ChangeScene();
	}

	void Game::ChangeScene()
	{
		// What the scripts of the two scenes ask for while one stops and the other starts
		// happens at the end of the next update.
		const Ref<Scene> next = std::exchange(m_NextScene, nullptr);

		m_Scene->OnRuntimeStop();
		if (m_Ended)
			return;

		m_Scene = next;
		if (!m_Scene->OnRuntimeStart(m_Physics, AreSoundsHeld()))
		{
			// The scene has said why. Without a scene that runs, the game cannot go on.
			m_Ended = true;
			m_ExitCode = 1;
		}
	}

	bool Game::Render(const Ref<Framebuffer>& target)
	{
		ST_CORE_VERIFY(m_Running, "Only a game that runs can be drawn");

		if (m_Scene->GetPrimaryCameraEntity())
			return SceneRenderer::Render(*m_Scene, target);

		if (!target || !target->GetHandle())
		{
			ST_CORE_ERROR("A game cannot be drawn without a framebuffer to draw it into");
			return false;
		}

		target->Clear({ 0.0f, 0.0f, 0.0f, 1.0f });
		return true;
	}

	bool Game::LoadScene(std::string_view path)
	{
		ST_CORE_VERIFY(m_Running, "Only a game that runs can change its scene");

		Ref<Scene> scene = SceneSerializer::Load(path);
		if (!scene)
			return false;

		if (!m_Ended)
			m_NextScene = std::move(scene);
		return true;
	}

	void Game::Quit(int exitCode)
	{
		ST_CORE_VERIFY(m_Running, "Only a game that runs can quit");

		m_Ended = true;
		m_ExitCode = exitCode;
		m_NextScene.reset();
	}

	std::filesystem::path Game::GetDataDirectory(std::string_view gameName)
	{
		const std::filesystem::path userData = FileSystem::GetUserDataDirectory();
		if (userData.empty() || !Project::IsValidName(gameName))
			return {};

		return userData / FileSystem::ToPath(gameName);
	}

	std::string Game::GetStartFailureMessage(std::string_view gameName, uint64_t loggedBefore, const std::filesystem::path& logFile)
	{
		std::string message = fmt::format("{0} cannot start.", gameName);

		std::vector<std::string> errors;
		for (const LogMessage& logged : Log::GetHistorySince(loggedBefore).Messages)
		{
			if (logged.Level >= LogLevel::Error)
				errors.push_back(logged.Message);
		}
		if (!errors.empty())
			message += "\n";
		for (size_t i = 0; i < errors.size() && i < MaxReportedStartErrors; i++)
			message += "\n" + errors[i];
		if (errors.size() > MaxReportedStartErrors)
			message += fmt::format("\n...and {0} more.", errors.size() - MaxReportedStartErrors);

		if (!logFile.empty())
			message += fmt::format("\n\nThe log says more: {0}", FileSystem::ToString(logFile));
		return message;
	}

}
