#include "GraphicsTestUtils.h"
#include "Audio/AudioTestUtils.h"

#include <Strata/Audio/AudioEngine.h>
#include <Strata/Audio/Sound.h>
#include <Strata/Core/Application.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Input.h>
#include <Strata/Core/Layer.h>
#include <Strata/Core/LogFile.h>
#include <Strata/Events/KeyEvent.h>
#include <Strata/Events/MouseEvent.h>
#include <Strata/Renderer/GraphicsContext.h>
#include <Strata/Renderer/Renderer.h>
#include <Strata/Renderer/Renderer2D.h>
#include <Strata/Scripting/ScriptEngine.h>
#include <Strata/Utils/PlatformUtils.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <glm/gtc/matrix_transform.hpp>

#include <atomic>
#include <chrono>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Approx;

namespace {

	// An application that needs neither a window nor a GPU.
	ApplicationSpecification GetSpecification()
	{
		ApplicationSpecification specification;
		specification.Name = "ApplicationTests";
		specification.Headless = true;
		specification.EnableGraphics = false;
		return specification;
	}

	using EventLog = std::vector<std::string>;

	// Writes everything that happens to it into a shared log.
	class RecordingLayer : public Layer
	{
	public:
		RecordingLayer(const std::string& name, EventLog& log, bool handleEvents = false)
			: Layer(name), m_Log(log), m_HandleEvents(handleEvents)
		{
		}

		~RecordingLayer() override
		{
			m_Log.push_back(GetName() + ":destroyed");
		}

		void OnAttach() override { m_Log.push_back(GetName() + ":attach"); }
		void OnDetach() override { m_Log.push_back(GetName() + ":detach"); }

		void OnUpdate(Timestep ts) override
		{
			m_Log.push_back(GetName() + ":update");
			UpdateCount++;
			LastTimestep = ts;
		}

		void OnEvent(Event& event) override
		{
			m_Log.push_back(GetName() + ":" + event.GetName());
			if (m_HandleEvents)
				event.Handled = true;
		}

		int UpdateCount = 0;
		float LastTimestep = -1.0f;
	private:
		EventLog& m_Log;
		bool m_HandleEvents;
	};

	// Runs a function every frame.
	class FunctionLayer : public Layer
	{
	public:
		explicit FunctionLayer(std::function<void(Timestep)> function)
			: Layer("FunctionLayer"), m_Function(std::move(function))
		{
		}

		void OnUpdate(Timestep ts) override { m_Function(ts); }
	private:
		std::function<void(Timestep)> m_Function;
	};

	// Runs a function once, in the next update or the next event that reaches it.
	class OneShotLayer : public Layer
	{
	public:
		OneShotLayer()
			: Layer("OneShotLayer")
		{
		}

		void OnUpdate(Timestep) override { RunOnce(NextUpdate); }
		void OnEvent(Event&) override { RunOnce(NextEvent); }

		std::function<void()> NextUpdate;
		std::function<void()> NextEvent;
	private:
		static void RunOnce(std::function<void()>& function)
		{
			const std::function<void()> next = std::exchange(function, nullptr);
			if (next)
				next();
		}
	};

	// Restores the working directory when a test is done with it.
	class ScopedWorkingDirectory
	{
	public:
		ScopedWorkingDirectory()
			: m_Original(std::filesystem::current_path())
		{
		}

		~ScopedWorkingDirectory()
		{
			std::error_code error;
			std::filesystem::current_path(m_Original, error);
		}

		const std::filesystem::path& GetOriginal() const { return m_Original; }
	private:
		std::filesystem::path m_Original;
	};

}

