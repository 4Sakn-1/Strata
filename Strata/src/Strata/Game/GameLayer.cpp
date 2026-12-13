#include "stpch.h"
#include "Strata/Game/GameLayer.h"

#include "Strata/Core/Application.h"
#include "Strata/Renderer/Framebuffer.h"
#include "Strata/Renderer/Renderer.h"
#include "Strata/Scene/Scene.h"

#include <glm/glm.hpp>

namespace Strata {

	GameLayer::GameLayer(const Ref<Scene>& scene)
		: Layer("Game"), m_StartScene(scene)
	{
	}

	void GameLayer::OnAttach()
	{
		Application& application = Application::Get();

		if (application.HasGraphicsContext())
		{
			const glm::uvec2 size = application.GetDrawingSize();

			FramebufferSpecification specification;
			specification.Width = size.x;
			specification.Height = size.y;
			specification.DebugName = "Game";

			// Without a framebuffer, which has said why, the game is played without being seen.
			m_Framebuffer = Framebuffer::Create(specification);
		}

		const bool started = m_StartScene ? m_Game.Start(m_StartScene) : m_Game.Start();
		m_StartScene.reset();

		if (!started)
		{
			// The game has said why.
			m_CouldNotStart = true;
			application.Close(1);
			return;
		}

		CloseWhenEnded();
		ApplyCursorMode();
	}

	void GameLayer::OnDetach()
	{
		m_Game.Stop();
		ApplyCursorMode();
	}

	void GameLayer::OnUpdate(Timestep timestep)
	{
		if (!m_Game.IsRunning())
			return;

		m_Game.OnUpdate(timestep);
		CloseWhenEnded();
		ApplyCursorMode();
		Render();
	}

	void GameLayer::ApplyCursorMode()
	{
		Application& application = Application::Get();
		if (!application.HasWindow())
			return;

		const CursorMode mode = m_Game.IsRunning() ? m_Game.GetCursorMode() : CursorMode::Normal;
		Window& window = application.GetWindow();
		if (window.GetCursorMode() != mode)
			window.SetCursorMode(mode);
	}

	void GameLayer::CloseWhenEnded()
	{
		if (m_Game.HasEnded())
			Application::Get().Close(m_Game.GetExitCode());
	}

	void GameLayer::Render()
	{
		if (!m_Framebuffer)
			return;

		const glm::uvec2 size = Application::Get().GetDrawingSize();
		m_Framebuffer->Resize(size.x, size.y);

		m_Game.Render(m_Framebuffer);
		Renderer::PresentToScreen(m_Framebuffer, ScreenFit::Stretch);
	}

}
