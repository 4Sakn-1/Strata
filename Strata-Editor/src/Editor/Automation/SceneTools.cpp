#include "Editor/Automation/SceneTools.h"

#include "Editor/Automation/EditorAutomation.h"
#include "Editor/Automation/ProjectTools.h"
#include "Editor/EditorLayer.h"
#include "Editor/EditorScene.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetPath.h>
#include <Strata/Asset/AssetSource.h>
#include <Strata/Project/Project.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>

#include <optional>
#include <string>
#include <string_view>

namespace Strata {

	namespace {

		// Why @p path cannot be the asset path of a scene file, or no value when it can.
		std::optional<std::string> FindScenePathProblem(const std::string& path)
		{
			if (EditorScene::IsScenePath(path))
				return std::nullopt;

			const std::string extension(SceneSerializer::FileExtension);
			if (AssetPath::GetExtension(path) != extension)
				return "'" + path + "' is no asset path of a scene file, whose name ends in " + extension + ".";
			return "'" + path + "' cannot be the asset path of a file: asset paths stay inside the asset directory, and none of "
				"their parts starts with a dot, is __pycache__ or ends in .meta.";
		}

		Json DescribeHistory(EditorScene& scene)
		{
			Json json;
			json["undo"] = scene.CanUndo() ? Json(std::string(scene.GetUndoName())) : Json(nullptr);
			json["redo"] = scene.CanRedo() ? Json(std::string(scene.GetRedoName())) : Json(nullptr);
			return json;
		}

	}

	std::optional<std::string> SceneTools::FindSceneFileProblem(EditorLayer& editor, const std::string& path)
	{
		if (std::optional<std::string> problem = FindScenePathProblem(path))
			return problem;

		// Files that other programs made are found once the source looks again.
		const Ref<AssetSource>& source = editor.GetProject()->GetAssetSource();
		if (!source->Exists(path))
			AssetManager::Refresh();
		if (!source->Exists(path))
			return "There is no scene file '" + path + "' in the assets.";
		return std::nullopt;
	}