TEST_CASE("Application exists between construction and destruction", "[core][application]")
{
	REQUIRE_FALSE(Application::Exists());

	{
		const ScopedErrorCounter errors;
		Application application(GetSpecification());

		CHECK(Application::Exists());
		CHECK(&Application::Get() == &application);
		CHECK(application.IsRunning());
		CHECK(application.GetExitCode() == 0);
		CHECK(application.GetFrameCount() == 0);
		CHECK_FALSE(application.IsMinimized());
		CHECK(application.GetSpecification().Name == "ApplicationTests");

		// Neither a window nor a GPU was asked for.
		CHECK_FALSE(application.HasWindow());
		CHECK_FALSE(application.HasGraphicsContext());
		CHECK_FALSE(Renderer::IsInitialized());

		// Only one application may exist at a time.
		CHECK_THROWS_AS(Application(GetSpecification()), AssertionException);
		CHECK(&Application::Get() == &application);
		CHECK(errors.GetErrorCount() == 1);

		// Frames run fine without anything to update or draw.
		application.RunFrame();
		CHECK(application.GetFrameCount() == 1);
	}

	CHECK_FALSE(Application::Exists());

	// And a new one can be created afterwards.
	Application second(GetSpecification());
	CHECK(&Application::Get() == &second);
}

TEST_CASE("Application writes the log out after frames, so that a program that is killed leaves it", "[core][application][log]")
{
	const std::filesystem::path file = CreateCleanDirectory("Application-LogFlush") / "Game.log";
	Application application(GetSpecification());
	const Scope<LogFile> logFile = LogFile::Open(file);
	REQUIRE(logFile);
	const auto isWritten = [&](std::string_view message)
	{
		const std::optional<std::string> text = FileSystem::ReadFileText(file);
		return text && text->find(message) != std::string::npos;
	};

	// Messages below warnings wait in the buffers, until the first frame writes them out.
	ST_INFO("Logged before the first frame");
	application.RunFrame(Timestep(1.0f / 60.0f));
	CHECK(isWritten("Logged before the first frame"));

	// And then the first frame once the interval is over.
	ST_INFO("Logged a while later");
	std::this_thread::sleep_for(std::chrono::duration<double>(Application::LogFlushInterval * 1.05));
	application.RunFrame(Timestep(1.0f / 60.0f));
	CHECK(isWritten("Logged a while later"));
}

TEST_CASE("Application runs the script engine unless it is told not to", "[core][application][scripting]")
{
	REQUIRE_FALSE(ScriptEngine::IsInitialized());

	{
		Application application(GetSpecification());
		CHECK(ScriptEngine::IsInitialized());
	}
	CHECK_FALSE(ScriptEngine::IsInitialized());

	// Tools that never run a scene do without Python.
	ApplicationSpecification specification = GetSpecification();
	specification.EnableScripting = false;
	Application application(specification);
	CHECK_FALSE(ScriptEngine::IsInitialized());
}

TEST_CASE("Application updates layers bottom to top and detaches them top to bottom", "[core][application]")
{
	EventLog log;

	{
		Application application(GetSpecification());

		// The overlay is pushed first but always stays above the layers.
		application.PushOverlay(new RecordingLayer("overlay", log));
		application.PushLayer(new RecordingLayer("first", log));
		application.PushLayer(new RecordingLayer("second", log));

		CHECK(log == EventLog{ "overlay:attach", "first:attach", "second:attach" });
		log.clear();

		application.RunFrame();
		CHECK(log == EventLog{ "first:update", "second:update", "overlay:update" });
		log.clear();

		application.RunFrame();
		application.RunFrame();
		CHECK(log.size() == 6);
		CHECK(application.GetFrameCount() == 3);
		log.clear();
	}

	// Destroying the application detaches and deletes the layers.
	CHECK(log == EventLog{
		"overlay:detach", "overlay:destroyed",
		"second:detach", "second:destroyed",
		"first:detach", "first:destroyed"
	});
}

