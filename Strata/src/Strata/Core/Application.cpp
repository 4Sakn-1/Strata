#include "stpch.h"
#include "Strata/Core/Application.h"

#include "Strata/Core/FileSystem.h"
#include "Strata/Core/Input.h"
#include "Strata/Core/Log.h"

#include "Strata/Asset/AssetManager.h"
#include "Strata/Audio/AudioEngine.h"
#include "Strata/Project/Project.h"

#include "Strata/Renderer/GraphicsContext.h"
#include "Strata/Renderer/Renderer.h"

#include "Strata/Scripting/ScriptEngine.h"

#include "Strata/Utils/PlatformUtils.h"

#include <cmath>
#include <thread>

namespace Strata {

	namespace {

		// Layers cannot change while the application loops over them.
		void VerifyLayersCanChange(uint32_t layerIterationDepth, const char* function)
		{
			ST_CORE_VERIFY(layerIterationDepth == 0, "Application::{0} cannot change the layers while they update or handle an event: submit the change to the main thread", function);
		}

		// A frame inside another would update the layers while they update.
		void VerifyNoFrameRuns(uint32_t frameDepth)
		{
			ST_CORE_VERIFY(frameDepth == 0, "Application::RunFrame cannot run a frame while one runs");
		}

		// Counts what runs while it runs, such as a loop over the layers or a frame, also when
		// it ends by an exception.
		class ScopedDepth
		{
		public:
			explicit ScopedDepth(uint32_t& depth)
				: m_Depth(depth)
			{
				m_Depth++;
			}

			~ScopedDepth() { m_Depth--; }

			ScopedDepth(const ScopedDepth&) = delete;
			ScopedDepth& operator=(const ScopedDepth&) = delete;
		private:
			uint32_t& m_Depth;
		};

	}

	Application* Application::s_Instance = nullptr;

	Application::Application(const ApplicationSpecification& specification)
		: m_Specification(specification)
	{
		ST_PROFILE_FUNCTION();

		ST_CORE_VERIFY(!s_Instance, "Application already exists!");
		s_Instance = this;

		// Set working directory here
		if (!m_Specification.WorkingDirectory.empty())
		{
			std::error_code error;
			std::filesystem::current_path(FileSystem::ToPath(m_Specification.WorkingDirectory), error);
			if (error)
				ST_CORE_ERROR("Could not change the working directory to '{0}': {1}", m_Specification.WorkingDirectory, error.message());
		}

		Input::Reset();

		if (!m_Specification.Headless)
		{
			WindowProps windowProps(m_Specification.Name, m_Specification.WindowWidth, m_Specification.WindowHeight);
			windowProps.Resizable = m_Specification.Resizable;
			windowProps.Fullscreen = m_Specification.Fullscreen;
			windowProps.Visible = m_Specification.WindowVisible;

			m_Window = Window::Create(windowProps);
			if (!m_Window)
			{
				// A windowed application without a window cannot do anything useful.
				ST_CORE_CRITICAL("'{0}' could not create its window and will exit.", m_Specification.Name);
				Close(1);
				return;
			}

			m_Window->SetEventCallback(ST_BIND_EVENT_FN(Application::OnEvent));
		}

		if (m_Specification.EnableGraphics)
		{
			GraphicsContextSpecification contextSpecification;
			contextSpecification.TargetWindow = m_Window.get();
			contextSpecification.VSync = m_Specification.VSync;
			contextSpecification.EnableValidation = m_Specification.EnableGraphicsValidation;

			m_GraphicsContext = GraphicsContext::Create(contextSpecification);
			if (m_GraphicsContext)
			{
				Renderer::Init(*m_GraphicsContext);
			}
			else if (m_Window)
			{
				// A window that can never show anything is of no use to anyone.
				ST_CORE_CRITICAL("'{0}' could not create a graphics device and will exit.", m_Specification.Name);
				Close(1);
				return;
			}
			else
			{
				// Headless tools keep working: everything that does not render is still available.
				ST_CORE_WARN("'{0}' is running without a graphics device; nothing can be rendered.", m_Specification.Name);
			}
		}

		// An application that cannot play sounds still runs: AudioEngine::Init has said why,
		// and everything else works without them.
		AudioEngineSpecification audioSpecification;
		audioSpecification.UseDevice = !m_Specification.Headless;
		AudioEngine::Init(audioSpecification);

		// The same goes for scripts: ScriptEngine::Init says why they cannot run, and so does
		// every scene that would run some.
		if (m_Specification.EnableScripting)
			ScriptEngine::Init();

		m_LastFrameTime = Time::GetTime();
	}

