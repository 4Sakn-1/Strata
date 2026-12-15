#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Core/Timestep.h"
#include "Strata/Core/Window.h"
#include "Strata/Physics/PhysicsSettings.h"

#include <filesystem>
#include <string_view>

namespace Strata {

	class Framebuffer;
	class Scene;

	/// Plays a game: one scene at a time, from the scene it starts with to the scenes it
	/// changes to.
	///
	/// A game runs from Start to Stop, and only one runs at a time. It is the game whose
	/// scene scripts change (strata.load_scene) and that they end (strata.quit). Its scenes
	/// run with the physics settings that the active project has when the game starts, those
	/// it changes to included: settings that change meanwhile, as the editor changes them
	/// while it plays a game, wait for the next start. GameLayer plays a game in the window
	/// of the application.
	///
	/// Before it starts or loads a scene, the game has the asset source look for files that
	/// came or went since it last looked, so that scenes and scripts that other programs
	/// wrote meanwhile, such as an agent that makes the game, are found.
	class Game
	{
	public:
		Game() = default;
		/// Stops the game if it runs.
		~Game();

		Game(const Game&) = delete;
		Game& operator=(const Game&) = delete;

		/// Starts the game with the start scene of the active project. Returns false and logs
		/// an error when no project is active, the project names no start scene, or the scene
		/// cannot be loaded or started. Starting a game that runs, or while another game runs,
		/// is a mistake of the caller.
		bool Start();
		/// Starts the game with a scene that is loaded already and does not run, such as a
		/// copy of a scene being edited. Fails like the function above when the scene cannot
		/// start.
		bool Start(const Ref<Scene>& scene);
		/// Stops the scene and the game. Changes of the scene that are asked for while the
		/// scene stops do not happen. Does nothing when the game does not run.
		void Stop();

		/// Whether the game runs: from a Start that succeeded to Stop, whether it has ended or
		/// not.
		bool IsRunning() const { return m_Running; }

		/// Moves the scene on by @p timestep (see Scene::OnUpdateRuntime). Then the scene that
		/// LoadScene asked for takes its place and is moved on by @p timestep as well, so that
		/// every scene is updated before it is drawn; what it asks for meanwhile waits for the
		/// next update. Does nothing once the game has ended, and while it is paused.
		void OnUpdate(Timestep timestep);

		/// Pauses the game, as the editor does: OnUpdate leaves the scene as it is and its
		/// sounds are held where they are (see SceneAudio::SetHeld), also those of the scenes
		/// it changes to, until the game goes on. Starting a game ends a pause.
		void SetPaused(bool paused);
		/// Whether the game is paused (see SetPaused). A paused game still runs.
		bool IsPaused() const { return m_Paused; }
		/// Moves a paused game on by one update of @p timestep, as OnUpdate would, and keeps
		/// it paused. Stepping a game that is not paused is a mistake of the caller.
		void Step(Timestep timestep);

		/// Holds the game where it is, for whoever plays it to move it on only at times of its
		/// own, as the editor does between the calls of the tools of an agent that tests the
		/// game: neither OnUpdate nor Step moves a held game on, and its sounds are held as
		/// those of a paused game are. Unlike a pause, it is no state of the game that its
		/// player sees, and a game can be paused and held at once. Starting a game lets it go.
		void SetHeld(bool held);
		/// Whether the game is held (see SetHeld).
		bool IsHeld() const { return m_Held; }

		/// Draws the scene into @p target as its primary camera sees it. A scene without a
		/// primary camera leaves the target black. Returns false and logs an error when
		/// @p target cannot be drawn into.
		bool Render(const Ref<Framebuffer>& target);

		/// Has the game go on with the scene of a file, named by its asset path, at the end of
		/// the update that runs or else of the next one: the scene that runs stops, and the
		/// new one starts. A later call takes the place of an earlier one. The file is read
		/// now: returns false and logs an error when the scene cannot be loaded, which changes
		/// nothing. Once the game has ended, scenes are still loaded but not changed to.
		bool LoadScene(std::string_view path);