TEST_CASE("Application routes events from the top layer down", "[core][application]")
{
	EventLog log;
	Application application(GetSpecification());

	SECTION("every layer sees an event nobody handles")
	{
		application.PushLayer(new RecordingLayer("bottom", log));
		application.PushLayer(new RecordingLayer("middle", log));
		application.PushOverlay(new RecordingLayer("overlay", log));
		log.clear();

		MouseScrolledEvent event(0.0f, 1.0f);
		application.OnEvent(event);

		CHECK(log == EventLog{ "overlay:MouseScrolled", "middle:MouseScrolled", "bottom:MouseScrolled" });
		CHECK_FALSE(event.Handled);
	}

	SECTION("a handled event stops there")
	{
		application.PushLayer(new RecordingLayer("bottom", log));
		application.PushLayer(new RecordingLayer("middle", log, true));
		application.PushOverlay(new RecordingLayer("overlay", log));
		log.clear();

		KeyPressedEvent event(Key::Space);
		application.OnEvent(event);

		CHECK(log == EventLog{ "overlay:KeyPressed", "middle:KeyPressed" });
		CHECK(event.Handled);

		// Input state follows the devices even when a layer swallowed the event.
		CHECK(Input::IsKeyPressed(Key::Space));
	}

	SECTION("closing the window stops the application once the layers have heard of it")
	{
		application.PushLayer(new RecordingLayer("bottom", log));
		application.PushOverlay(new RecordingLayer("overlay", log));
		log.clear();

		WindowCloseEvent event;
		application.OnEvent(event);

		CHECK(log == EventLog{ "overlay:WindowClose", "bottom:WindowClose" });
		CHECK_FALSE(application.IsRunning());
		CHECK(application.GetExitCode() == 0);
		CHECK(event.Handled);
	}

	SECTION("a layer that handles the request to close the window keeps the application open")
	{
		application.PushLayer(new RecordingLayer("bottom", log));
		application.PushLayer(new RecordingLayer("asking", log, true));
		log.clear();

		WindowCloseEvent event;
		application.OnEvent(event);

		CHECK(log == EventLog{ "asking:WindowClose" });
		CHECK(application.IsRunning());
		CHECK(event.Handled);

		// Whoever kept it open closes it when the time has come.
		application.Close();
		CHECK_FALSE(application.IsRunning());
	}
}

TEST_CASE("Application pops layers and gives them back", "[core][application]")
{
	EventLog log;
	Application application(GetSpecification());

	Layer* layer = new RecordingLayer("layer", log);
	Layer* overlay = new RecordingLayer("overlay", log);
	application.PushLayer(layer);
	application.PushOverlay(overlay);
	log.clear();

	application.PopOverlay(overlay);
	application.PopLayer(layer);
	CHECK(log == EventLog{ "overlay:detach", "layer:detach" });
	CHECK(application.GetLayerStack().Size() == 0);

	// Popped layers take no part in frames. They belong to the caller, who may push them again.
	application.RunFrame();
	CHECK(log.size() == 2);
	application.PushLayer(layer);
	application.RunFrame();
	CHECK(log == EventLog{ "overlay:detach", "layer:detach", "layer:attach", "layer:update" });

	// Layers that are not where the call looks for them, or none at all, are mistakes.
	const ScopedErrorCounter errors;
	CHECK_THROWS_AS(application.PopOverlay(layer), AssertionException);
	CHECK_THROWS_AS(application.PopLayer(overlay), AssertionException);
	CHECK_THROWS_AS(application.PushLayer(nullptr), AssertionException);
	CHECK_THROWS_AS(application.PushOverlay(nullptr), AssertionException);
	CHECK(errors.GetErrorCount() == 4);
	CHECK(application.GetLayerStack().Size() == 1);

	delete overlay;
}

TEST_CASE("Application keeps its layers as they are while it goes through them", "[core][application]")
{
	EventLog log;
	Application application(GetSpecification());

	OneShotLayer* changer = new OneShotLayer();
	Layer* other = new RecordingLayer("other", log);
	application.PushLayer(changer);
	application.PushLayer(other);
	log.clear();

	// A change while the layers update or handle an event would change the list that the
	// application goes through.
	const ScopedErrorCounter errors;
	changer->NextUpdate = [&] { application.PopLayer(other); };
	CHECK_THROWS_AS(application.RunFrame(), AssertionException);

	changer->NextEvent = [&] { application.PopLayer(changer); };
	KeyPressedEvent event(Key::A);
	CHECK_THROWS_AS(application.OnEvent(event), AssertionException);

	CHECK(errors.GetErrorCount() == 2);
	CHECK(application.GetLayerStack().Size() == 2);
	// The update stopped below the other layer, the event above it.
	CHECK(log == EventLog{ "other:KeyPressed" });
	log.clear();

	// Once the application is through with them, even by an exception, they can change again.
	application.PopLayer(other);
	application.PushLayer(other);
	CHECK(log == EventLog{ "other:detach", "other:attach" });
	log.clear();

	// Nor does a frame run inside one, from a layer or from the main thread.
	changer->NextUpdate = [&] { application.RunFrame(); };
	CHECK_THROWS_AS(application.RunFrame(), AssertionException);
	application.SubmitToMainThread([&] { application.RunFrame(Timestep(0.0f)); });
	CHECK_THROWS_AS(application.RunFrame(), AssertionException);
	CHECK(errors.GetErrorCount() == 4);
	application.RunFrame();
	CHECK(log == EventLog{ "other:update" });
	log.clear();

	// Layers submit their changes to the main thread, which makes them before the next frame.
	changer->NextUpdate = [&]
	{
		application.SubmitToMainThread([&] { application.PopLayer(other); });
	};
	application.RunFrame();
	CHECK(log == EventLog{ "other:update" });
	application.RunFrame();
	CHECK(log == EventLog{ "other:update", "other:detach" });
	CHECK(application.GetLayerStack().Size() == 1);

	CHECK(errors.GetErrorCount() == 4);
	delete other;
}