	Application::~Application()
	{
		ST_PROFILE_FUNCTION();

		// Layers may own GPU resources: detach them while the device still exists.
		m_LayerStack.Clear();

		// Scripts may still play sounds as they end.
		ScriptEngine::Shutdown();
		AudioEngine::Shutdown();

		// So may the assets of the open project.
		Project::SetActive(nullptr);
		AssetManager::Shutdown();

		Renderer::Shutdown();
		m_GraphicsContext.reset();
		m_Window.reset();

		Input::Reset();
		s_Instance = nullptr;
	}

	void Application::PushLayer(Layer* layer)
	{
		ST_PROFILE_FUNCTION();

		ST_CORE_VERIFY(layer, "Application::PushLayer needs a layer");
		VerifyLayersCanChange(m_LayerIterationDepth, "PushLayer");
		m_LayerStack.PushLayer(layer);
		layer->OnAttach();
	}

	void Application::PushOverlay(Layer* layer)
	{
		ST_PROFILE_FUNCTION();

		ST_CORE_VERIFY(layer, "Application::PushOverlay needs a layer");
		VerifyLayersCanChange(m_LayerIterationDepth, "PushOverlay");
		m_LayerStack.PushOverlay(layer);
		layer->OnAttach();
	}

	void Application::PopLayer(Layer* layer)
	{
		ST_PROFILE_FUNCTION();

		VerifyLayersCanChange(m_LayerIterationDepth, "PopLayer");
		const bool popped = m_LayerStack.PopLayer(layer);
		ST_CORE_VERIFY(popped, "Application::PopLayer was given a layer that is not one of the regular layers of the application");
	}

	void Application::PopOverlay(Layer* layer)
	{
		ST_PROFILE_FUNCTION();

		VerifyLayersCanChange(m_LayerIterationDepth, "PopOverlay");
		const bool popped = m_LayerStack.PopOverlay(layer);
		ST_CORE_VERIFY(popped, "Application::PopOverlay was given a layer that is not one of the overlays of the application");
	}

	void Application::Close()
	{
		m_Running = false;
	}

	void Application::Close(int exitCode)
	{
		m_ExitCode = exitCode;
		m_Running = false;
	}

	void Application::SubmitToMainThread(const std::function<void()>& function)
	{
		std::scoped_lock<std::mutex> lock(m_MainThreadQueueMutex);

		m_MainThreadQueue.emplace_back(function);
	}

	void Application::OnEvent(Event& e)
	{
		ST_PROFILE_FUNCTION();

		EventDispatcher dispatcher(e);
		dispatcher.Dispatch<WindowResizeEvent>(ST_BIND_EVENT_FN(Application::OnWindowResize));

		// Input always mirrors the devices, whether or not a layer consumes the event.
		Input::OnEvent(e);

		{
			const ScopedDepth iteration(m_LayerIterationDepth);
			for (auto it = m_LayerStack.rbegin(); it != m_LayerStack.rend(); ++it)
			{
				if (e.Handled)
					break;
				(*it)->OnEvent(e);
			}
		}

		// The layers hear of a request to close the window first: one that handles it keeps
		// the application open, as an editor does that asks about unsaved changes.
		if (!e.Handled)
			dispatcher.Dispatch<WindowCloseEvent>(ST_BIND_EVENT_FN(Application::OnWindowClose));
	}

	void Application::Run()
	{
		ST_PROFILE_FUNCTION();

		while (m_Running)
			RunFrame();
	}

