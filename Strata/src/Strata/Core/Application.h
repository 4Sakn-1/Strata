#pragma once

#include "Strata/Core/Base.h"

#include "Strata/Core/Window.h"
#include "Strata/Core/LayerStack.h"
#include "Strata/Events/Event.h"
#include "Strata/Events/ApplicationEvent.h"

#include "Strata/Core/Timestep.h"

#include <glm/glm.hpp>

#include <functional>
#include <optional>
#include <mutex>
#include <string>
#include <vector>

int main(int argc, char** argv);

namespace Strata {

	class GraphicsContext;

	/// The command line the process was started with.
	struct ApplicationCommandLineArgs
	{
		int Count = 0;
		char** Args = nullptr;

		const char* operator[](int index) const
		{
			ST_CORE_ASSERT(index < Count);
			return Args[index];
		}
	};

	/// Everything an Application needs to know to start up.
	struct ApplicationSpecification
	{
		std::string Name = "Strata Application";
		/// Directory made current before anything else happens. Empty keeps the current one.
		std::string WorkingDirectory;
		ApplicationCommandLineArgs CommandLineArgs;

		uint32_t WindowWidth = 1600;
		uint32_t WindowHeight = 900;
		bool Fullscreen = false;
		bool Resizable = true;
		bool VSync = true;
		/// Create the window hidden. It still receives a swap chain; used by automated tests.
		bool WindowVisible = true;

		/// Run without a window: nothing is presented, rendering goes to off-screen targets and
		/// no audio device is opened, so that sounds are mixed in silence as far as the frames
		/// take them (see AudioEngine). Used by tests, exports and unattended AI-driven sessions.
		bool Headless = false;
		/// When greater than zero every frame advances time by exactly this many seconds,
		/// regardless of how long the frame really took. Makes runs deterministic.
		float FixedTimestep = 0.0f;
		/// When greater than zero the application closes itself after this many frames.
		uint64_t MaxFrames = 0;

		/// Create a GPU device. Tools that never render can turn this off.
		bool EnableGraphics = true;
		/// Start the script engine, which runs the Python scripts of scenes. Tools that never
		/// run a scene can turn this off.
		bool EnableScripting = true;
		/// Enable GPU API validation. Defaults to on in Debug builds.
#ifdef ST_DEBUG
		bool EnableGraphicsValidation = true;
#else
		bool EnableGraphicsValidation = false;
#endif
	};

	/// Owns the window, the GPU device, the layer stack and the frame loop.
	///
	/// Exactly one Application exists at a time. Clients derive from it, push their layers in
	/// the constructor and return the instance from CreateApplication().
	class Application
	{
	public:
		/// The longest time, in seconds, that a frame measured by the clock lasts. A debugger
		/// break or a dragged window would otherwise make one enormous step that sends
		/// gameplay and physics flying.
		static constexpr float MaxFrameTime = 0.25f;
		/// How long, in seconds of the clock, messages at most wait in the buffers of the log
		/// while frames run: after a frame, the log is written out when it was not for this
		/// long. Warnings and errors are written at once, and the rest when the application
		/// closes, but a program that is killed, as by Ctrl+C, does not close.
		static constexpr double LogFlushInterval = 1.0;

		Application(const ApplicationSpecification& specification);
		/// Detaches and deletes the layers while the GPU device still exists, then shuts down
		/// scripting, audio, the assets of the active project, the renderer and the window.
		virtual ~Application();

		Application(const Application&) = delete;
		Application& operator=(const Application&) = delete;

		/// Routes an event to the input system and then to the layers, top to bottom. Window
		/// events arrive here automatically; tools may call it to synthesize input. A request
		/// to close the window closes the application unless a layer handles it.
		void OnEvent(Event& e);

		/// Attaches @p layer above the regular layers and below the overlays. The application
		/// owns it from then on and deletes it at its end, unless it is popped before. Layers
		/// cannot change while they update or handle an event: submit the change to the main
		/// thread there.
		void PushLayer(Layer* layer);
		/// Attaches @p layer above everything, like PushLayer.
		void PushOverlay(Layer* layer);
		/// Detaches @p layer, one of the regular layers, and gives it back to the caller, who
		/// deletes it.
		void PopLayer(Layer* layer);
		/// Detaches @p layer, one of the overlays, and gives it back to the caller.
		void PopOverlay(Layer* layer);
		/// The layers, bottom to top: those pushed with PushLayer, then the overlays.
		const LayerStack& GetLayerStack() const { return m_LayerStack; }