TEST_CASE("Application draws at the window size of its specification without a window", "[core][application]")
{
	ApplicationSpecification specification = GetSpecification();
	specification.WindowWidth = 320;
	specification.WindowHeight = 200;

	Application application(specification);
	CHECK(application.GetDrawingSize() == glm::uvec2(320, 200));
}

TEST_CASE("Application tracks input across frames", "[core][application]")
{
	std::vector<std::pair<bool, bool>> states; // (pressed, just pressed) as seen by a layer

	{
		Application application(GetSpecification());
		application.PushLayer(new FunctionLayer([&](Timestep)
		{
			states.emplace_back(Input::IsKeyPressed(Key::Space), Input::IsKeyJustPressed(Key::Space));
		}));

		application.RunFrame();

		KeyPressedEvent pressed(Key::Space);
		application.OnEvent(pressed);
		application.RunFrame();
		application.RunFrame();

		KeyReleasedEvent released(Key::Space);
		application.OnEvent(released);
		application.RunFrame();

		REQUIRE(states.size() == 4);
		CHECK(states[0] == std::pair(false, false));
		CHECK(states[1] == std::pair(true, true));   // the frame after the key went down
		CHECK(states[2] == std::pair(true, false));  // still held
		CHECK(states[3] == std::pair(false, false));

		KeyPressedEvent again(Key::Space);
		application.OnEvent(again);
		CHECK(Input::IsKeyPressed(Key::Space));
	}

	// Input does not leak from one application into the next.
	CHECK_FALSE(Input::IsKeyPressed(Key::Space));
}

