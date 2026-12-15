#include "Editor/EditorLayer.h"

#include "Editor/ProjectFiles.h"
#include "Editor/Shortcuts.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetPath.h>
#include <Strata/Asset/AssetSource.h>
#include <Strata/Core/Application.h>
#include <Strata/Core/Assert.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Input.h>
#include <Strata/Core/Log.h>
#include <Strata/Events/ApplicationEvent.h>
#include <Strata/Game/Game.h>
#include <Strata/Game/GameExporter.h>
#include <Strata/ImGui/ImGuiLayer.h>
#include <Strata/Project/Project.h>
#include <Strata/Scene/Prefab.h>
#include <Strata/Scene/SceneSerializer.h>
#include <Strata/Scripting/ScriptEngine.h>
#include <Strata/Utils/Json.h>
#include <Strata/Utils/PlatformUtils.h>

#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <system_error>
#include <utility>

namespace Strata {

	namespace {

		// The scene that a new project starts with, and its game.
		constexpr std::string_view c_FirstScenePath = "Scenes/Main.stscene";

		// What the dock space of the editor is called, in the settings of ImGui among others.
		constexpr const char* c_DockSpaceName = "Strata Editor";

		// Sizes in multiples of the size of the font.
		constexpr float c_DialogWidth = 34.0f;
		constexpr float c_ListHeight = 14.0f;
		constexpr float c_WelcomeWidth = 22.0f;

		// Dialogs are as tall as what they show, which changes as the user fills them in.
		constexpr ImGuiWindowFlags c_DialogFlags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize;

		// Puts the next window in the middle of the editor when it appears, @p width times the
		// size of the font wide, which is where the text of a dialog wraps.
		void CenterNextWindow(float width)
		{
			ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetWorkCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
			const float pixels = ImGui::GetFontSize() * width;
			ImGui::SetNextWindowSizeConstraints(ImVec2(pixels, 0.0f), ImVec2(pixels, FLT_MAX));
		}

		// Whether @p text contains @p filter, without regard to the case of ASCII letters.
		bool ContainsIgnoringCase(std::string_view text, std::string_view filter)
		{
			return std::search(text.begin(), text.end(), filter.begin(), filter.end(), [](char a, char b)
			{
				return std::tolower((unsigned char)a) == std::tolower((unsigned char)b);
			}) != text.end();
		}

		bool IsWithin(uint32_t value, uint32_t min, uint32_t max)
		{
			return value >= min && value <= max;
		}

		// Whether a project whose settings are @p current can take @p settings. Logs an error
		// that says why when it cannot.
		bool CanTakeSettings(const ProjectSpecification& settings, const ProjectSpecification& current)
		{
			// The files of a game are named after it. A project file may hold a name that
			// cannot be theirs, which the export refuses, but the editor gives none.
			if (settings.Name != current.Name && !Project::IsValidName(settings.Name))
			{
				ST_ERROR("'{0}' cannot be the name of a game: the files of the game are named after it", settings.Name);
				return false;
			}

			// The other settings are limited as reading a project file limits them.
			if (!settings.StartScene.empty() && AssetPath::Normalize(settings.StartScene).empty())
			{
				ST_ERROR("The game cannot start with the scene '{0}': that is not an asset path", settings.StartScene);
				return false;
			}
			if (!IsWithin(settings.WindowWidth, Project::MinWindowSize, Project::MaxWindowSize) || !IsWithin(settings.WindowHeight, Project::MinWindowSize, Project::MaxWindowSize))
			{
				ST_ERROR("The window of a game cannot be {0} by {1} pixels large: its sides are {2} to {3} pixels long", settings.WindowWidth, settings.WindowHeight, Project::MinWindowSize, Project::MaxWindowSize);
				return false;
			}

			const PhysicsSettings& physics = settings.Physics;
			if (!std::isfinite(physics.Gravity.x) || !std::isfinite(physics.Gravity.y))
			{
				ST_ERROR("The gravity of a game has to be finite");
				return false;
			}
			if (!IsWithin(physics.StepsPerSecond, 1, PhysicsSettings::StepsPerSecondLimit) || !IsWithin(physics.SubSteps, 1, PhysicsSettings::SubStepsLimit) || !IsWithin(physics.MaxStepsPerFrame, 1, PhysicsSettings::StepsPerFrameLimit))
			{
				ST_ERROR("The physics of a game takes 1 to {0} steps a second in 1 to {1} sub-steps, and 1 to {2} steps a frame", PhysicsSettings::StepsPerSecondLimit, PhysicsSettings::SubStepsLimit, PhysicsSettings::StepsPerFrameLimit);
				return false;
			}
			return true;
		}

		// The buttons at the end of a dialog: the one that does what the dialog is for, which
		// @p enabled says whether it can, and Cancel. Returns which of them was pressed.
		enum class DialogButton
		{
			None = 0,
			Accept,
			Cancel
		};

		DialogButton DrawDialogButtons(const char* accept, bool enabled)
		{
			DialogButton pressed = DialogButton::None;
			ImGui::Separator();
			ImGui::BeginDisabled(!enabled);
			if (ImGui::Button(accept))
				pressed = DialogButton::Accept;
			ImGui::EndDisabled();
			ImGui::SameLine();
			if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
				pressed = DialogButton::Cancel;
			return pressed;
		}

	}

	EditorLayer::EditorLayer(ImGuiLayer& imguiLayer, const EditorSpecification& specification)
		: Layer("Editor"), m_ImGuiLayer(imguiLayer), m_Specification(specification),
		m_Terminal(TerminalPanelSpecification{ TerminalPanel::Title, specification.TerminalCommand, {} }),
		m_ClaudeCode(TerminalPanelSpecification{ ClaudeCodeTitle, specification.ClaudeCodeCommand, {} }), m_Agents(*this),
		m_RecentProjects(specification.RecentProjectsFile),
		m_NewProjectBrowser(FileBrowser::Mode::Directory), m_ProjectBrowser(FileBrowser::Mode::File, { std::string(Project::FileExtension) }),
		m_ExportBrowser(FileBrowser::Mode::Directory),
		m_WindowTitle(Title)
	{
		// Claude Code starts from the terminals, and works with the editor as the user does.
		m_Terminal.SetMenuItems([this] { DrawClaudeCodeItems(); });
		m_ClaudeCode.SetMenuItems([this] { DrawClaudeCodeItems(); });
	}

	void EditorLayer::OnAttach()
	{
		RemoveStaleAgentConfigurations();
		if (!m_Specification.ProjectFile.empty())
			OpenProject(m_Specification.ProjectFile);
	}

	void EditorLayer::DrawClaudeCodeItems()
	{
		const bool enabled = CanStartClaudeCode();
		if (ImGui::MenuItem("Start Claude Code", nullptr, false, enabled))
			StartClaudeCode();
		if (ImGui::MenuItem("Continue Claude Code", nullptr, false, enabled))
			StartClaudeCode(true);
	}