		/// False for headless applications.
		bool HasWindow() const { return m_Window != nullptr; }
		/// The window of the application. Asking a headless application for it is a mistake of
		/// the caller that only Debug builds catch (see HasWindow).
		Window& GetWindow() { ST_CORE_ASSERT(m_Window, "Headless applications have no window"); return *m_Window; }

		/// False when graphics are disabled or no suitable GPU was found. A windowed application
		/// that finds no GPU closes itself with exit code 1; a headless one keeps running.
		bool HasGraphicsContext() const { return m_GraphicsContext != nullptr; }
		/// The GPU device and, with a window, its swap chain. Asking for it while
		/// HasGraphicsContext is false is a mistake of the caller that only Debug builds catch.
		GraphicsContext& GetGraphicsContext() { ST_CORE_ASSERT(m_GraphicsContext, "The application has no graphics context"); return *m_GraphicsContext; }

		/// The size in pixels that layers draw the application at: that of the window, pixel
		/// for pixel, or the size of the window in the specification when there is none or it
		/// has no size at the moment.
		glm::uvec2 GetDrawingSize() const;

		/// Asks the frame loop to stop after the current frame.
		void Close();
		/// Like Close, and makes the process return @p exitCode.
		void Close(int exitCode);
		/// True until Close is called. The frame loop stops after the frame in which it turns false.
		bool IsRunning() const { return m_Running; }
		/// What the process returns once the application ends: 0 unless Close was given another
		/// code.
		int GetExitCode() const { return m_ExitCode; }

		/// The one application that exists. Calling it when none exists is a mistake of the caller
		/// that only Debug builds catch (see Exists).
		static Application& Get() { ST_CORE_ASSERT(s_Instance, "No application exists"); return *s_Instance; }
		/// True between construction and destruction of the application.
		static bool Exists() { return s_Instance != nullptr; }

		/// The specification the application was created with.
		const ApplicationSpecification& GetSpecification() const { return m_Specification; }

		/// Queues @p function to run on the main thread at the start of the next frame.
		/// Safe to call from any thread.
		void SubmitToMainThread(const std::function<void()>& function);

		/// Runs the frame loop until Close is called.
		void Run();
		/// Runs a single frame. Tools and tests use it to step the application manually.
		/// Running a frame while one runs, from a layer or a function submitted to the main
		/// thread, is a mistake of the caller.
		void RunFrame();
		/// Runs a single frame that lasts @p frameTime, whatever the clock and the fixed
		/// timestep say, for tools that decide how far each frame moves the application on, as
		/// the editor does for AI agents. The next frame that follows the clock is measured from
		/// the start of this one. A time that is negative or not finite is a mistake of the
		/// caller.
		void RunFrame(Timestep frameTime);

		/// Number of frames completed since the application started.
		uint64_t GetFrameCount() const { return m_FrameCount; }
		/// Duration of the frame currently being processed.
		Timestep GetFrameTime() const { return m_FrameTime; }
		/// True while the drawable area of the window has a size of zero. The layers are neither
		/// updated nor drawn meanwhile; functions submitted to the main thread still run.
		bool IsMinimized() const { return m_Minimized; }
	private:
		bool OnWindowClose(WindowCloseEvent& e);
		bool OnWindowResize(WindowResizeEvent& e);

		void ExecuteMainThreadQueue();
		// The frame, once its time is known.
		void ProcessFrame();
	private:
		ApplicationSpecification m_Specification;
		Scope<Window> m_Window;
		Scope<GraphicsContext> m_GraphicsContext;
		bool m_Running = true;
		bool m_Minimized = false;
		int m_ExitCode = 0;
		LayerStack m_LayerStack;
		// How many loops over the layers are running, during which the layers cannot change.
		uint32_t m_LayerIterationDepth = 0;
		uint32_t m_FrameDepth = 0;
		double m_LastFrameTime = 0.0;
		std::optional<double> m_LastLogFlushTime;
		Timestep m_FrameTime;
		uint64_t m_FrameCount = 0;

		std::vector<std::function<void()>> m_MainThreadQueue;
		std::mutex m_MainThreadQueueMutex;
	private:
		static Application* s_Instance;
		friend int ::main(int argc, char** argv);
	};

	// To be defined in CLIENT
	Application* CreateApplication(ApplicationCommandLineArgs args);

}