TEST_CASE("Application measures or fixes the frame time", "[core][application]")
{
	ApplicationSpecification specification = GetSpecification();
	EventLog log;

	SECTION("a fixed timestep ignores the clock")
	{
		specification.FixedTimestep = 0.02f;
		Application application(specification);
		RecordingLayer* layer = new RecordingLayer("layer", log);
		application.PushLayer(layer);

		application.RunFrame();
		CHECK(layer->LastTimestep == 0.02f);
		CHECK(application.GetFrameTime().GetSeconds() == 0.02f);
		CHECK(application.GetFrameTime().GetMilliseconds() == Approx(20.0f));

		std::this_thread::sleep_for(std::chrono::milliseconds(30));
		application.RunFrame();
		CHECK(layer->LastTimestep == 0.02f);
	}

	SECTION("otherwise it is the time since the previous frame")
	{
		Application application(specification);
		RecordingLayer* layer = new RecordingLayer("layer", log);
		application.PushLayer(layer);

		application.RunFrame();
		CHECK(layer->LastTimestep >= 0.0f);
		CHECK(layer->LastTimestep < Application::MaxFrameTime);

		std::this_thread::sleep_for(std::chrono::milliseconds(50));
		application.RunFrame();
		CHECK(layer->LastTimestep >= 0.045f);
		CHECK(layer->LastTimestep <= Application::MaxFrameTime);
	}

	SECTION("a very long frame is capped")
	{
		Application application(specification);
		RecordingLayer* layer = new RecordingLayer("layer", log);
		application.PushLayer(layer);

		application.RunFrame();
		std::this_thread::sleep_for(std::chrono::milliseconds(300));
		application.RunFrame();
		CHECK(layer->LastTimestep == Application::MaxFrameTime);
	}

	SECTION("frames of a given length ignore the clock and the fixed timestep")
	{
		specification.FixedTimestep = 0.02f;
		Application application(specification);
		RecordingLayer* layer = new RecordingLayer("layer", log);
		application.PushLayer(layer);

		application.RunFrame(Timestep(0.5f));
		CHECK(layer->LastTimestep == 0.5f);
		CHECK(application.GetFrameTime().GetSeconds() == 0.5f);
		application.RunFrame(Timestep(0.0f));
		CHECK(layer->LastTimestep == 0.0f);
		application.RunFrame();
		CHECK(layer->LastTimestep == 0.02f);
		CHECK(application.GetFrameCount() == 3);

		CHECK_THROWS_AS(application.RunFrame(Timestep(-0.01f)), AssertionException);
		CHECK_THROWS_AS(application.RunFrame(Timestep(std::numeric_limits<float>::infinity())), AssertionException);
		CHECK_THROWS_AS(application.RunFrame(Timestep(std::numeric_limits<float>::quiet_NaN())), AssertionException);
		CHECK(application.GetFrameCount() == 3);
	}

	SECTION("the clock goes on from a frame of a given length")
	{
		Application application(specification);
		RecordingLayer* layer = new RecordingLayer("layer", log);
		application.PushLayer(layer);

		application.RunFrame();
		std::this_thread::sleep_for(std::chrono::milliseconds(300));
		application.RunFrame(Timestep(0.01f));
		CHECK(layer->LastTimestep == 0.01f);
		application.RunFrame();
		CHECK(layer->LastTimestep < Application::MaxFrameTime);
	}
}

TEST_CASE("A headless application mixes its sounds frame by frame", "[core][application][audio]")
{
	REQUIRE_FALSE(AudioEngine::IsInitialized());

	// A 64th of a second, which is a whole number of frames of the mix.
	ApplicationSpecification specification = GetSpecification();
	specification.FixedTimestep = 1.0f / 64.0f;

	{
		Application application(specification);
		REQUIRE(AudioEngine::IsInitialized());
		CHECK_FALSE(AudioEngine::HasDevice());
		CHECK(AudioEngine::GetSampleRate() == AudioEngineSpecification().SampleRate);

		std::vector<float> samples;
		for (size_t i = 0; i < 2048; i++)
			samples.push_back((float)(i + 1) / 2048.0f);

		const Scope<Sound> sound = Sound::Create(CreateClip(samples, 1, AudioEngine::GetSampleRate()));
		REQUIRE(sound);
		sound->Play();

		application.RunFrame();
		application.RunFrame();

		// Two frames of the application took the sound on by as many frames of the mix as
		// they lasted. miniaudio puts every frame of a sound out one frame late.
		const size_t mixed = (size_t)(2.0f * specification.FixedTimestep * (float)AudioEngine::GetSampleRate());
		CHECK(mixed == 1500);
		CHECK(MixFrames(2).Left == std::vector<float>{ samples[mixed - 1], samples[mixed] });
	}

	CHECK_FALSE(AudioEngine::IsInitialized());
}

TEST_CASE("Application stops by itself or on request", "[core][application]")
{
	ApplicationSpecification specification = GetSpecification();
	specification.FixedTimestep = 1.0f / 60.0f;
	EventLog log;

	SECTION("after a maximum number of frames")
	{
		specification.MaxFrames = 5;
		Application application(specification);
		RecordingLayer* layer = new RecordingLayer("layer", log);
		application.PushLayer(layer);

		application.Run();

		CHECK_FALSE(application.IsRunning());
		CHECK(application.GetFrameCount() == 5);
		CHECK(layer->UpdateCount == 5);
		CHECK(application.GetExitCode() == 0);

		// Run returns immediately once the application has been closed.
		application.Run();
		CHECK(application.GetFrameCount() == 5);
	}

	SECTION("when a layer closes it")
	{
		Application application(specification);
		int frames = 0;
		application.PushLayer(new FunctionLayer([&](Timestep)
		{
			if (++frames == 3)
				Application::Get().Close(42);
		}));

		application.Run();

		CHECK(frames == 3);
		CHECK(application.GetFrameCount() == 3);
		CHECK(application.GetExitCode() == 42);
		CHECK_FALSE(application.IsRunning());
	}

	SECTION("closing without an exit code reports success")
	{
		Application application(specification);
		application.Close();
		CHECK_FALSE(application.IsRunning());
		CHECK(application.GetExitCode() == 0);
	}
}