		/// Ends the game: its scene is no longer updated or changed, and whoever plays the
		/// game stops it. @p exitCode is what the process returns when the game is what it
		/// plays. A later call takes the place of an earlier one.
		void Quit(int exitCode = 0);
		/// Whether the game has ended: a script told it to quit, or a scene that it changed to
		/// could not start, which ends it with exit code 1.
		bool HasEnded() const { return m_Ended; }
		/// The exit code of a game that has ended.
		int GetExitCode() const { return m_ExitCode; }

		/// Has the mouse cursor behave as @p mode says over the picture of the game, as scripts
		/// ask with strata.set_cursor_mode. Whoever plays the game gives the mode to a window:
		/// GameLayer to the window of the application, the editor to its own while its window
		/// Game has the focus (see GamePanel::GetCursorMode).
		void SetCursorMode(CursorMode mode) { m_CursorMode = mode; }
		/// How the game would have the cursor behave: CursorMode::Normal when it starts, until
		/// SetCursorMode changes it.
		CursorMode GetCursorMode() const { return m_CursorMode; }
		/// Has the game fill the screen or play in a window, as scripts ask with
		/// strata.set_fullscreen and players with F11 or Alt+Enter. GameLayer gives it to the
		/// window of the application; the editor keeps the game in its window Game.
		void SetFullscreen(bool fullscreen) { m_Fullscreen = fullscreen; }
		/// Whether the game would fill the screen: when it starts, as the setting Fullscreen of
		/// the active project says, or not without a project, until SetFullscreen changes it.
		bool IsFullscreen() const { return m_Fullscreen; }

		/// The scene that is played. Null when the game does not run.
		const Ref<Scene>& GetScene() const { return m_Scene; }

		/// The directory of the user's own files that belongs to the game named @p gameName,
		/// for its log for example: "<FileSystem::GetUserDataDirectory()>/<name>". Empty when
		/// the user has no such directory or the name cannot be that of a directory (see
		/// Project::IsValidName).
		static std::filesystem::path GetDataDirectory(std::string_view gameName);

		/// What players are told when the game named @p gameName cannot start, as the runtime
		/// tells them in a message box: that it cannot, the errors that were logged after the
		/// first @p loggedBefore messages (see Log::GetMessageCount), up to
		/// MaxReportedStartErrors of them, and where @p logFile is, unless it is empty.
		static std::string GetStartFailureMessage(std::string_view gameName, uint64_t loggedBefore, const std::filesystem::path& logFile);
		/// The most errors that GetStartFailureMessage repeats; it counts the others.
		static constexpr size_t MaxReportedStartErrors = 3;

		/// The game that runs, or null.
		static Game* GetRunning() { return s_Running; }
		/// A number that no other start of a game in this process had, for what lives as
		/// long as one run of a game, such as strata.game_data. 0 before the first start.
		uint64_t GetRunID() const { return m_RunID; }
	private:
		bool Begin(const Ref<Scene>& scene);
		void Update(Timestep timestep);
		void ChangeScene();
		// Holds the sounds of the scene while the game is paused or held.
		void HoldSounds();
		bool AreSoundsHeld() const { return m_Paused || m_Held; }
	private:
		Ref<Scene> m_Scene;
		Ref<Scene> m_NextScene;
		bool m_Running = false;
		bool m_Ended = false;
		bool m_Paused = false;
		bool m_Held = false;
		int m_ExitCode = 0;
		CursorMode m_CursorMode = CursorMode::Normal;
		bool m_Fullscreen = false;
		uint64_t m_RunID = 0;
		// The settings that every scene of the game runs with.
		PhysicsSettings m_Physics;
	private:
		static Game* s_Running;
		static uint64_t s_RunCount;
	};

}