	glm::uvec2 Application::GetDrawingSize() const
	{
		if (m_GraphicsContext && !m_GraphicsContext->IsHeadless() && m_GraphicsContext->GetWidth() > 0 && m_GraphicsContext->GetHeight() > 0)
			return { m_GraphicsContext->GetWidth(), m_GraphicsContext->GetHeight() };

		return { m_Specification.WindowWidth, m_Specification.WindowHeight };
	}

	void Application::RunFrame()
	{
		VerifyNoFrameRuns(m_FrameDepth);

		const double time = Time::GetTime();
		if (m_Specification.FixedTimestep > 0.0f)
			m_FrameTime = m_Specification.FixedTimestep;
		else
			m_FrameTime = (float)std::min(time - m_LastFrameTime, (double)MaxFrameTime);
		m_LastFrameTime = time;

		ProcessFrame();
	}

	void Application::RunFrame(Timestep frameTime)
	{
		VerifyNoFrameRuns(m_FrameDepth);
		const float seconds = frameTime.GetSeconds();
		ST_CORE_VERIFY(std::isfinite(seconds) && seconds >= 0.0f, "A frame cannot last {0} seconds", seconds);

		m_FrameTime = frameTime;
		m_LastFrameTime = Time::GetTime();
		ProcessFrame();
	}

	void Application::ProcessFrame()
	{
		ST_PROFILE_SCOPE("RunLoop");
		const ScopedDepth frame(m_FrameDepth);

		ExecuteMainThreadQueue();

		if (!m_Minimized)
		{
			// Headless applications have no back buffer: layers update and render off-screen.
			const bool presenting = m_GraphicsContext && !m_GraphicsContext->IsHeadless();

			// When no back buffer can be acquired the whole frame is skipped, as if minimized.
			if (!presenting || m_GraphicsContext->BeginFrame())
			{
				Renderer::BeginFrame();

				{
					ST_PROFILE_SCOPE("LayerStack OnUpdate");

					const ScopedDepth iteration(m_LayerIterationDepth);
					for (Layer* layer : m_LayerStack)
						layer->OnUpdate(m_FrameTime);
				}

				Renderer::EndFrame();

				if (presenting)
					m_GraphicsContext->Present();
			}
		}
		else
		{
			// Nothing is visible: do not spin a CPU core while waiting to be restored.
			std::this_thread::sleep_for(std::chrono::milliseconds(16));
		}

		// Without a device, sounds go on by the time of the frame, as a device would play them.
		if (AudioEngine::IsInitialized())
			AudioEngine::Advance(m_FrameTime);

		// One-frame input transitions end here; events polled below belong to the next frame.
		Input::TransitionFrame();

		if (m_Window)
			m_Window->OnUpdate();

		const double time = Time::GetTime();
		if (!m_LastLogFlushTime || time - *m_LastLogFlushTime >= LogFlushInterval)
		{
			Log::Flush();
			m_LastLogFlushTime = time;
		}

		m_FrameCount++;
		if (m_Specification.MaxFrames > 0 && m_FrameCount >= m_Specification.MaxFrames)
			Close();
	}

	bool Application::OnWindowClose(WindowCloseEvent& e)
	{
		m_Running = false;
		return true;
	}

	bool Application::OnWindowResize(WindowResizeEvent& e)
	{
		ST_PROFILE_FUNCTION();

		if (e.GetWidth() == 0 || e.GetHeight() == 0)
		{
			m_Minimized = true;
			return false;
		}

		m_Minimized = false;
		if (m_GraphicsContext)
			m_GraphicsContext->Resize(e.GetWidth(), e.GetHeight());

		return false;
	}

	void Application::ExecuteMainThreadQueue()
	{
		// Run the functions outside the lock so they may queue further work.
		std::vector<std::function<void()>> queue;
		{
			std::scoped_lock<std::mutex> lock(m_MainThreadQueueMutex);
			queue.swap(m_MainThreadQueue);
		}

		for (auto& function : queue)
			function();
	}

}