	void EditorLayer::RemoveStaleAgentConfigurations()
	{
		// The configurations are named after the editor that wrote them and its port. Those of
		// editors that crashed stay behind, with tokens that let nobody in any more.
		const std::filesystem::path& directory = m_Specification.AgentDirectory;
		if (directory.empty() || !FileSystem::IsDirectory(directory))
			return;

		for (const std::filesystem::path& file : FileSystem::ListFiles(directory, false))
		{
			const std::string name = FileSystem::ToString(file);
			unsigned int process = 0;
			unsigned int port = 0;
			if (std::sscanf(name.c_str(), "Mcp-%u-%u", &process, &port) != 2 || name != "Mcp-" + std::to_string(process) + "-" + std::to_string(port) + ".json")
				continue;
			if (process == PlatformUtils::GetProcessID() || PlatformUtils::IsProcessRunning(process))
				continue;

			std::error_code error;
			FileSystem::RemoveEntry(directory / file, error);
			if (error)
				ST_WARN("Could not delete the configuration of Claude Code '{0}' of an editor that no longer runs: {1}", FileSystem::ToString(directory / file), error.message());
		}
	}

	bool EditorLayer::CanStartClaudeCode() const
	{
		return !m_Specification.AgentDirectory.empty() && !m_ClaudeCode.IsRunning() && !m_Agents.IsConnected();
	}

	void EditorLayer::OnDetach()
	{
		if (m_Project)
			CloseProject();
		m_GamePanel.Release();

		// The token of the configuration lets nobody in any more.
		if (!m_AgentConfigurationFile.empty())
		{
			std::error_code error;
			FileSystem::RemoveEntry(m_AgentConfigurationFile, error);
			if (error)
				ST_WARN("Could not delete the configuration of Claude Code '{0}': {1}", FileSystem::ToString(m_AgentConfigurationFile), error.message());
			m_AgentConfigurationFile.clear();
		}
	}

	bool EditorLayer::StartClaudeCode(bool continueConversation)
	{
		if (m_Specification.AgentDirectory.empty())
		{
			ST_ERROR("This editor cannot start Claude Code: it keeps no files for the user, as headless editors and those that serve an agent of their own do not");
			return false;
		}
		if (m_ClaudeCode.IsRunning())
		{
			ST_ERROR("Claude Code runs in its window already");
			return false;
		}
		if (m_Agents.IsConnected())
		{
			ST_ERROR("Another agent is connected to the editor already");
			return false;
		}

		if (!m_Agents.Open())
			return false;

		// Other users of the computer cannot read the token where the system has permissions
		// of files: the directory is the user's alone. On Windows, the data directory of the
		// user is already.
		const std::filesystem::path& directory = m_Specification.AgentDirectory;
		if (!FileSystem::CreateDirectories(directory))
			return false;
#ifndef ST_PLATFORM_WINDOWS
		std::error_code permissionError;
		std::filesystem::permissions(directory, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace, permissionError);
		if (permissionError)
		{
			ST_ERROR("Could not keep '{0}' from other users: {1}", FileSystem::ToString(directory), permissionError.message());
			return false;
		}
#endif

		const std::filesystem::path bridge = m_Specification.BridgeExecutable.empty() ? FileSystem::GetExecutablePath() : m_Specification.BridgeExecutable;
		Json server;
		server["type"] = "stdio";
		server["command"] = FileSystem::ToString(bridge);
		server["args"] = Json::array({ "--connect", std::to_string(m_Agents.GetPort()) });
		server["env"][AgentEndpoint::TokenVariable] = m_Agents.GetToken();
		Json configuration;
		configuration["mcpServers"]["strata"] = server;

		RemoveStaleAgentConfigurations();
		const std::string name = "Mcp-" + std::to_string(PlatformUtils::GetProcessID()) + "-" + std::to_string(m_Agents.GetPort()) + ".json";
		const std::filesystem::path file = directory / FileSystem::ToPath(name);
		if (!FileSystem::WriteFileText(file, configuration.dump(1, '\t') + "\n"))
			return false;
		m_AgentConfigurationFile = file;

		// Claude Code runs as a program of its own, which takes its arguments as they are:
		// no shell reads them.
		std::vector<std::string> command = m_Specification.ClaudeCodeCommand;
		command.push_back("--mcp-config");
		command.push_back(FileSystem::ToString(file));
		if (continueConversation)
			command.push_back("--continue");
		m_ClaudeCode.SetCommand(std::move(command));
		m_ShowClaudeCode = true;
		m_ClaudeCode.Focus();
		return m_ClaudeCode.Start();
	}

	void EditorLayer::OnUpdate(Timestep timestep)
	{
		if (m_Game)
		{
			m_GamePanel.UpdateInput(*m_Game);
			m_Game->OnUpdate(timestep);
			if (m_Game->HasEnded())
			{
				const int exitCode = m_Game->GetExitCode();
				ST_INFO("The game quit with exit code {0}", exitCode);
				StopGame();
				m_GameExitCode = exitCode;
			}
			else
			{
				m_GamePanel.OnUpdate(*m_Game);
			}
		}

		if (m_Scene)
			m_Viewport.OnUpdate(*m_Scene);
		m_Terminal.OnUpdate();
		m_ClaudeCode.OnUpdate();

		UpdateWindowTitle();
	}

	void EditorLayer::OnImGuiRender()
	{
		DrawMenuBar();
		HandleShortcuts();
		DrawDockSpace();

		if (m_Scene)
		{
			m_Hierarchy.OnImGuiRender(*m_Scene, m_ShowHierarchy);
			m_Properties.OnImGuiRender(*m_Scene, m_ShowProperties);
			m_Viewport.OnImGuiRender(*m_Scene, m_ImGuiLayer, m_ShowViewport);
			m_ContentBrowser.OnImGuiRender(*this, m_ShowContentBrowser);
			m_ImportSettings.OnImGuiRender(m_ImGuiLayer, m_ContentBrowser.GetSelection(), m_ShowImportSettings);
			m_ProjectSettings.OnImGuiRender(*this, m_ShowProjectSettings);
		}
		else
		{
			DrawWelcome();
		}
		// Also what goes wrong while no project is open is worth reading.
		m_Console.OnImGuiRender(m_ShowConsole);
		// The terminal is a tab behind the console, also where an arrangement of the windows
		// was kept from before the editor had it.
		const ImGuiWindow* console = ImGui::FindWindowByName(ConsolePanel::Title);
		m_Terminal.OnImGuiRender(m_ShowTerminal, console ? console->DockId : 0);
		// Claude Code is a tab next to them once it has started.
		if (m_ClaudeCode.HasStarted())
			m_ClaudeCode.OnImGuiRender(m_ShowClaudeCode, console ? console->DockId : 0);
		// The scene of the game that plays is a tab next to the hierarchy.
		if (m_Game)
		{
			const ImGuiWindow* hierarchy = ImGui::FindWindowByName(SceneHierarchyPanel::Title);
			m_PlayingScene.OnImGuiRender(*m_Game, m_ShowPlayingScene, hierarchy ? hierarchy->DockId : 0);
		}
		// A window takes the focus when it appears, and of those that appear in one frame the
		// last one keeps it. The window of the game comes last: a game that starts before the
		// others were ever drawn, as tools start it once a project is open, has the focus all
		// the same.
		if (m_Scene)
			m_GamePanel.OnImGuiRender(*this, m_ImGuiLayer);

		if (m_RequestedDialog != Dialog::None)
		{
			ImGui::OpenPopup(GetDialogTitle(m_RequestedDialog));
			m_RequestedDialog = Dialog::None;
		}
		DrawNewProjectDialog();
		DrawOpenProjectDialog();
		DrawOpenSceneDialog();
		DrawSaveSceneAsDialog();
		DrawExportGameDialog();
		DrawUnsavedChangesDialog();

		// What the user asked for, now that nothing that it changes is being drawn.
		const std::vector<std::function<void()>> actions = std::move(m_Actions);
		m_Actions.clear();
		for (const std::function<void()>& action : actions)
			action();
	}