TEST_CASE("A minimized application does not update its layers", "[core][application]")
{
	EventLog log;
	Application application(GetSpecification());
	RecordingLayer* layer = new RecordingLayer("layer", log);
	application.PushLayer(layer);
	log.clear();

	WindowResizeEvent minimized(0, 0);
	application.OnEvent(minimized);
	CHECK(application.IsMinimized());
	// Layers are told about the resize so they can adapt.
	CHECK(log == EventLog{ "layer:WindowResize" });

	bool taskRan = false;
	application.SubmitToMainThread([&]() { taskRan = true; });

	application.RunFrame();
	application.RunFrame();
	CHECK(layer->UpdateCount == 0);
	CHECK(application.GetFrameCount() == 2);
	CHECK(application.IsRunning());
	// Queued work is still carried out.
	CHECK(taskRan);

	WindowResizeEvent restored(800, 600);
	application.OnEvent(restored);
	CHECK_FALSE(application.IsMinimized());

	application.RunFrame();
	CHECK(layer->UpdateCount == 1);
}

TEST_CASE("Application runs submitted functions on the main thread", "[core][application]")
{
	EventLog log;
	Application application(GetSpecification());
	application.PushLayer(new RecordingLayer("layer", log));
	log.clear();

	SECTION("at the start of the next frame, in order")
	{
		application.SubmitToMainThread([&]() { log.push_back("task 1"); });
		application.SubmitToMainThread([&]() { log.push_back("task 2"); });
		CHECK(log.empty());

		application.RunFrame();
		CHECK(log == EventLog{ "task 1", "task 2", "layer:update" });

		// Each function runs once.
		log.clear();
		application.RunFrame();
		CHECK(log == EventLog{ "layer:update" });
	}

	SECTION("functions submitted by a function wait for the following frame")
	{
		application.SubmitToMainThread([&]()
		{
			log.push_back("outer");
			application.SubmitToMainThread([&]() { log.push_back("inner"); });
		});

		application.RunFrame();
		CHECK(log == EventLog{ "outer", "layer:update" });

		log.clear();
		application.RunFrame();
		CHECK(log == EventLog{ "inner", "layer:update" });
	}

	SECTION("from other threads")
	{
		const std::thread::id mainThread = std::this_thread::get_id();
		std::atomic<int> executed = 0;
		std::atomic<int> executedOnMainThread = 0;

		const int threadCount = 8;
		const int tasksPerThread = 250;

		std::vector<std::thread> threads;
		for (int i = 0; i < threadCount; i++)
		{
			threads.emplace_back([&]()
			{
				for (int task = 0; task < tasksPerThread; task++)
				{
					application.SubmitToMainThread([&]()
					{
						executed++;
						if (std::this_thread::get_id() == mainThread)
							executedOnMainThread++;
					});
				}
			});
		}

		// Frames run while the threads are still submitting.
		for (int frame = 0; frame < 20; frame++)
			application.RunFrame();

		for (std::thread& thread : threads)
			thread.join();

		application.RunFrame();

		CHECK(executed == threadCount * tasksPerThread);
		CHECK(executedOnMainThread == threadCount * tasksPerThread);
	}
}

