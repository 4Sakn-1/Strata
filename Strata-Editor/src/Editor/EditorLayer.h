#pragma once

#include "Editor/Automation/AgentEndpoint.h"
#include "Editor/ConsolePanel.h"
#include "Editor/ContentBrowserPanel.h"
#include "Editor/EditorScene.h"
#include "Editor/FileBrowser.h"
#include "Editor/GamePanel.h"
#include "Editor/ImportSettingsPanel.h"
#include "Editor/ProjectSettingsPanel.h"
#include "Editor/PlayingScenePanel.h"
#include "Editor/PropertiesPanel.h"
#include "Editor/RecentProjects.h"
#include "Editor/SceneHierarchyPanel.h"
#include "Editor/TerminalPanel.h"
#include "Editor/ViewportPanel.h"

#include <Strata/Core/Base.h>
#include <Strata/Core/Layer.h>
#include <Strata/Core/Timestep.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	class Game;
	class ImGuiLayer;
	class Project;

	/// Configures an EditorLayer.
	struct EditorSpecification
	{
		/// The project file of the project that the editor opens when it is attached. Empty
		/// starts without a project.
		std::filesystem::path ProjectFile = {};
		/// The file in which the editor keeps the projects it opened last (see
		/// RecentProjects). Empty keeps them only while the editor lives.
		std::filesystem::path RecentProjectsFile = {};
		/// The program, with its arguments, that the window Terminal runs. Empty runs the shell
		/// of the user.
		std::vector<std::string> TerminalCommand = {};
		/// The directory into which StartClaudeCode writes the configuration through which
		/// Claude Code reaches the editor, which only the user can read where the system has
		/// permissions of files. Empty: the editor cannot start Claude Code, as one that keeps
		/// no files for the user cannot.
		std::filesystem::path AgentDirectory = {};
		/// The program that Claude Code starts to reach the editor, with the option --connect
		/// (see AgentBridge): StrataEditor. Empty names the executable of the process.
		std::filesystem::path BridgeExecutable = {};
		/// Claude Code, found on the PATH, and arguments that go before those that
		/// StartClaudeCode adds; tests name another program.
		std::vector<std::string> ClaudeCodeCommand = { "claude" };
	};

	/// The editor that games are made with: a layer that draws its user interface through an
	/// ImGuiLayer. It edits one scene of one project at a time, in a window that holds the
	/// hierarchy of the scene, the properties of the selected entity and a view of the scene.
	///
	/// The functions below act at once and drop what the scene has not saved, as tools that
	/// drive the editor want. Its menus and shortcuts ask the user first. A request to close
	/// the window also asks while the scene has unsaved changes, and keeps the application
	/// open until the user has decided.
	class EditorLayer : public Layer
	{
	public:
		/// What the window of the editor is called.
		static constexpr std::string_view Title = "Strata Editor";

		/// An editor that draws through @p imguiLayer, which has to be an overlay of the same
		/// application for as long as the editor is attached.
		explicit EditorLayer(ImGuiLayer& imguiLayer, const EditorSpecification& specification = EditorSpecification());

		void OnAttach() override;
		void OnDetach() override;
		void OnUpdate(Timestep timestep) override;
		void OnImGuiRender() override;
		void OnEvent(Event& event) override;

		/// Creates a project named @p name in @p directory (see Project::Create) and opens it,
		/// with a first scene that it saves as "Scenes/Main.stscene" and starts the game with.
		/// Returns false when the project cannot be created, also after an error when the
		/// directory holds files already (see CanHoldNewProject); what was open stays open then.
		bool NewProject(const std::filesystem::path& directory, const std::string& name);
		/// Whether a new project can go into @p directory: one that is not there yet, or an
		/// empty one. The files of a project would replace what a directory holds already.
		static bool CanHoldNewProject(const std::filesystem::path& directory);
		/// Opens the project of a project file, and the scene its game starts with, or a new
		/// scene when it names none or that scene cannot be opened. Returns false when the
		/// project cannot be loaded; what was open stays open then.
		bool OpenProject(const std::filesystem::path& projectFile);
		/// Closes the project and its scene.
		void CloseProject();
		/// The project that is open, or null.
		const Ref<Project>& GetProject() const { return m_Project; }
		/// The projects that the editor opened last: those that NewProject and OpenProject
		/// open go to the top of the list. The menu File and the welcome window offer them,
		/// and take a project that cannot be opened from there off the list.
		RecentProjects& GetRecentProjects() { return m_RecentProjects; }

		/// Starts a new scene of the open project. Calling it while no project is open is a
		/// mistake of the caller, as for the scene functions below.
		void NewScene();
		/// Opens the scene file at an asset path of the project. Returns false when it cannot
		/// be opened; the scene that was open stays open then.
		bool OpenScene(std::string_view path);
		/// Saves the scene into its file, or into the file at an asset path (see
		/// EditorScene::SaveAs). Returns false when it cannot be saved.
		bool SaveScene();
		/// Saves the scene into the file at the asset path @p path, which becomes its file.
		bool SaveSceneAs(std::string_view path);
		/// Makes the scene, as it is saved, the one the game starts with, and saves the
		/// project. Returns false, after logging an error, when the scene has no file yet or
		/// the project cannot be saved; the game starts with the scene it started with then.
		bool SetStartScene();
		/// Gives the project the settings @p settings and saves it, as the window Project
		/// Settings does. The asset directory stays the one the project was opened with, and
		/// the start scene is normalized (see AssetPath::Normalize). Returns false, after
		/// logging an error, when the settings give the game a new name that cannot be that
		/// of a file (see Project::IsValidName), as the files of the game are named after it;
		/// when they are outside what reading a project file takes: a start scene that is no
		/// asset path, a gravity that is not finite, or a size of the window or counts of the
		/// physics outside the limits of Project and PhysicsSettings; and when the project
		/// cannot be saved. The project keeps the settings it had then. Textures that are
		/// loaded again take on a new default filter; the rest takes effect when the game
		/// starts next.
		bool SetProjectSettings(const ProjectSpecification& settings);
		/// Exports the game of the project, as it is saved, into @p outputDirectory (see
		/// GameExporter::Export), with the runtime that the build puts next to the editor.
		/// Unsaved changes of the scene are not part of it. Returns false when the game
		/// cannot be exported, which GameExporter says why.
		bool ExportGame(const std::filesystem::path& outputDirectory);
		/// Has the scripts of the project read again when they are used next (see
		/// ScriptEngine::ReloadScripts), or once the game stops while one plays. Returns false
		/// when scripting is off or scenes other than that of the game run.
		bool ReloadScripts();
		/// Opens the scene file at an asset path of the project, once the user has said what
		/// becomes of the unsaved changes of the scene, if it has any.
		void RequestOpenScene(std::string_view path);

		/// Create, rename, move and delete folders and files of the assets of the project, as
		/// ProjectFiles does, with the same results. The scene and the scene the game starts
		/// with follow their files: a scene whose file is deleted, also by a deletion that
		/// fails halfway, or that is no longer named like a scene file, has none and holds
		/// unsaved changes then. The references of components to a folder or file that is
		/// renamed or moved follow it as well (see AssetReferences): those of the scene, of its
		/// history and of the scene and prefab files of the project, of which those that refer
		/// to it are written again, but not those of the game that plays. A file that cannot
		/// be read or written again says why; when it is the file of the scene and the scene
		/// referred to what moved, the scene holds unsaved changes. References to what is
		/// deleted stay as they are, and so do the values of the fields of scripts and their
		/// Python code. Scripts are read again after renames, moves and deletions.
		std::string CreateFolder(std::string_view parent, std::string_view name);
		/// Gives the folder or file at @p path the name @p name (see ProjectFiles::Rename).
		/// Returns its new asset path, or an empty string when it cannot be renamed.
		std::string RenameAsset(std::string_view path, std::string_view name);
		/// Moves the folder or file at @p path into the folder @p folder (see
		/// ProjectFiles::Move). Returns its new asset path, or an empty string when it cannot be
		/// moved.
		std::string MoveAsset(std::string_view path, std::string_view folder);
		/// Deletes the folder or file at @p path for good: it is no step of the history and
		/// cannot be undone (see ProjectFiles::Remove). Returns false when it cannot be deleted.
		bool DeleteAsset(std::string_view path);
		/// Copies files and directories of the computer into the folder @p folder of the assets
		/// (see ProjectFiles::Import). Returns the asset paths of the copies that were made;
		/// those that could not be made are left out, after an error each. Files dropped on
		/// the window of the editor are imported into the folder that the content browser
		/// shows.
		std::vector<std::string> ImportFiles(const std::vector<std::filesystem::path>& sources, std::string_view folder);
		/// Writes @p contents into the file at the asset path @p path, in place of what it held,
		/// as tools that make assets do (see ProjectFiles::Write), with the same result. The
		/// scripts are read again when they are used next, and the scene is opened again when
		/// the file is that of the scene, which drops its unsaved changes; when the file holds
		/// no scene then, the scene has no file and holds unsaved changes.
		std::string WriteAssetFile(std::string_view path, std::span<const uint8_t> contents);

		/// How long StepGame moves a paused game on by default: a frame of 60 a second.
		static constexpr float GameStepTime = 1.0f / 60.0f;

		/// Plays the scene as the game would, in the window Game (see GamePanel): a copy of the
		/// scene as it is, unsaved changes included, is started as a Game, and every update of
		/// the editor moves it on. The scene that is edited is not touched by the game, and can
		/// be changed while it plays. A game that plays already stops first. The game hears
		/// nothing of the keys, buttons, moves and text of the frames before it started; what
		/// is held down stays held. The game stops when it ends (strata.quit), when the scene
		/// or the project of the editor changes, and with StopGame. Returns false when the
		/// scene cannot start, which says why.
		bool PlayGame();
		/// Stops the game. Does nothing while none plays.
		void StopGame();
		/// Stops the game once the frame of the user interface is over, for what draws it.
		void RequestStopGame();
		/// The game that plays, or null.
		Game* GetGame() { return m_Game.get(); }
		/// The exit code of the last game that ended by itself (strata.quit), until the next
		/// game plays. No value when the last game was stopped, and before a game has played.
		std::optional<int> GetGameExitCode() const { return m_GameExitCode; }
		/// Pauses the game or has it go on (see Game::SetPaused). Calling it while no game
		/// plays is a mistake of the caller.
		void SetGamePaused(bool paused);
		/// Moves a paused game on by one update of @p timestep (see Game::Step), which hears the
		/// input that the window Game gives a paused game (GamePanel::UpdateInput). A game that
		/// ends then stops with the next update of the editor. Calling it while no game plays,
		/// or while it is not paused, is a mistake of the caller.
		void StepGame(Timestep timestep = Timestep(GameStepTime));
		/// Has the game that plays move on only in the frames that the tools of an agent run,
		/// between BeginToolCall and EndToolCall, and be held (Game::SetHeld) in the frames
		/// between their calls, which the window Game still draws. An agent tests a game so
		/// in an editor whose frames run by themselves as time passes, where it would move on
		/// while the agent looks at it. The game waits so until it stops, or until this is
		/// called with false. Calling it while no game plays is a mistake of the caller.
		void SetGameWaitsForTools(bool waits);
		/// Whether the game that plays waits for the tools of an agent (see
		/// SetGameWaitsForTools). False while no game plays.
		bool DoesGameWaitForTools() const { return m_Game && m_GameWaitsForTools; }
		/// Marks the start of the call of a tool of an agent, in whose frames a game that waits
		/// for tools moves on. Calls do not run inside one another: beginning one before the
		/// last one ended is a mistake of the caller.
		void BeginToolCall();
		/// Marks the end of the call of a tool, which BeginToolCall began.
		void EndToolCall();

		/// The scene that is edited. Null while no project is open.
		EditorScene* GetScene() { return m_Scene.get(); }
		/// Whether the scene has changes that its file does not have.
		bool HasUnsavedChanges() const { return m_Scene && m_Scene->HasUnsavedChanges(); }
		/// Whether the editor asks the user what becomes of the unsaved changes of the scene,
		/// before something that would drop them.
		bool IsAskingToDropChanges() const { return m_PendingAction != nullptr; }

		/// Closes the application with @p exitCode (see Application::Close), once the user has
		/// said what becomes of the unsaved changes of the scene, if it has any.
		void RequestClose(int exitCode = 0);

		/// Takes the connections of agents and handles their messages (see AgentEndpoint).
		/// Called between the frames of the application, never during one.
		void ServeAgents() { m_Agents.Serve(); }
		/// The title of the window that Claude Code runs in.
		static constexpr const char* ClaudeCodeTitle = "Claude Code";
		/// Whether StartClaudeCode can work: whether the specification names an AgentDirectory,
		/// Claude Code does not run in its window, and no other agent is connected.
		bool CanStartClaudeCode() const;
		/// Starts Claude Code to work with the editor as the user does, in the window Claude
		/// Code, a tab next to the terminal that it shows: opens the AgentEndpoint, writes the
		/// configuration of Claude Code that names it into the AgentDirectory of the
		/// specification, and runs the ClaudeCodeCommand of the specification with it, in the
		/// directory of the project. With @p continueConversation, Claude Code goes on with the
		/// last conversation that it had in that directory, as after an editor that crashed.
		/// The file is deleted when the editor is detached, and those of editors that no longer
		/// run when one is attached or starts Claude Code. Returns false and logs an error when
		/// the editor cannot start Claude Code (see CanStartClaudeCode), the endpoint cannot
		/// open, the file cannot be written or the program cannot start.
		bool StartClaudeCode(bool continueConversation = false);
		/// Where agents reach the editor.
		AgentEndpoint& GetAgentEndpoint() { return m_Agents; }
		/// The configuration of Claude Code that StartClaudeCode wrote, or empty.
		const std::filesystem::path& GetAgentConfigurationFile() const { return m_AgentConfigurationFile; }

		/// The user interface that the editor draws through.
		ImGuiLayer& GetImGuiLayer() { return m_ImGuiLayer; }
		/// The view of the scene, with its camera and the handles of the selected entity.
		ViewportPanel& GetViewport() { return m_Viewport; }
		/// The window that lists the files of the project.
		ContentBrowserPanel& GetContentBrowser() { return m_ContentBrowser; }
		/// The window that shows the log.
		ConsolePanel& GetConsole() { return m_Console; }
		/// The window Terminal, a tab behind the console.
		TerminalPanel& GetTerminal() { return m_Terminal; }
		/// The window Claude Code, which shows once StartClaudeCode has started it.
		TerminalPanel& GetClaudeCode() { return m_ClaudeCode; }
		/// The window Game, which shows the game while one plays and gives it its input.
		GamePanel& GetGamePanel() { return m_GamePanel; }
		/// The window that shows the scene of the game that plays, and whether the user has it
		/// open (it shows only while a game plays).
		PlayingScenePanel& GetPlayingScenePanel() { return m_PlayingScene; }
		bool IsPlayingSceneShown() const { return m_ShowPlayingScene; }
		void ShowPlayingScene(bool show) { m_ShowPlayingScene = show; }
		/// The title the editor gives its window: the scene, whether it has unsaved changes,
		/// and the project.
		const std::string& GetWindowTitle() const { return m_WindowTitle; }
	private:
		enum class Dialog
		{
			None = 0,
			NewProject,
			OpenProject,
			OpenScene,
			SaveSceneAs,
			ExportGame,
			UnsavedChanges
		};

		static const char* GetDialogTitle(Dialog dialog);

		// Makes @p project the open one, without a scene yet.
		void SetProject(const Ref<Project>& project);
		// Opens a project of the list of recent projects once the user has said what becomes
		// of the unsaved changes of the scene, and takes it off the list when it cannot be
		// opened.
		void RequestOpenRecentProject(const std::filesystem::path& projectFile);
		// Makes @p scene, which may be null, the one that is edited. A drag of the handles of
		// the view lets go of the scene that it began in first. The dialogs about what was open
		// close, and what waited for them does not happen.
		void SetScene(Scope<EditorScene> scene);
		// Has the scene and the scene the game starts with follow the folder or file that
		// was at @p from and is now at @p to, or gone when @p to is empty, and the references
		// of components when it is not gone.
		void FollowAsset(const std::string& from, const std::string& to);
		// Has the components of the scene, of its history and of the scene and prefab files of
		// the project refer to the folder or file at @p to where they refer to the one at @p from.
		void FollowAssetReferences(const std::string& from, const std::string& to);
		// Does @p action once the scene has no unsaved changes: right away when it has none,
		// otherwise when the user has saved them or dropped them.
		void ConfirmDiscard(std::function<void()> action);
		// Saves the scene into its file, or asks for one first, and then does @p action.
		void SaveThen(std::function<void()> action);
		// Opens @p dialog in the next frame, about the scene and the project that are open now.
		void RequestDialog(Dialog dialog);
		// Closes the dialog that is drawn when the scene was replaced since it was asked for,
		// as it is when another project opens: tools change what is open while dialogs ask the
		// user about it. Returns true when it closed the dialog.
		bool CloseOutdatedDialog();
		void UpdateWindowTitle();
		void DrawClaudeCodeItems();
		void RemoveStaleAgentConfigurations();

		// Plays the scene, or stops the game that plays, once the frame is over.
		void TogglePlay();
		void DrawMenuBar();
		void HandleShortcuts();
		void DrawDockSpace();
		void DrawWelcome();
		void DrawNewProjectDialog();
		void DrawOpenProjectDialog();
		void DrawOpenSceneDialog();
		void DrawSaveSceneAsDialog();
		void DrawExportGameDialog();
		void DrawUnsavedChangesDialog();
		// The scene files of the project, for the dialogs that list them.
		void ListSceneFiles();
	private:
		ImGuiLayer& m_ImGuiLayer;
		EditorSpecification m_Specification;
		Ref<Project> m_Project;
		Scope<EditorScene> m_Scene;

		SceneHierarchyPanel m_Hierarchy;
		PropertiesPanel m_Properties;
		PlayingScenePanel m_PlayingScene;
		ViewportPanel m_Viewport;
		ContentBrowserPanel m_ContentBrowser;
		ImportSettingsPanel m_ImportSettings;
		ConsolePanel m_Console;
		TerminalPanel m_Terminal;
		TerminalPanel m_ClaudeCode;
		AgentEndpoint m_Agents;
		std::filesystem::path m_AgentConfigurationFile;
		ProjectSettingsPanel m_ProjectSettings;
		RecentProjects m_RecentProjects;
		GamePanel m_GamePanel;
		Scope<Game> m_Game;
		std::optional<int> m_GameExitCode;
		bool m_GameWaitsForTools = false;
		// Whether the call of a tool runs (see BeginToolCall).
		bool m_InToolCall = false;
		// Whether the scripts are read again once the game stops.
		bool m_ReloadScriptsAfterGame = false;
		bool m_ShowHierarchy = true;
		bool m_ShowContentBrowser = true;
		bool m_ShowImportSettings = true;
		bool m_ShowConsole = true;
		bool m_ShowTerminal = true;
		bool m_ShowClaudeCode = false;
		bool m_ShowProperties = true;
		bool m_ShowPlayingScene = false;
		bool m_ShowViewport = true;
		bool m_ShowProjectSettings = false;
		bool m_ResetLayout = false;

		// A dialog to open in the next frame, from outside of every window and menu, where
		// the dialogs are drawn.
		Dialog m_RequestedDialog = Dialog::None;
		// How often the scene that is edited was replaced (see SetScene), and how often when
		// the dialog that is open was asked for.
		uint64_t m_SceneChanges = 0;
		uint64_t m_DialogSceneChanges = 0;
		// What waits for the user to say what becomes of the unsaved changes of the scene.
		std::function<void()> m_PendingAction;
		// What follows once the dialog Save Scene As has saved the scene.
		std::function<void()> m_AfterSaveAs;
		// What the user asked for in a frame, done once its user interface is drawn.
		std::vector<std::function<void()>> m_Actions;

		std::string m_NewProjectName;
		FileBrowser m_NewProjectBrowser;
		FileBrowser m_ProjectBrowser;
		FileBrowser m_ExportBrowser;
		std::vector<std::string> m_SceneFiles;
		std::string m_SceneFilter;
		std::string m_SelectedScene;
		std::string m_SaveScenePath;
		bool m_SaveFailed = false;

		std::string m_WindowTitle;
	};

}