	void EditorLayer::OnEvent(Event& event)
	{
		EventDispatcher dispatcher(event);
		dispatcher.Dispatch<WindowCloseEvent>([this](WindowCloseEvent&)
		{
			// Handled, the request keeps the application open until the user has decided.
			if (!HasUnsavedChanges())
				return false;

			RequestClose();
			return true;
		});
		dispatcher.Dispatch<WindowDropEvent>([this](WindowDropEvent& drop)
		{
			if (!m_Project)
				return false;

			ImportFiles(drop.GetPaths(), m_ContentBrowser.GetFolder());
			return true;
		});
	}

	bool EditorLayer::NewProject(const std::filesystem::path& directory, const std::string& name)
	{
		if (!CanHoldNewProject(directory))
		{
			ST_ERROR("'{0}' holds files already: a new project needs a directory of its own", directory);
			return false;
		}

		const Ref<Project> project = Project::Create(directory, name);
		if (!project)
			return false;

		ST_INFO("Created the project '{0}' in '{1}'", name, directory);
		SetProject(project);
		NewScene();
		if (SaveSceneAs(c_FirstScenePath))
			SetStartScene();
		return true;
	}

	bool EditorLayer::CanHoldNewProject(const std::filesystem::path& directory)
	{
		if (!FileSystem::Exists(directory))
			return true;

		std::error_code error;
		return std::filesystem::is_directory(directory, error) && std::filesystem::is_empty(directory, error) && !error;
	}

	bool EditorLayer::OpenProject(const std::filesystem::path& projectFile)
	{
		const Ref<Project> project = Project::Load(projectFile);
		if (!project)
			return false;

		ST_INFO("Opened the project '{0}' from '{1}'", project->GetSpecification().Name, projectFile);
		SetProject(project);
		const std::string startScene = project->GetSpecification().StartScene;
		if (startScene.empty() || !OpenScene(startScene))
			NewScene();
		return true;
	}

	void EditorLayer::CloseProject()
	{
		if (m_Project)
			ST_INFO("Closed the project '{0}'", m_Project->GetSpecification().Name);

		SetScene(nullptr);
		m_Project.reset();
		Project::SetActive(nullptr);
		ReloadScripts();
		m_Properties.ForgetScriptFields();
	}

	void EditorLayer::NewScene()
	{
		ST_VERIFY(m_Project, "EditorLayer::NewScene needs an open project");
		SetScene(CreateScope<EditorScene>());
	}

	bool EditorLayer::OpenScene(std::string_view path)
	{
		ST_VERIFY(m_Project, "EditorLayer::OpenScene needs an open project");
		Scope<EditorScene> scene = EditorScene::Open(path);
		if (!scene)
			return false;

		SetScene(std::move(scene));
		ST_INFO("Opened the scene '{0}'", m_Scene->GetPath());
		return true;
	}

	bool EditorLayer::SaveScene()
	{
		ST_VERIFY(m_Scene, "EditorLayer::SaveScene needs an open project");
		// Writing the file says so in the log.
		return m_Scene->Save();
	}

	bool EditorLayer::SaveSceneAs(std::string_view path)
	{
		ST_VERIFY(m_Scene, "EditorLayer::SaveSceneAs needs an open project");
		return m_Scene->SaveAs(path);
	}

	bool EditorLayer::SetStartScene()
	{
		ST_VERIFY(m_Scene, "EditorLayer::SetStartScene needs an open project");
		if (m_Scene->GetPath().empty())
		{
			ST_ERROR("The scene '{0}' cannot start the game before it is saved", m_Scene->GetName());
			return false;
		}

		// The project keeps the scene it starts with when it cannot be saved with another.
		ProjectSpecification& settings = m_Project->GetSpecification();
		const std::string previous = settings.StartScene;
		settings.StartScene = m_Scene->GetPath();
		if (!m_Project->Save())
		{
			settings.StartScene = previous;
			return false;
		}

		ST_INFO("The game of '{0}' starts with the scene '{1}'", settings.Name, settings.StartScene);
		return true;
	}

	bool EditorLayer::SetProjectSettings(const ProjectSpecification& settings)
	{
		ST_VERIFY(m_Project, "EditorLayer::SetProjectSettings needs an open project");
		ProjectSpecification& current = m_Project->GetSpecification();
		if (!CanTakeSettings(settings, current))
			return false;

		// The project keeps its settings when it cannot be saved with others.
		const ProjectSpecification previous = current;
		current = settings;
		current.AssetDirectory = previous.AssetDirectory;
		current.StartScene = AssetPath::Normalize(settings.StartScene);
		if (!m_Project->Save())
		{
			current = previous;
			return false;
		}

		// Textures that are loaded again take on the new filter.
		if (current.DefaultTextureFilter != previous.DefaultTextureFilter)
			Project::SetActive(m_Project);
		UpdateWindowTitle();
		return true;
	}

	bool EditorLayer::ExportGame(const std::filesystem::path& outputDirectory)
	{
		ST_VERIFY(m_Project, "EditorLayer::ExportGame needs an open project");
		GameExportSpecification specification;
		specification.OutputDirectory = outputDirectory;
		return GameExporter::Export(*m_Project, specification);
	}

	bool EditorLayer::ReloadScripts()
	{
		if (!ScriptEngine::IsInitialized())
			return false;

		// The scripts of the game that plays stay as they are, until it stops.
		if (m_Game)
		{
			m_ReloadScriptsAfterGame = true;
			return true;
		}

		if (!ScriptEngine::ReloadScripts())
			return false;

		m_Properties.ForgetScriptFields();
		return true;
	}