TEST_CASE("Application changes the working directory when asked to", "[core][application]")
{
	const ScopedWorkingDirectory restore;
	const std::filesystem::path directory = CreateCleanDirectory("ApplicationTests") / FileSystem::ToPath("w\xC3\xB6rking dir");
	REQUIRE(FileSystem::CreateDirectories(directory));

	ApplicationSpecification specification = GetSpecification();

	SECTION("an existing directory")
	{
		specification.WorkingDirectory = FileSystem::ToString(directory);

		const ScopedErrorCounter errors;
		Application application(specification);
		CHECK(std::filesystem::equivalent(std::filesystem::current_path(), directory));
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("a missing directory is reported and the application carries on")
	{
		specification.WorkingDirectory = FileSystem::ToString(directory / "missing");

		const ScopedErrorCounter errors;
		Application application(specification);
		CHECK(std::filesystem::equivalent(std::filesystem::current_path(), restore.GetOriginal()));
		CHECK(errors.GetErrorCount() == 1);
		CHECK(application.IsRunning());
	}

	SECTION("no directory keeps the current one")
	{
		Application application(specification);
		CHECK(std::filesystem::equivalent(std::filesystem::current_path(), restore.GetOriginal()));
	}
}

TEST_CASE_METHOD(GraphicsFixture, "A headless application renders off-screen every frame", "[core][application][renderer]")
{
	Application& application = GetApplication();
	REQUIRE(Renderer::IsInitialized());
	CHECK_FALSE(application.HasWindow());
	CHECK(application.GetGraphicsContext().IsHeadless());
	CHECK(application.GetDrawingSize() == glm::uvec2(application.GetSpecification().WindowWidth, application.GetSpecification().WindowHeight));

	TestCanvas canvas;
	int frame = 0;

	// A layer that draws one more quad every frame.
	application.PushLayer(new FunctionLayer([&](Timestep)
	{
		if (frame == 0)
			canvas.Clear();

		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawQuad(glm::vec2(-24.0f + 16.0f * (float)frame, 0.0f), { 8.0f, 8.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
		Renderer2D::EndScene();
		frame++;
	}));

	for (int i = 0; i < 4; i++)
		application.RunFrame();

	CHECK(frame == 4);
	CHECK(application.GetFrameCount() == 4);

	const Image image = canvas.Capture("Application-Headless");
	CHECK_PIXEL(image, -24.0f, 0.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, -8.0f, 0.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 8.0f, 0.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 24.0f, 0.0f, 255, 0, 0, 255);
	CHECK_PIXEL(image, 0.0f, 0.0f, 0, 0, 0, 255);
}

TEST_CASE("The renderer lives as long as the application's graphics context", "[core][application][renderer]")
{
	REQUIRE_FALSE(Renderer::IsInitialized());

	{
		GraphicsFixture graphics;
		CHECK(Renderer::IsInitialized());
		CHECK(graphics.GetApplication().HasGraphicsContext());
	}

	CHECK_FALSE(Renderer::IsInitialized());

	// Everything can be brought up again in the same process.
	{
		GraphicsFixture graphics;
		CHECK(Renderer::IsInitialized());

		TestCanvas canvas;
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), { 8.0f, 8.0f }, { 0.0f, 1.0f, 0.0f, 1.0f });
		Renderer2D::DrawString("ok", Font::GetDefault(), MakeTransform({ 0.0f, 16.0f, 0.0f }, { 12.0f, 12.0f }));
		Renderer2D::EndScene();

		CHECK_PIXEL(canvas.Capture("Application-Restarted"), 0.0f, 0.0f, 0, 255, 0, 255);
	}

	CHECK_FALSE(Renderer::IsInitialized());
}

TEST_CASE("A windowed application presents frames through a swap chain", "[core][application][window]")
{
	ApplicationSpecification specification = GetHeadlessSpecification("WindowedApplicationTest");
	specification.Headless = false;
	specification.WindowVisible = false;
	specification.WindowWidth = 320;
	specification.WindowHeight = 200;
	// Do not tie the duration of the test to the refresh rate of the display.
	specification.VSync = false;

	const ScopedErrorCounter errors;

	{
		Application application(specification);

		if (!application.HasWindow())
		{
			if (!PlatformUtils::GetEnvironment("STRATA_REQUIRE_DISPLAY").empty())
				FAIL("No display is available and STRATA_REQUIRE_DISPLAY is set");

			// The application gives up cleanly.
			CHECK_FALSE(application.IsRunning());
			CHECK(application.GetExitCode() == 1);
			SKIP("No display is available");
		}

		if (!application.HasGraphicsContext())
		{
			if (!PlatformUtils::GetEnvironment("STRATA_REQUIRE_GPU").empty())
				FAIL("No Vulkan 1.3 capable graphics device is available and STRATA_REQUIRE_GPU is set");

			CHECK_FALSE(application.IsRunning());
			CHECK(application.GetExitCode() == 1);
			SKIP("No Vulkan 1.3 capable graphics device is available");
		}

		REQUIRE(application.IsRunning());

		Window& window = application.GetWindow();
		GraphicsContext& context = application.GetGraphicsContext();

		CHECK(window.GetTitle() == "WindowedApplicationTest");
		CHECK(window.GetWidth() > 0);
		CHECK(window.GetHeight() > 0);
		CHECK(window.GetNativeWindow() != nullptr);
		CHECK_FALSE(window.IsFullscreen());
		CHECK_FALSE(context.IsHeadless());
		CHECK_FALSE(context.IsVSync());

		// The game image is smaller than the window and has a different shape.
		FramebufferSpecification framebufferSpecification;
		framebufferSpecification.Width = 160;
		framebufferSpecification.Height = 90;
		const Ref<Framebuffer> framebuffer = Framebuffer::Create(framebufferSpecification);
		REQUIRE(framebuffer);

		int frames = 0;
		ScreenFit fit = ScreenFit::Letterbox;
		application.PushLayer(new FunctionLayer([&](Timestep)
		{
			// A back buffer is available while the layers update.
			if (context.GetCurrentFramebuffer() == nullptr)
				FAIL("No back buffer during the frame");

			framebuffer->Clear({ 0.1f, 0.1f, 0.3f, 1.0f });
			Renderer2D::BeginScene(framebuffer, glm::ortho(-8.0f, 8.0f, -4.5f, 4.5f, -1.0f, 1.0f));
			Renderer2D::DrawRotatedQuad({ 0.0f, 0.0f, 0.0f }, { 4.0f, 4.0f }, (float)frames * 0.1f, { 1.0f, 0.5f, 0.0f, 1.0f });
			Renderer2D::DrawString("Strata", Font::GetDefault(), glm::mat4(1.0f));
			Renderer2D::EndScene();

			Renderer::PresentToScreen(framebuffer, fit);
			frames++;
		}));

		for (int i = 0; i < 5; i++)
			application.RunFrame();

		CHECK(frames == 5);
		CHECK(application.GetFrameCount() == 5);
		CHECK(context.GetWidth() == window.GetWidth());
		CHECK(context.GetHeight() == window.GetHeight());
		// Outside of a frame there is no back buffer to draw to.
		CHECK(context.GetCurrentFramebuffer() == nullptr);

		// Stretching instead of letterboxing.
		fit = ScreenFit::Stretch;
		for (int i = 0; i < 3; i++)
			application.RunFrame();

		// Changing the presentation mode recreates the swap chain. Frames go on with vsync asked
		// for, also on Wayland, where the compositor never asks a hidden window for a frame.
		context.SetVSync(true);
		CHECK(context.IsVSync());
		for (int i = 0; i < 3; i++)
			application.RunFrame();
		context.SetVSync(false);
		for (int i = 0; i < 3; i++)
			application.RunFrame();

		// Resizing the window recreates it as well.
		const uint32_t oldWidth = window.GetWidth();
		window.SetSize(480, 270);
		for (int i = 0; i < 5; i++)
			application.RunFrame();

		CHECK(window.GetWidth() != oldWidth);
		CHECK(context.GetWidth() == window.GetWidth());
		CHECK(context.GetHeight() == window.GetHeight());
		CHECK(application.GetDrawingSize() == glm::uvec2(context.GetWidth(), context.GetHeight()));
		CHECK_FALSE(application.IsMinimized());

		// The title can change at any time.
		window.SetTitle("Renamed \xE2\x9C\x93");
		CHECK(window.GetTitle() == "Renamed \xE2\x9C\x93");
		application.RunFrame();

		CHECK(frames == 20);
		CHECK(application.IsRunning());
		CHECK(context.GetValidationErrorCount() == 0);
	}

	CHECK(errors.GetErrorCount() == 0);
	CHECK_FALSE(Application::Exists());
	CHECK_FALSE(Renderer::IsInitialized());
}
