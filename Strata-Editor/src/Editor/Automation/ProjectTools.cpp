#include "Editor/Automation/ProjectTools.h"

#include "Editor/Automation/EditorAutomation.h"
#include "Editor/Automation/GameTools.h"
#include "Editor/Automation/SceneTools.h"
#include "Editor/EditorLayer.h"
#include "Editor/EditorScene.h"

#include <Strata/Asset/AssetSource.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Log.h>
#include <Strata/Game/GameExporter.h>
#include <Strata/Physics/PhysicsSettings.h>
#include <Strata/Project/Project.h>
#include <Strata/Project/ProjectSerializer.h>
#include <Strata/Renderer/Texture.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata {

	namespace {

		// The configuration of the build, whose runtime the editor makes games of.
#if defined(ST_DEBUG)
		constexpr std::string_view c_Configuration = "Debug";
#elif defined(ST_RELEASE)
		constexpr std::string_view c_Configuration = "Release";
#else
		constexpr std::string_view c_Configuration = "Dist";
#endif

		// The path of the computer that the argument @p name holds, which has to be absolute:
		// relative paths would depend on where the editor was started.
		std::optional<std::filesystem::path> GetAbsolutePath(const Json& arguments, const char* name, std::string& error)
		{
			const std::filesystem::path path = FileSystem::ToPath(arguments.at(name).get<std::string>());
			if (path.is_absolute())
				return path;

			error = std::string("'") + name + "' has to be an absolute path, not '" + arguments.at(name).get<std::string>() + "'.";
			return std::nullopt;
		}

		// The settings of @p project as get_project_settings gives them and set_project_settings
		// takes them: as its project file holds them, but for the asset directory, which stays
		// the one the project was opened with.
		Json DescribeSettings(const Project& project)
		{
			Json settings = ProjectSerializer::SerializeSpecification(project.GetSpecification());
			settings.erase("AssetDirectory");

			Json result;
			result["settings"] = std::move(settings);
			return result;
		}

		Json GetSettingsSchema()
		{
			Json schema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"Name": { "type": "string", "minLength": 1, "description": "The name of the game: the title of its window, and the name of the files of the exported game, which it has to work as." },
					"StartScene": { "type": "string", "description": "The asset path of the scene file that the game starts with, or '' for none, without which the game cannot start." },
					"Window": {
						"type": "object",
						"properties": {
							"Width": { "type": "integer", "description": "The width of the window of the game, in pixels." },
							"Height": { "type": "integer", "description": "The height of the window of the game, in pixels." },
							"Resizable": { "type": "boolean", "description": "Whether the player can change the size of the window." },
							"Fullscreen": { "type": "boolean", "description": "Whether the game fills the screen." },
							"VSync": { "type": "boolean", "description": "Whether frames wait for the screen to show the last one." }
						},
						"additionalProperties": false
					},
					"Rendering": {
						"type": "object",
						"properties": {
							"DefaultTextureFilter": { "type": "string", "description": "The filter of textures whose import settings name none: Nearest keeps pixel art sharp." }
						},
						"additionalProperties": false
					},
					"Physics": {
						"type": "object",
						"properties": {
							"Gravity": { "type": "array", "items": { "type": "number" }, "minItems": 2, "maxItems": 2, "description": "How everything that falls speeds up, [x, y] in units a second squared, y up. The physics works best with a unit a meter." },
							"StepsPerSecond": { "type": "integer", "minimum": 1, "description": "How often a second of game time the world is simulated, whatever the frame rate." },
							"SubSteps": { "type": "integer", "minimum": 1, "description": "How many parts every step is solved in: more make stacks of bodies steadier, and take more time." },
							"MaxStepsPerFrame": { "type": "integer", "minimum": 1, "description": "The most steps a frame takes: when frames take longer, the game slows down rather than falling ever further behind." }
						},
						"additionalProperties": false
					}
				},
				"additionalProperties": false
			})json");

			Json& properties = schema["properties"];
			for (const char* size : { "Width", "Height" })
			{
				Json& member = properties["Window"]["properties"][size];
				member["minimum"] = Project::MinWindowSize;
				member["maximum"] = Project::MaxWindowSize;
			}

			Json filters = Json::array();
			for (const auto& [filter, name] : TextureFilterNames)
				filters.push_back(std::string(name));
			properties["Rendering"]["properties"]["DefaultTextureFilter"]["enum"] = std::move(filters);

			Json& physics = properties["Physics"]["properties"];
			physics["StepsPerSecond"]["maximum"] = PhysicsSettings::StepsPerSecondLimit;
			physics["SubSteps"]["maximum"] = PhysicsSettings::SubStepsLimit;
			physics["MaxStepsPerFrame"]["maximum"] = PhysicsSettings::StepsPerFrameLimit;
			return schema;
		}

		McpToolResult SetSettings(EditorLayer& editor, const Json& given)
		{
			const Project& project = *editor.GetProject();
			ProjectSpecification settings = project.GetSpecification();

			// A new name has to work as the name of the files of the game.
			const std::string name = given.value("Name", settings.Name);
			if (name != settings.Name && !Project::IsValidName(name))
				return McpToolResult::Error("'" + name + "' cannot be the name of the game: it has to work as the name of a file, as the files of the game are named after it.");

			// The game cannot start with a new scene that is not there. Like the name, the start
			// scene that the project has is taken as it is, even when its file has gone, so that
			// what get_project_settings gives back can be sent back.
			const std::string startScene = given.value("StartScene", settings.StartScene);
			const bool newStartScene = startScene != settings.StartScene && !startScene.empty();
			if (newStartScene)
			{
				if (std::optional<std::string> problem = SceneTools::FindSceneFileProblem(editor, startScene))
					return McpToolResult::Error(*problem);
			}

			// The schema keeps out the asset directory, and so all that reading refuses, and
			// keeps the values within their limits but for numbers too large for the engine.
			const JsonContext context("settings", JsonContext::Problems::Collect);
			if (!ProjectSerializer::DeserializeSpecification(given, settings) || !context.GetProblems().empty())
			{
				std::string message = "Nothing was changed, as these values cannot be used:";
				for (const std::string& problem : context.GetProblems())
					message += "\n- " + problem;
				return McpToolResult::Error(message);
			}
			if (newStartScene)
				settings.StartScene = project.GetAssetSource()->GetCanonicalPath(settings.StartScene);

			if (!editor.SetProjectSettings(settings))
				return McpToolResult::Error("The project could not be saved, and keeps the settings it had.");
			return EditorAutomation::JsonResult(DescribeSettings(project));
		}

		McpToolResult ExportGame(EditorLayer& editor, const Json& arguments)
		{
			const Project& project = *editor.GetProject();
			const ProjectSpecification& settings = project.GetSpecification();
			if (settings.StartScene.empty())
				return McpToolResult::Error("The project names no scene for the game to start with: set_start_scene chooses one.");

			std::filesystem::path directory = project.GetProjectDirectory() / FileSystem::ToPath(settings.Name);
			if (arguments.contains("directory"))
			{
				std::string error;
				const std::optional<std::filesystem::path> given = GetAbsolutePath(arguments, "directory", error);
				if (!given)
					return McpToolResult::Error(error);
				directory = *given;
			}

			// The game goes into the directory itself, whatever separator ends its path.
			directory = directory.lexically_normal();
			if (!directory.has_filename())
				directory = directory.parent_path();

			if (!editor.ExportGame(directory))
				return McpToolResult::Error("The game could not be exported, and the directory is as it was: the messages of the log say why.");

			Json result;
			result["directory"] = FileSystem::ToString(directory);
			result["executable"] = FileSystem::ToString(directory / FileSystem::ToPath(GameExporter::GetExecutableName(settings.Name)));
			result["configuration"] = std::string(c_Configuration);
			result["unsaved_changes_left_out"] = editor.GetScene() && editor.GetScene()->HasUnsavedChanges();
			return EditorAutomation::JsonResult(result);
		}

	}

	Json ProjectTools::DescribeState(EditorLayer& editor)
	{
		Json state;
		if (const Ref<Project>& project = editor.GetProject())
		{
			const ProjectSpecification& specification = project->GetSpecification();
			Json& json = state["project"];
			json["name"] = specification.Name;
			json["project_file"] = FileSystem::ToString(project->GetProjectFile());
			json["asset_directory"] = FileSystem::ToString(project->GetAssetDirectory());
			json["start_scene"] = specification.StartScene;
		}
		else
		{
			state["project"] = nullptr;
		}

		if (EditorScene* scene = editor.GetScene())
		{
			Json& json = state["scene"];
			json["path"] = scene->GetPath();
			json["name"] = scene->GetName();
			json["unsaved_changes"] = scene->HasUnsavedChanges();
			json["entities"] = scene->GetScene()->GetEntityCount();
			json["ambient_color"] = JsonUtils::FromVec3(scene->GetScene()->GetAmbientColor());
			const Entity selected = scene->GetSelectedEntity();
			json["selected_entity"] = selected ? JsonUtils::FromUUID(selected.GetUUID()) : Json(nullptr);
			json["undo"] = scene->CanUndo() ? Json(std::string(scene->GetUndoName())) : Json(nullptr);
			json["redo"] = scene->CanRedo() ? Json(std::string(scene->GetRedoName())) : Json(nullptr);
		}
		else
		{
			state["scene"] = nullptr;
		}

		state["game"] = GameTools::DescribeGame(editor);

		state["log"]["next"] = Log::GetMessageCount();
		state["log"]["errors"] = Log::GetMessageCount(LogLevel::Error) + Log::GetMessageCount(LogLevel::Critical);
		state["log"]["warnings"] = Log::GetMessageCount(LogLevel::Warn);
		return state;
	}

	void ProjectTools::Add(EditorAutomation& automation)
	{
		EditorLayer& editor = automation.GetEditor();

		automation.AddTool({
			.Name = "get_editor_state",
			.Title = "Editor state",
			.Description =
				"What the editor has open. 'project': its name, project file, asset directory and the scene "
				"the game starts with. 'scene': its asset path (empty before it is first saved), whether it has "
				"unsaved changes, how many entities it has, its ambient color, the selected entity, and the steps "
				"that undo and redo would take. 'game': whether a game is 'playing', whether it is 'paused', whether it "
				"'waits_for_tools' (see play_game), the size of its 'picture' [width, height] once it is drawn, and the 'exit_code' of the last game that quit, while no other "
				"plays. 'log': how many errors and warnings were "
				"logged, and 'next', where get_log goes on from. Call it first, and whenever you are unsure "
				"where things stand.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({ "type": "object", "additionalProperties": false })json"),
			.ReadOnly = true,
			.Call = [&editor](const Json&)
			{
				return EditorAutomation::JsonResult(DescribeState(editor));
			}
		});

		automation.AddTool({
			.Name = "new_project",
			.Title = "New project",
			.Description =
				"Makes a project and opens it, with a first scene saved as 'Scenes/Main.stscene' that the game "
				"starts with. The project file '<name>.stproj' and the asset directory 'Assets' go into "
				"'directory', which is made when it is not there and has to be empty when it is. The name is "
				"that of the game too: the exported game and its files are named after it. Drops the unsaved "
				"changes of the scene that is open, or refuses to while the user works with the editor too. "
				"Gives back what get_editor_state does.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"directory": { "type": "string", "minLength": 1, "description": "Absolute path of the directory that the project goes into." },
					"name": { "type": "string", "minLength": 1, "description": "The name of the project and of its game, which has to work as the name of a file." }
				},
				"required": [ "directory", "name" ],
				"additionalProperties": false
			})json"),
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				std::string error;
				const std::optional<std::filesystem::path> directory = GetAbsolutePath(arguments, "directory", error);
				if (!directory)
					return McpToolResult::Error(error);
				if (std::optional<McpToolResult> unsaved = automation.RequireNothingUnsaved())
					return *unsaved;
				if (!EditorLayer::CanHoldNewProject(*directory))
					return McpToolResult::Error("'" + FileSystem::ToString(*directory) + "' holds files already: a project needs a directory of its own. Name one that is not there yet, or an empty one.");

				const std::string& name = arguments.at("name").get_ref<const std::string&>();
				if (!Project::IsValidName(name))
					return McpToolResult::Error("'" + name + "' cannot be the name of a project: it has to work as the name of a file, as the files of the game are named after it.");
				if (!editor.NewProject(*directory, name))
					return McpToolResult::Error("The project could not be made.");
				return EditorAutomation::JsonResult(DescribeState(editor));
			}
		});

		automation.AddTool({
			.Name = "open_project",
			.Title = "Open project",
			.Description =
				"Opens the project of a project file (.stproj), with the scene that its game starts with, or "
				"a new scene when it names none. Drops the unsaved changes of the scene that is open, or refuses "
				"to while the user works with the editor too. Gives back what get_editor_state does.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"project_file": { "type": "string", "minLength": 1, "description": "Absolute path of the project file." }
				},
				"required": [ "project_file" ],
				"additionalProperties": false
			})json"),
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				std::string error;
				const std::optional<std::filesystem::path> projectFile = GetAbsolutePath(arguments, "project_file", error);
				if (!projectFile)
					return McpToolResult::Error(error);
				if (std::optional<McpToolResult> unsaved = automation.RequireNothingUnsaved())
					return *unsaved;
				if (!editor.OpenProject(*projectFile))
					return McpToolResult::Error("The project could not be opened.");
				return EditorAutomation::JsonResult(DescribeState(editor));
			}
		});

		automation.AddTool({
			.Name = "close_project",
			.Title = "Close project",
			.Description =
				"Closes the project and its scene, and drops the unsaved changes of the scene, or refuses to "
				"while the user works with the editor too.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({ "type": "object", "additionalProperties": false })json"),
			.Destructive = true,
			.Call = [&automation, &editor](const Json&)
			{
				if (std::optional<McpToolResult> unsaved = automation.RequireNothingUnsaved())
					return *unsaved;
				const bool wasOpen = editor.GetProject() != nullptr;
				editor.CloseProject();
				return McpToolResult::Text(wasOpen ? "The project is closed." : "No project was open.");
			}
		});

		automation.AddTool({
			.Name = "get_project_settings",
			.Title = "Get project settings",
			.Description =
				"Gives back the 'settings' of the project as its project file holds them: the 'Name' of the game, the "
				"'StartScene' it starts with, its 'Window', 'Rendering' and 'Physics'. set_project_settings takes them "
				"in the same form.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({ "type": "object", "additionalProperties": false })json"),
			.ReadOnly = true,
			.Call = [&automation, &editor](const Json&)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return EditorAutomation::JsonResult(DescribeSettings(*editor.GetProject()));
			}
		});

		Json settingsSchema = EditorAutomation::ParseSchema(R"json({
			"type": "object",
			"properties": {},
			"required": [ "settings" ],
			"additionalProperties": false
		})json");
		settingsSchema["properties"]["settings"] = GetSettingsSchema();
		settingsSchema["properties"]["settings"]["description"] = "The settings to change, as get_project_settings gives them. What they leave out stays as it is.";

		automation.AddTool({
			.Name = "set_project_settings",
			.Title = "Set project settings",
			.Description =
				"Changes the settings of the project, as the window Project Settings does, and saves the project file: "
				"the members of 'settings' that are there, in the form that get_project_settings gives, and no others. "
				"A new 'Name' has to work as the name of a file, as the files of the exported game are named after it, "
				"and a new 'StartScene' has to be a scene file among the assets; the name and the start scene that the "
				"project has are taken as they are. The settings take effect when the game "
				"starts next; a game that plays keeps those it started with. Textures that are loaded again take on a "
				"new default filter. Gives back the 'settings' as they are now.",
			.InputSchema = std::move(settingsSchema),
			// The project file is written, which undo does not take back.
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return SetSettings(editor, arguments.at("settings"));
			}
		});

		automation.AddTool({
			.Name = "export_game",
			.Title = "Export game",
			.Description =
				"Exports the game of the project as it is saved, as the dialog Export Game does: a directory to pass on "
				"to players, with the executable named after the game and the files of the assets in an asset pack. "
				"Unsaved changes of the scene are not part of it: save_scene saves them first. The game needs a scene "
				"to start with (set_start_scene). The directory may be missing, empty, or hold a game that was "
				"exported into it before, which a complete new one replaces; any other is refused. Without 'directory' "
				"the game goes into the directory named after it in the directory of the project. Gives back the "
				"'directory', the 'executable' that plays the game, whether unsaved changes of the scene were left "
				"out, 'unsaved_changes_left_out', and the 'configuration' of the build that the editor and the game "
				"are of: 'Dist' is the one for players, 'Release' logs more and shows a console on Windows, and a "
				"'Debug' game is slow and starts on Windows only where Visual Studio is installed.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"directory": { "type": "string", "minLength": 1, "description": "The absolute path of the directory that the game goes into." }
				},
				"additionalProperties": false
			})json"),
			// An earlier export in the directory is replaced, which cannot be had back.
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return ExportGame(editor, arguments);
			}
		});
	}

}