	bool EditorLayer::PlayGame()
	{
		ST_VERIFY(m_Scene, "EditorLayer::PlayGame needs an open project");
		StopGame();
		m_GameExitCode.reset();

		// What happened before belongs to no frame of the game, such as the click on Play or
		// a key that a tool let go for the game before.
		Input::TransitionFrame();

		// Scripts that read the mouse as they are made find it where the game will.
		m_GamePanel.OnGameStart();
		Scope<Game> game = CreateScope<Game>();
		if (!game->Start(Scene::Copy(*m_Scene->GetScene())))
		{
			m_GamePanel.Release();
			return false;
		}

		m_Game = std::move(game);
		ST_INFO("Playing the scene '{0}'", m_Scene->GetName());
		return true;
	}

	void EditorLayer::StopGame()
	{
		if (!m_Game)
			return;

		m_Game->Stop();
		m_Game.reset();
		m_GameExitCode.reset();
		m_GameWaitsForTools = false;
		m_GamePanel.Release();
		ST_INFO("Stopped the game");

		if (std::exchange(m_ReloadScriptsAfterGame, false))
			ReloadScripts();
	}

	void EditorLayer::RequestStopGame()
	{
		m_Actions.push_back([this] { StopGame(); });
	}

	void EditorLayer::TogglePlay()
	{
		if (m_Game)
			RequestStopGame();
		else
			m_Actions.push_back([this] { PlayGame(); });
	}

	void EditorLayer::SetGamePaused(bool paused)
	{
		ST_VERIFY(m_Game, "EditorLayer::SetGamePaused needs a game that plays");
		if (!m_Game || m_Game->IsPaused() == paused)
			return;

		m_Game->SetPaused(paused);
		ST_INFO(paused ? "Paused the game" : "The game goes on");
	}

	void EditorLayer::StepGame(Timestep timestep)
	{
		ST_VERIFY(m_Game && m_Game->IsPaused(), "EditorLayer::StepGame needs a game that is paused");
		if (!m_Game || !m_Game->IsPaused())
			return;

		// The step hears what an update hears. A game that ends stops with the next update of
		// the editor, as one that plays does, rather than under what draws it.
		m_GamePanel.UpdateInput(*m_Game);
		m_Game->Step(timestep);
	}

	void EditorLayer::SetGameWaitsForTools(bool waits)
	{
		ST_VERIFY(m_Game, "EditorLayer::SetGameWaitsForTools needs a game that plays");
		if (!m_Game || m_GameWaitsForTools == waits)
			return;

		m_GameWaitsForTools = waits;
		m_Game->SetHeld(waits && !m_InToolCall);
		ST_INFO(waits ? "The game moves on only while the tools of the agent run" : "The game moves on with the frames of the editor");
	}

	void EditorLayer::BeginToolCall()
	{
		ST_VERIFY(!m_InToolCall, "The call of a tool began inside another one");
		m_InToolCall = true;
		if (DoesGameWaitForTools())
			m_Game->SetHeld(false);
	}

	void EditorLayer::EndToolCall()
	{
		ST_VERIFY(m_InToolCall, "The call of a tool ended that had not begun");
		m_InToolCall = false;
		if (DoesGameWaitForTools())
			m_Game->SetHeld(true);
	}

	void EditorLayer::RequestOpenScene(std::string_view path)
	{
		ST_VERIFY(m_Project, "EditorLayer::RequestOpenScene needs an open project");
		ConfirmDiscard([this, path = std::string(path)]
		{
			OpenScene(path);
		});
	}

	std::string EditorLayer::CreateFolder(std::string_view parent, std::string_view name)
	{
		ST_VERIFY(m_Project, "EditorLayer::CreateFolder needs an open project");
		return ProjectFiles::CreateFolder(parent, name);
	}

	std::string EditorLayer::RenameAsset(std::string_view path, std::string_view name)
	{
		ST_VERIFY(m_Project, "EditorLayer::RenameAsset needs an open project");
		const std::string from = ProjectFiles::GetCanonicalPath(path);
		const std::string to = ProjectFiles::Rename(path, name);
		if (!to.empty())
			FollowAsset(from, to);
		return to;
	}

	std::string EditorLayer::MoveAsset(std::string_view path, std::string_view folder)
	{
		ST_VERIFY(m_Project, "EditorLayer::MoveAsset needs an open project");
		const std::string from = ProjectFiles::GetCanonicalPath(path);
		const std::string to = ProjectFiles::Move(path, folder);
		if (!to.empty())
			FollowAsset(from, to);
		return to;
	}

	std::vector<std::string> EditorLayer::ImportFiles(const std::vector<std::filesystem::path>& sources, std::string_view folder)
	{
		ST_VERIFY(m_Project, "EditorLayer::ImportFiles needs an open project");
		std::vector<std::string> imported;
		for (const std::filesystem::path& source : sources)
		{
			std::string path = ProjectFiles::Import(source, folder);
			if (!path.empty())
				imported.push_back(std::move(path));
		}

		// New scripts are found when they are used next.
		if (!imported.empty())
			ReloadScripts();
		return imported;
	}

	std::string EditorLayer::WriteAssetFile(std::string_view path, std::span<const uint8_t> contents)
	{
		ST_VERIFY(m_Project, "EditorLayer::WriteAssetFile needs an open project");
		const std::string written = ProjectFiles::Write(path, contents);
		if (written.empty())
			return written;

		ReloadScripts();
		if (m_Scene && AssetPath::Equals(m_Scene->GetPath(), written) && !OpenScene(written))
		{
			m_Scene->OnFileDeleted();
			UpdateWindowTitle();
		}
		return written;
	}

	bool EditorLayer::DeleteAsset(std::string_view path)
	{
		ST_VERIFY(m_Project, "EditorLayer::DeleteAsset needs an open project");
		const std::string from = ProjectFiles::GetCanonicalPath(path);
		const bool removed = ProjectFiles::Remove(path);
		// A deletion that fails halfway may have taken files with it.
		if (!from.empty())
			FollowAsset(from, {});
		return removed;
	}

	void EditorLayer::FollowAsset(const std::string& from, const std::string& to)
	{
		if (from == to)
			return;

		// Where what was at a path is now: no value when the change does not touch it, an
		// empty path when it is gone. What a deletion left behind is still there.
		const std::string fromKey = AssetPath::ToKey(from);
		const auto follow = [&](const std::string& path) -> std::optional<std::string>
		{
			const std::string key = AssetPath::ToKey(path);
			if (key.empty() || (key != fromKey && !key.starts_with(fromKey + "/")))
				return std::nullopt;
			if (!to.empty())
				return to + path.substr(from.size());
			if (!ProjectFiles::GetCanonicalPath(path).empty())
				return std::nullopt;
			return std::string();
		};

		if (m_Scene && !m_Scene->GetPath().empty())
		{
			if (const std::optional<std::string> path = follow(m_Scene->GetPath()))
			{
				if (EditorScene::IsScenePath(*path))
					m_Scene->OnFileMoved(*path);
				else
					m_Scene->OnFileDeleted();
			}
		}

		ProjectSpecification& settings = m_Project->GetSpecification();
		if (const std::optional<std::string> path = follow(settings.StartScene))
		{
			if (!EditorScene::IsScenePath(*path))
			{
				ST_WARN("The game of '{0}' starts with the scene '{1}', which is gone", settings.Name, settings.StartScene);
			}
			else
			{
				settings.StartScene = *path;
				if (m_Project->Save())
					ST_INFO("The game of '{0}' starts with the scene '{1}'", settings.Name, settings.StartScene);
			}
		}

		if (!to.empty())
			FollowAssetReferences(from, to);
		ReloadScripts();
	}