	void SceneTools::Add(EditorAutomation& automation)
	{
		EditorLayer& editor = automation.GetEditor();

		automation.AddTool({
			.Name = "new_scene",
			.Title = "New scene",
			.Description =
				"Starts a new scene of the project, with a camera to look through it. It has no file until "
				"save_scene saves it with a path. Drops the unsaved changes of the scene that is open, or refuses "
				"to while the user works with the editor too. Gives back what get_editor_state does.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({ "type": "object", "additionalProperties": false })json"),
			.Destructive = true,
			.Call = [&automation, &editor](const Json&)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				if (std::optional<McpToolResult> error = automation.RequireNothingUnsaved())
					return *error;

				editor.NewScene();
				return EditorAutomation::JsonResult(ProjectTools::DescribeState(editor));
			}
		});

		automation.AddTool({
			.Name = "open_scene",
			.Title = "Open scene",
			.Description =
				"Opens the scene file at an asset path, such as 'Scenes/Level 2.stscene'. Drops the unsaved "
				"changes of the scene that is open, or refuses to while the user works with the editor too. "
				"Gives back what get_editor_state does.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"path": { "type": "string", "minLength": 1, "description": "Asset path of the scene file." }
				},
				"required": [ "path" ],
				"additionalProperties": false
			})json"),
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;

				const std::string& path = arguments.at("path").get_ref<const std::string&>();
				if (std::optional<std::string> problem = FindSceneFileProblem(editor, path))
					return McpToolResult::Error(*problem);
				if (std::optional<McpToolResult> error = automation.RequireNothingUnsaved())
					return *error;
				if (!editor.OpenScene(path))
					return McpToolResult::Error("The scene '" + path + "' could not be opened.");
				return EditorAutomation::JsonResult(ProjectTools::DescribeState(editor));
			}
		});

		automation.AddTool({
			.Name = "save_scene",
			.Title = "Save scene",
			.Description =
				"Saves the scene into its file or, with 'path', into the scene file at that asset path, which "
				"becomes its file and is replaced when it is there. A new scene has no file until it is saved "
				"with a path. Gives back what get_editor_state does.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"path": { "type": "string", "minLength": 1, "description": "Asset path of the scene file to save into, such as 'Scenes/Main.stscene'." }
				},
				"additionalProperties": false
			})json"),
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;

				if (arguments.contains("path"))
				{
					const std::string& path = arguments.at("path").get_ref<const std::string&>();
					if (std::optional<std::string> problem = FindScenePathProblem(path))
						return McpToolResult::Error(*problem);
					if (!editor.SaveSceneAs(path))
						return McpToolResult::Error("The scene could not be saved as '" + path + "'.");
				}
				else
				{
					if (editor.GetScene()->GetPath().empty())
						return McpToolResult::Error("The scene has no file yet: give 'path', such as 'Scenes/Main.stscene'.");
					if (!editor.SaveScene())
						return McpToolResult::Error("The scene could not be saved.");
				}
				return EditorAutomation::JsonResult(ProjectTools::DescribeState(editor));
			}
		});

		automation.AddTool({
			.Name = "set_start_scene",
			.Title = "Set start scene",
			.Description =
				"Makes the scene file at the asset path 'path', or without it the file of the scene that is "
				"open, the scene that the game starts with, and saves the project. The game starts with the "
				"scene as it is saved: save_scene first. Gives back what get_editor_state does.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"path": { "type": "string", "minLength": 1, "description": "Asset path of the scene file." }
				},
				"additionalProperties": false
			})json"),
			// The project file is written, which undo does not take back.
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;

				if (arguments.contains("path"))
				{
					const std::string& path = arguments.at("path").get_ref<const std::string&>();
					if (std::optional<std::string> problem = FindSceneFileProblem(editor, path))
						return McpToolResult::Error(*problem);

					ProjectSpecification settings = editor.GetProject()->GetSpecification();
					settings.StartScene = editor.GetProject()->GetAssetSource()->GetCanonicalPath(path);
					if (!editor.SetProjectSettings(settings))
						return McpToolResult::Error("The project could not take the scene '" + path + "'.");
				}
				else
				{
					if (editor.GetScene()->GetPath().empty())
						return McpToolResult::Error("The scene has no file yet: save it with save_scene first.");
					if (!editor.SetStartScene())
						return McpToolResult::Error("The project could not take the scene.");
				}
				return EditorAutomation::JsonResult(ProjectTools::DescribeState(editor));
			}
		});

		automation.AddTool({
			.Name = "set_ambient_color",
			.Title = "Set ambient color",
			.Description =
				"Sets the ambient color of the scene: the light that reaches every lit sprite and circle, "
				"whatever lights there are. White, the color of a new scene, lights everything fully by itself; "
				"darker colors let the lights of the scene stand out. One step of the history. Gives back the "
				"color.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"color": {
						"type": "array",
						"items": { "type": "number", "minimum": 0 },
						"minItems": 3,
						"maxItems": 3,
						"description": "[red, green, blue]. 1 is full, and more brightens further."
					}
				},
				"required": [ "color" ],
				"additionalProperties": false
			})json"),
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;

				const std::optional<glm::vec3> color = JsonUtils::ToVec3(arguments.at("color"));
				if (!color)
					return McpToolResult::Error("'color' holds a number that is too large.");

				EditorScene& scene = *editor.GetScene();
				scene.SetAmbientColor(*color);

				Json result;
				result["ambient_color"] = JsonUtils::FromVec3(scene.GetScene()->GetAmbientColor());
				return EditorAutomation::JsonResult(result);
			}
		});

		automation.AddTool({
			.Name = "undo",
			.Title = "Undo",
			.Description =
				"Undoes the last step of the history of the scene: what the last change that a tool or the "
				"user made did. Gives back the name of the step that was undone as 'undone', and those of the "
				"steps that undo and redo would go through now, or null.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({ "type": "object", "additionalProperties": false })json"),
			.Call = [&automation, &editor](const Json&)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;

				// What the user is changing still, such as by a drag, is a step of its own first.
				EditorScene& scene = *editor.GetScene();
				if (scene.IsChanging())
					scene.EndChange();
				if (!scene.CanUndo())
					return McpToolResult::Error("There is nothing to undo.");

				const std::string name(scene.GetUndoName());
				scene.Undo();
				Json result = DescribeHistory(scene);
				result["undone"] = name;
				return EditorAutomation::JsonResult(result);
			}
		});

		automation.AddTool({
			.Name = "redo",
			.Title = "Redo",
			.Description =
				"Redoes the last step that undo undid. Gives back its name as 'redone', and those of the steps "
				"that undo and redo would go through now, or null.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({ "type": "object", "additionalProperties": false })json"),
			.Call = [&automation, &editor](const Json&)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;

				// What the user is changing still is a step of its own first, after which there
				// may be nothing left to redo.
				EditorScene& scene = *editor.GetScene();
				if (scene.IsChanging())
					scene.EndChange();
				if (!scene.CanRedo())
					return McpToolResult::Error("There is nothing to redo.");

				const std::string name(scene.GetRedoName());
				scene.Redo();
				Json result = DescribeHistory(scene);
				result["redone"] = name;
				return EditorAutomation::JsonResult(result);
			}
		});
	}

}