	void EditorLayer::FollowAssetReferences(const std::string& from, const std::string& to)
	{
		const bool sceneRefers = m_Scene && m_Scene->FollowAsset(from, to);
		bool sceneFileFollows = true;
		const auto isSceneFile = [&](const std::string& file)
		{
			return m_Scene && AssetPath::Equals(file, m_Scene->GetPath());
		};

		// The files in which references change are written together, which has the asset
		// directory looked at once.
		std::vector<ProjectFiles::FileContents> changed;
		const Ref<AssetSource> source = AssetManager::GetSource();
		for (const std::string& file : source->List())
		{
			const std::string extension = AssetPath::GetExtension(file);
			const bool scene = extension == SceneSerializer::FileExtension;
			if (!scene && extension != Prefab::FileExtension)
				continue;

			const std::optional<std::string> text = source->ReadText(file);
			std::optional<std::string> followed;
			if (text)
				followed = scene ? SceneSerializer::FollowAssets(*text, from, to, file) : SceneSerializer::FollowAssetsInPrefab(*text, from, to, file);
			if (!followed && isSceneFile(file))
				sceneFileFollows = false;
			else if (followed && *followed != *text)
				changed.push_back({ file, std::move(*followed) });
		}

		const std::vector<std::string> written = ProjectFiles::Write(changed);
		for (size_t i = 0; i < changed.size(); i++)
		{
			if (written[i].empty() && isSceneFile(changed[i].Path))
				sceneFileFollows = false;
		}

		// The file of the scene still refers to where the files were.
		if (sceneRefers && !sceneFileFollows)
			m_Scene->OnFileOutdated();
	}

	void EditorLayer::RequestClose(int exitCode)
	{
		ConfirmDiscard([exitCode]
		{
			Application::Get().Close(exitCode);
		});
	}

	const char* EditorLayer::GetDialogTitle(Dialog dialog)
	{
		switch (dialog)
		{
			case Dialog::NewProject:     return "New Project";
			case Dialog::OpenProject:    return "Open Project";
			case Dialog::OpenScene:      return "Open Scene";
			case Dialog::SaveSceneAs:    return "Save Scene As";
			case Dialog::ExportGame:     return "Export Game";
			case Dialog::UnsavedChanges: return "Unsaved Changes";
			case Dialog::None:           break;
		}

		ST_ASSERT(false, "Every dialog has a title");
		return "";
	}

	void EditorLayer::SetScene(Scope<EditorScene> scene)
	{
		// The game plays the scene that was edited, and stops with it.
		StopGame();
		if (m_Scene)
			m_Viewport.GetGizmo().End(*m_Scene);
		m_Scene = std::move(scene);

		// The dialogs about what was open close (see CloseOutdatedDialog).
		m_PendingAction = nullptr;
		m_AfterSaveAs = nullptr;
		m_SceneChanges++;
	}

	void EditorLayer::SetProject(const Ref<Project>& project)
	{
		SetScene(nullptr);
		m_Project = project;
		Project::SetActive(project);

		// Games are exported into the directory of their project unless the user goes
		// elsewhere: beside their assets, which they cannot go among.
		if (project)
		{
			m_ExportBrowser.SetDirectory(project->GetProjectDirectory());
			m_RecentProjects.Add(project->GetProjectFile());
			// A shell that starts from now on starts in the project; one that runs stays
			// where it is.
			m_Terminal.SetWorkingDirectory(project->GetProjectDirectory());
			m_ClaudeCode.SetWorkingDirectory(project->GetProjectDirectory());
		}

		// The scripts of another project are no longer those of the game.
		ReloadScripts();
		m_Properties.ForgetScriptFields();
		m_Viewport.GetCamera().SetPosition({ 0.0f, 0.0f });
		m_Viewport.GetCamera().SetSize(EditorCamera::DefaultSize);
	}

	void EditorLayer::RequestOpenRecentProject(const std::filesystem::path& projectFile)
	{
		ConfirmDiscard([this, projectFile]
		{
			if (!OpenProject(projectFile))
				m_RecentProjects.Remove(projectFile);
		});
	}

	void EditorLayer::ConfirmDiscard(std::function<void()> action)
	{
		if (!HasUnsavedChanges())
		{
			m_Actions.push_back(std::move(action));
			return;
		}

		// The dialog takes the place of one that may be open, and of what waited for that.
		m_AfterSaveAs = nullptr;
		m_PendingAction = std::move(action);
		RequestDialog(Dialog::UnsavedChanges);
	}

	void EditorLayer::SaveThen(std::function<void()> action)
	{
		if (m_Scene->GetPath().empty())
		{
			m_AfterSaveAs = std::move(action);
			RequestDialog(Dialog::SaveSceneAs);
			return;
		}

		if (SaveScene() && action)
			m_Actions.push_back(std::move(action));
	}

	void EditorLayer::RequestDialog(Dialog dialog)
	{
		m_RequestedDialog = dialog;
		m_DialogSceneChanges = m_SceneChanges;
	}

	bool EditorLayer::CloseOutdatedDialog()
	{
		if (m_DialogSceneChanges == m_SceneChanges)
			return false;

		ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		return true;
	}

	void EditorLayer::UpdateWindowTitle()
	{
		std::string title(Title);
		if (m_Scene)
			title = m_Scene->GetName() + (m_Scene->HasUnsavedChanges() ? "*" : "") + " - " + m_Project->GetSpecification().Name + " - " + title;

		if (title == m_WindowTitle)
			return;

		m_WindowTitle = title;
		Application& application = Application::Get();
		if (application.HasWindow())
			application.GetWindow().SetTitle(m_WindowTitle);
	}

	void EditorLayer::DrawMenuBar()
	{
		if (!ImGui::BeginMainMenuBar())
			return;

		const bool hasScene = m_Scene != nullptr;
		if (ImGui::BeginMenu("File"))
		{
			if (ImGui::MenuItem("New Project..."))
				RequestDialog(Dialog::NewProject);
			if (ImGui::MenuItem("Open Project..."))
				RequestDialog(Dialog::OpenProject);
			if (ImGui::BeginMenu("Open Recent", !m_RecentProjects.GetProjectFiles().empty()))
			{
				for (const std::filesystem::path& projectFile : m_RecentProjects.GetProjectFiles())
				{
					if (ImGui::MenuItem(FileSystem::ToString(projectFile).c_str()))
						RequestOpenRecentProject(projectFile);
				}
				ImGui::Separator();
				if (ImGui::MenuItem("Clear Recent Projects"))
					m_RecentProjects.Clear();
				ImGui::EndMenu();
			}
			if (ImGui::MenuItem("Close Project", nullptr, false, hasScene))
				ConfirmDiscard([this] { CloseProject(); });

			ImGui::Separator();
			if (ImGui::MenuItem("New Scene", Shortcuts::GetText(Shortcuts::NewScene).c_str(), false, hasScene))
				ConfirmDiscard([this] { NewScene(); });
			if (ImGui::MenuItem("Open Scene...", Shortcuts::GetText(Shortcuts::OpenScene).c_str(), false, hasScene))
				RequestDialog(Dialog::OpenScene);
			if (ImGui::MenuItem("Save Scene", Shortcuts::GetText(Shortcuts::SaveScene).c_str(), false, hasScene))
				SaveThen(nullptr);
			if (ImGui::MenuItem("Save Scene As...", Shortcuts::GetText(Shortcuts::SaveSceneAs).c_str(), false, hasScene))
				RequestDialog(Dialog::SaveSceneAs);

			ImGui::Separator();
			if (ImGui::MenuItem("Exit"))
				RequestClose();
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Edit"))
		{
			const bool canUndo = hasScene && m_Scene->CanUndo();
			const std::string undo = canUndo ? "Undo " + std::string(m_Scene->GetUndoName()) + "###Undo" : std::string("Undo###Undo");
			if (ImGui::MenuItem(undo.c_str(), Shortcuts::GetText(Shortcuts::Undo).c_str(), false, canUndo))
				m_Scene->Undo();

			const bool canRedo = hasScene && m_Scene->CanRedo();
			const std::string redo = canRedo ? "Redo " + std::string(m_Scene->GetRedoName()) + "###Redo" : std::string("Redo###Redo");
			if (ImGui::MenuItem(redo.c_str(), Shortcuts::GetText(Shortcuts::Redo).c_str(), false, canRedo))
				m_Scene->Redo();

			ImGui::Separator();
			const bool hasSelection = hasScene && m_Scene->GetSelectedEntity();
			if (ImGui::MenuItem("Create Entity", nullptr, false, hasScene))
				m_Scene->CreateEntity();
			if (ImGui::MenuItem("Duplicate", Shortcuts::GetText(Shortcuts::Duplicate).c_str(), false, hasSelection))
				m_Scene->DuplicateEntity(m_Scene->GetSelectedEntity());
			if (ImGui::MenuItem("Delete", Shortcuts::GetText(Shortcuts::Delete).c_str(), false, hasSelection))
				m_Scene->DestroyEntity(m_Scene->GetSelectedEntity());

			ImGui::Separator();
			if (ImGui::MenuItem("Frame Selected", Shortcuts::GetText(Shortcuts::FrameSelected).c_str(), false, hasSelection))
				m_Viewport.FrameSelection(*m_Scene);
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Project", hasScene))
		{
			if (ImGui::MenuItem("Start the Game with This Scene", nullptr, false, !m_Scene->GetPath().empty()))
				SetStartScene();
			if (ImGui::MenuItem("Reload Scripts", nullptr, false, ScriptEngine::IsInitialized()))
				ReloadScripts();
			ImGui::Separator();
			ImGui::MenuItem(ProjectSettingsPanel::Title, nullptr, &m_ShowProjectSettings);
			if (ImGui::MenuItem("Export Game..."))
				RequestDialog(Dialog::ExportGame);
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("View"))
		{
			ImGui::MenuItem(SceneHierarchyPanel::Title, nullptr, &m_ShowHierarchy);
			ImGui::MenuItem(PropertiesPanel::Title, nullptr, &m_ShowProperties);
			ImGui::MenuItem(PlayingScenePanel::Title, nullptr, &m_ShowPlayingScene);
			ImGui::MenuItem(ViewportPanel::Title, nullptr, &m_ShowViewport);
			ImGui::MenuItem(ContentBrowserPanel::Title, nullptr, &m_ShowContentBrowser);
			ImGui::MenuItem(ImportSettingsPanel::Title, nullptr, &m_ShowImportSettings);
			ImGui::MenuItem(ConsolePanel::Title, nullptr, &m_ShowConsole);
			// The terminal comes to the front of the console that it is docked with.
			if (ImGui::MenuItem(TerminalPanel::Title, nullptr, &m_ShowTerminal) && m_ShowTerminal)
				m_Terminal.Focus();
			if (ImGui::MenuItem(ClaudeCodeTitle, nullptr, &m_ShowClaudeCode, m_ClaudeCode.HasStarted()) && m_ShowClaudeCode)
				m_ClaudeCode.Focus();
			ImGui::Separator();
			if (ImGui::MenuItem("Reset Layout"))
			{
				m_ShowHierarchy = m_ShowProperties = m_ShowViewport = m_ShowContentBrowser = m_ShowImportSettings = m_ShowConsole = m_ShowTerminal = true;
				m_ResetLayout = true;
			}
			ImGui::EndMenu();
		}

		// Play mode, at hand at the top of the window.
		const char* play = m_Game ? "Stop###PlayGame" : "Play###PlayGame";
		if (ImGui::MenuItem(play, Shortcuts::GetText(Shortcuts::PlayGame).c_str(), false, hasScene))
			TogglePlay();

		ImGui::EndMainMenuBar();
	}

	void EditorLayer::HandleShortcuts()
	{
		// Dialogs and menus that are open have the keys, and so has the terminal, all of them:
		// what runs in it has keys of its own.
		if (!m_Scene || m_Terminal.HasFocus() || m_ClaudeCode.HasFocus() || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
			return;

		const ImGuiInputFlags flags = ImGuiInputFlags_RouteGlobal;
		if (ImGui::Shortcut(Shortcuts::NewScene, flags))
			ConfirmDiscard([this] { NewScene(); });
		if (ImGui::Shortcut(Shortcuts::OpenScene, flags))
			RequestDialog(Dialog::OpenScene);
		if (ImGui::Shortcut(Shortcuts::SaveScene, flags))
			SaveThen(nullptr);
		if (ImGui::Shortcut(Shortcuts::SaveSceneAs, flags))
			RequestDialog(Dialog::SaveSceneAs);
		if (ImGui::Shortcut(Shortcuts::PlayGame, flags))
			TogglePlay();
		if (m_Game && ImGui::Shortcut(Shortcuts::PauseGame, flags))
			SetGamePaused(!m_Game->IsPaused());
		if (m_Game && m_Game->IsPaused() && !DoesGameWaitForTools() && ImGui::Shortcut(Shortcuts::StepGame, flags))
			StepGame();

		// The keys of the game are not those of the editor.
		if (m_GamePanel.HasFocus())
			return;

		// What changes entities waits while the user changes a field: the field has the keys.
		const ImGuiIO& io = ImGui::GetIO();
		if (ImGui::IsAnyItemActive() || io.WantTextInput)
			return;

		if (ImGui::Shortcut(Shortcuts::Undo, flags))
			m_Scene->Undo();
		if (ImGui::Shortcut(Shortcuts::Redo, flags) || ImGui::Shortcut(Shortcuts::RedoAlternative, flags))
			m_Scene->Redo();

		for (const ViewportPanel::Tool& tool : ViewportPanel::Tools)
		{
			if (ImGui::Shortcut(tool.Key, flags))
				m_Viewport.GetGizmo().SetMode(tool.Mode);
		}

		const Entity selected = m_Scene->GetSelectedEntity();
		if (!selected)
			return;

		if (ImGui::Shortcut(Shortcuts::Duplicate, flags))
			m_Scene->DuplicateEntity(selected);
		else if (ImGui::Shortcut(Shortcuts::Delete, flags))
			m_Scene->DestroyEntity(selected);
		else if (ImGui::Shortcut(Shortcuts::FrameSelected, flags))
			m_Viewport.FrameSelection(*m_Scene);
	}

	void EditorLayer::DrawDockSpace()
	{
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const ImGuiID dockSpace = ImHashStr(c_DockSpaceName);

		// The default arrangement, unless the settings of ImGui hold one: the hierarchy on the
		// left, the properties on the right above the import settings of the file selected in
		// the content browser, and the scene in between, above the files and the console.
		if (m_ResetLayout || !ImGui::DockBuilderGetNode(dockSpace))
		{
			ImGui::DockBuilderRemoveNode(dockSpace);
			ImGui::DockBuilderAddNode(dockSpace, ImGuiDockNodeFlags_DockSpace);
			ImGui::DockBuilderSetNodeSize(dockSpace, viewport->WorkSize);

			ImGuiID center = dockSpace;
			const ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.2f, nullptr, &center);
			const ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.3f, nullptr, &center);
			ImGuiID properties = right;
			const ImGuiID importSettings = ImGui::DockBuilderSplitNode(properties, ImGuiDir_Down, 0.25f, nullptr, &properties);
			ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.3f, nullptr, &center);
			const ImGuiID console = ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Right, 0.5f, nullptr, &bottom);
			ImGui::DockBuilderDockWindow(SceneHierarchyPanel::Title, left);
			ImGui::DockBuilderDockWindow(PropertiesPanel::Title, properties);
			ImGui::DockBuilderDockWindow(ImportSettingsPanel::Title, importSettings);
			ImGui::DockBuilderDockWindow(ViewportPanel::Title, center);
			// The game, which is there while it plays, is a tab over the scene.
			ImGui::DockBuilderDockWindow(GamePanel::Title, center);
			ImGui::DockBuilderDockWindow(ContentBrowserPanel::Title, bottom);
			ImGui::DockBuilderDockWindow(ConsolePanel::Title, console);
			ImGui::DockBuilderDockWindow(TerminalPanel::Title, console);
			ImGui::DockBuilderFinish(dockSpace);
			m_ResetLayout = false;
		}

		ImGui::DockSpaceOverViewport(dockSpace, viewport);
	}

	void EditorLayer::DrawWelcome()
	{
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(viewport->GetWorkCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
		ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * c_WelcomeWidth, 0.0f));
		const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
		if (ImGui::Begin("Welcome", nullptr, flags))
		{
			ImGui::TextWrapped("Games are made in projects. Make a new one, or open one.");
			ImGui::Spacing();
			if (ImGui::Button("New Project...", ImVec2(-FLT_MIN, 0.0f)))
				RequestDialog(Dialog::NewProject);
			if (ImGui::Button("Open Project...", ImVec2(-FLT_MIN, 0.0f)))
				RequestDialog(Dialog::OpenProject);

			// The projects by the names of their project files, which their whole paths tell
			// apart. The name of a game can change; that of its project file stays.
			if (!m_RecentProjects.GetProjectFiles().empty())
			{
				ImGui::Spacing();
				ImGui::SeparatorText("Recent Projects");
				for (const std::filesystem::path& projectFile : m_RecentProjects.GetProjectFiles())
				{
					const std::string path = FileSystem::ToString(projectFile);
					if (ImGui::Selectable((FileSystem::ToString(projectFile.stem()) + "##" + path).c_str()))
						RequestOpenRecentProject(projectFile);
					if (ImGui::IsItemHovered())
						ImGui::SetTooltip("%s", path.c_str());
				}
			}
		}
		ImGui::End();
	}

	void EditorLayer::DrawNewProjectDialog()
	{
		CenterNextWindow(c_DialogWidth);
		if (!ImGui::BeginPopupModal(GetDialogTitle(Dialog::NewProject), nullptr, c_DialogFlags))
			return;

		if (ImGui::IsWindowAppearing())
		{
			m_NewProjectName = "New Game";
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::TextUnformatted("Name");
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputText("##Name", &m_NewProjectName);

		ImGui::TextUnformatted("Location");
		m_NewProjectBrowser.Draw(ImGui::GetFontSize() * c_ListHeight);

		// The project goes into a directory of its own, named after it.
		const std::filesystem::path directory = m_NewProjectBrowser.GetSelection() / FileSystem::ToPath(m_NewProjectName);
		bool possible = false;
		if (!Project::IsValidName(m_NewProjectName))
		{
			ImGui::TextWrapped("The name of a project has to work as the name of a file.");
		}
		else if (!CanHoldNewProject(directory))
		{
			ImGui::TextWrapped("'%s' holds files already: the project needs a directory of its own.", FileSystem::ToString(directory).c_str());
		}
		else
		{
			ImGui::TextWrapped("The project goes into '%s'.", FileSystem::ToString(directory).c_str());
			possible = true;
		}

		switch (DrawDialogButtons("Create", possible))
		{
			case DialogButton::Accept:
				ConfirmDiscard([this, directory, name = m_NewProjectName]
				{
					NewProject(directory, name);
				});
				ImGui::CloseCurrentPopup();
				break;
			case DialogButton::Cancel:
				ImGui::CloseCurrentPopup();
				break;
			case DialogButton::None:
				break;
		}
		ImGui::EndPopup();
	}

	void EditorLayer::DrawExportGameDialog()
	{
		CenterNextWindow(c_DialogWidth);
		if (!ImGui::BeginPopupModal(GetDialogTitle(Dialog::ExportGame), nullptr, c_DialogFlags) || CloseOutdatedDialog())
			return;

		ImGui::TextUnformatted("Location");
		m_ExportBrowser.Draw(ImGui::GetFontSize() * c_ListHeight);

		// The game goes into a directory of its own, named after it, which an earlier export
		// of it may hold; GameExporter says why when it cannot be used.
		const std::string& name = m_Project->GetSpecification().Name;
		const std::filesystem::path directory = m_ExportBrowser.GetSelection() / FileSystem::ToPath(name);
		ImGui::TextWrapped("The game goes into '%s'.", FileSystem::ToString(directory).c_str());
		if (m_Scene && m_Scene->HasUnsavedChanges())
			ImGui::TextWrapped("The unsaved changes of the scene are not part of it.");

		switch (DrawDialogButtons("Export", !m_ExportBrowser.GetSelection().empty()))
		{
			case DialogButton::Accept:
				m_Actions.push_back([this, directory]
				{
					ExportGame(directory);
				});
				ImGui::CloseCurrentPopup();
				break;
			case DialogButton::Cancel:
				ImGui::CloseCurrentPopup();
				break;
			case DialogButton::None:
				break;
		}
		ImGui::EndPopup();
	}

	void EditorLayer::DrawOpenProjectDialog()
	{
		CenterNextWindow(c_DialogWidth);
		if (!ImGui::BeginPopupModal(GetDialogTitle(Dialog::OpenProject), nullptr, c_DialogFlags))
			return;

		const bool chosen = m_ProjectBrowser.Draw(ImGui::GetFontSize() * c_ListHeight);
		const std::filesystem::path file = m_ProjectBrowser.GetSelection();
		DialogButton pressed = DrawDialogButtons("Open", !file.empty());
		if (chosen)
			pressed = DialogButton::Accept;

		if (pressed == DialogButton::Accept && !file.empty())
		{
			ConfirmDiscard([this, file]
			{
				OpenProject(file);
			});
			ImGui::CloseCurrentPopup();
		}
		else if (pressed == DialogButton::Cancel)
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	void EditorLayer::DrawOpenSceneDialog()
	{
		CenterNextWindow(c_DialogWidth);
		if (!ImGui::BeginPopupModal(GetDialogTitle(Dialog::OpenScene), nullptr, c_DialogFlags) || CloseOutdatedDialog())
			return;

		if (ImGui::IsWindowAppearing())
		{
			ListSceneFiles();
			m_SceneFilter.clear();
			m_SelectedScene.clear();
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##Filter", "Filter", &m_SceneFilter);

		bool chosen = false;
		if (ImGui::BeginChild("##Scenes", ImVec2(0.0f, ImGui::GetFontSize() * c_ListHeight), ImGuiChildFlags_Borders))
		{
			if (m_SceneFiles.empty())
				ImGui::TextDisabled("The project has no scenes.");

			for (const std::string& file : m_SceneFiles)
			{
				if (!ContainsIgnoringCase(file, m_SceneFilter))
					continue;

				if (ImGui::Selectable(file.c_str(), file == m_SelectedScene, ImGuiSelectableFlags_AllowDoubleClick))
				{
					m_SelectedScene = file;
					chosen = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
				}
			}
		}
		ImGui::EndChild();

		DialogButton pressed = DrawDialogButtons("Open", !m_SelectedScene.empty());
		if (chosen)
			pressed = DialogButton::Accept;

		if (pressed == DialogButton::Accept && !m_SelectedScene.empty())
		{
			ConfirmDiscard([this, path = m_SelectedScene]
			{
				OpenScene(path);
			});
			ImGui::CloseCurrentPopup();
		}
		else if (pressed == DialogButton::Cancel)
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	void EditorLayer::DrawSaveSceneAsDialog()
	{
		CenterNextWindow(c_DialogWidth);
		if (!ImGui::BeginPopupModal(GetDialogTitle(Dialog::SaveSceneAs), nullptr, c_DialogFlags) || CloseOutdatedDialog())
			return;

		if (ImGui::IsWindowAppearing())
		{
			ListSceneFiles();
			m_SaveScenePath = m_Scene->GetPath().empty() ? "Scenes/" + m_Scene->GetName() + std::string(SceneSerializer::FileExtension) : m_Scene->GetPath();
			m_SaveFailed = false;
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::TextUnformatted("Asset path");
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputText("##Path", &m_SaveScenePath);

		if (ImGui::BeginChild("##Scenes", ImVec2(0.0f, ImGui::GetFontSize() * c_ListHeight), ImGuiChildFlags_Borders))
		{
			for (const std::string& file : m_SceneFiles)
			{
				if (ImGui::Selectable(file.c_str(), AssetPath::Equals(file, m_SaveScenePath)))
					m_SaveScenePath = file;
			}
		}
		ImGui::EndChild();

		const bool valid = EditorScene::IsScenePath(m_SaveScenePath);
		const Ref<AssetSource>& source = AssetManager::GetSource();
		const bool replaces = valid && source && source->Exists(m_SaveScenePath) && !AssetPath::Equals(m_SaveScenePath, m_Scene->GetPath());
		if (!valid)
			ImGui::TextWrapped("Scenes are kept in files among the assets whose names end in %s.", std::string(SceneSerializer::FileExtension).c_str());
		else if (replaces)
			ImGui::TextWrapped("A scene of that name exists: saving replaces it.");
		if (m_SaveFailed)
			ImGui::TextWrapped("The scene could not be saved; the log says why.");

		switch (DrawDialogButtons(replaces ? "Replace" : "Save", valid))
		{
			case DialogButton::Accept:
				if (SaveSceneAs(m_SaveScenePath))
				{
					if (m_AfterSaveAs)
						m_Actions.push_back(std::move(m_AfterSaveAs));
					m_AfterSaveAs = nullptr;
					ImGui::CloseCurrentPopup();
				}
				else
				{
					m_SaveFailed = true;
				}
				break;
			case DialogButton::Cancel:
				m_AfterSaveAs = nullptr;
				ImGui::CloseCurrentPopup();
				break;
			case DialogButton::None:
				break;
		}
		ImGui::EndPopup();
	}

	void EditorLayer::DrawUnsavedChangesDialog()
	{
		CenterNextWindow(c_DialogWidth);
		if (!ImGui::BeginPopupModal(GetDialogTitle(Dialog::UnsavedChanges), nullptr, c_DialogFlags) || CloseOutdatedDialog())
			return;

		ImGui::TextWrapped("The scene '%s' has changes that are not saved. Save them first?", m_Scene->GetName().c_str());

		ImGui::Separator();
		if (ImGui::Button("Save"))
		{
			SaveThen(std::move(m_PendingAction));
			m_PendingAction = nullptr;
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Don't Save"))
		{
			m_Actions.push_back(std::move(m_PendingAction));
			m_PendingAction = nullptr;
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			m_PendingAction = nullptr;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	void EditorLayer::ListSceneFiles()
	{
		m_SceneFiles.clear();
		const Ref<AssetSource>& source = AssetManager::GetSource();
		if (!source)
			return;

		// Files may have come since the project was opened.
		source->Refresh();
		for (std::string& file : source->List())
		{
			if (AssetPath::GetExtension(file) == SceneSerializer::FileExtension)
				m_SceneFiles.push_back(std::move(file));
		}
		std::sort(m_SceneFiles.begin(), m_SceneFiles.end());
	}

}
