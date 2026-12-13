#include "Editor/Automation/FileTools.h"

#include "Editor/Automation/EditorAutomation.h"
#include "Editor/EditorLayer.h"
#include "Editor/ProjectFiles.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetPath.h>
#include <Strata/Asset/AssetSource.h>
#include <Strata/Core/Buffer.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Project/Project.h>
#include <Strata/Utils/Base64.h>
#include <Strata/Utils/Utf8.h>

#include <cstdint>
#include <deque>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace Strata {

	namespace {

		McpToolResult ListFiles(EditorLayer& editor, const Json& arguments)
		{
			const std::string folder = arguments.value("folder", std::string());
			if (!ProjectFiles::IsFolder(folder))
				return McpToolResult::Error("There is no folder '" + folder + "' in the assets.");

			const bool recursive = arguments.value("recursive", false);
			const std::filesystem::path assetDirectory = editor.GetProject()->GetAssetDirectory();
			const std::string start = ProjectFiles::GetCanonicalPath(folder);

			// Folders as deep as the disk has them are gone through without recursion.
			Json entries = Json::array();
			bool truncated = false;
			std::deque<std::string> pending = { start };
			while (!pending.empty() && !truncated)
			{
				const std::string current = std::move(pending.front());
				pending.pop_front();
				for (const ProjectFiles::Entry& entry : ProjectFiles::List(current))
				{
					if (entries.size() == FileTools::MaxListedEntries)
					{
						truncated = true;
						break;
					}

					Json json;
					json["path"] = entry.Path;
					json["kind"] = entry.IsFolder ? "folder" : "file";
					if (!entry.IsFolder)
					{
						std::error_code error;
						const uintmax_t size = std::filesystem::file_size(assetDirectory / FileSystem::ToPath(entry.Path), error);
						json["size"] = error ? 0 : (uint64_t)size;
					}
					entries.push_back(std::move(json));

					if (entry.IsFolder && recursive)
						pending.push_back(entry.Path);
				}
			}

			Json result;
			result["folder"] = start;
			result["entries"] = std::move(entries);
			result["truncated"] = truncated;
			return EditorAutomation::JsonResult(result);
		}

		McpToolResult ReadFile(EditorLayer& editor, const Json& arguments)
		{
			const std::string& path = arguments.at("path").get_ref<const std::string&>();
			const Ref<AssetSource>& source = editor.GetProject()->GetAssetSource();

			// Files that other programs made are found once the source looks again.
			if (!source->Exists(path))
				AssetManager::Refresh();
			if (!source->Exists(path))
				return McpToolResult::Error("There is no file '" + path + "' in the assets.");

			// A file that is too large is not read at all. What was read counts as well, as the
			// file may have changed meanwhile.
			const bool base64 = arguments.value("encoding", std::string("text")) == "base64";
			const auto refuseSize = [&path, base64](uint64_t size) -> std::optional<McpToolResult>
			{
				const uint64_t limit = base64 ? FileTools::MaxBinarySize : FileTools::MaxTextSize;
				if (size <= limit)
					return std::nullopt;
				return McpToolResult::Error("The file '" + path + "' holds " + std::to_string(size) + " bytes, more than read_file gives back" + (base64 ? "" : " as text") + " (" + std::to_string(limit) + ").");
			};

			std::error_code error;
			const uintmax_t size = std::filesystem::file_size(editor.GetProject()->GetAssetDirectory() / FileSystem::ToPath(source->GetCanonicalPath(path)), error);
			if (!error)
			{
				if (std::optional<McpToolResult> refused = refuseSize(size))
					return std::move(*refused);
			}

			const std::optional<Buffer> data = source->Read(path);
			if (!data)
				return McpToolResult::Error("The file '" + path + "' could not be read.");
			if (std::optional<McpToolResult> refused = refuseSize(data->Size()))
				return std::move(*refused);

			const std::string_view bytes((const char*)data->Data(), (size_t)data->Size());
			if (base64)
				return McpToolResult::Text(Base64::Encode(std::span<const uint8_t>(data->Data(), (size_t)data->Size())));

			if (!Utf8::IsValid(bytes))
				return McpToolResult::Error("The file '" + path + "' holds no UTF-8 text: read it with the encoding 'base64'.");
			return McpToolResult::Text(std::string(bytes));
		}

		McpToolResult WriteFile(EditorLayer& editor, const Json& arguments)
		{
			const bool hasText = arguments.contains("text");
			if (hasText == arguments.contains("base64"))
				return McpToolResult::Error("Give the contents of the file either as 'text' or as 'base64'.");

			std::vector<uint8_t> contents;
			if (hasText)
			{
				const std::string& text = arguments.at("text").get_ref<const std::string&>();
				contents.assign(text.begin(), text.end());
			}
			else
			{
				std::optional<std::vector<uint8_t>> decoded = Base64::Decode(arguments.at("base64").get_ref<const std::string&>());
				if (!decoded)
					return McpToolResult::Error("'base64' holds no Base64.");
				contents = std::move(*decoded);
			}

			const std::string written = editor.WriteAssetFile(arguments.at("path").get_ref<const std::string&>(), contents);
			if (written.empty())
				return McpToolResult::Error("The file could not be written.");

			Json result;
			result["path"] = written;
			result["size"] = contents.size();
			return EditorAutomation::JsonResult(result);
		}

		McpToolResult ImportFiles(EditorLayer& editor, const Json& arguments)
		{
			std::vector<std::filesystem::path> sources;
			for (const Json& source : arguments.at("sources"))
			{
				const std::filesystem::path path = FileSystem::ToPath(source.get_ref<const std::string&>());
				if (!path.is_absolute())
					return McpToolResult::Error("Every source has to be an absolute path, and '" + source.get<std::string>() + "' is none.");
				sources.push_back(path);
			}

			const std::vector<std::string> imported = editor.ImportFiles(sources, arguments.value("folder", std::string()));
			Json result;
			result["imported"] = imported;
			McpToolResult toolResult = EditorAutomation::JsonResult(result);
			toolResult.IsError = imported.size() < sources.size();
			return toolResult;
		}

		// The result of a tool that gives back the asset path where something is now, which
		// is empty when it failed.
		McpToolResult PathResult(const std::string& path, const char* failure)
		{
			if (path.empty())
				return McpToolResult::Error(failure);

			Json result;
			result["path"] = path;
			return EditorAutomation::JsonResult(result);
		}

	}

	void FileTools::Add(EditorAutomation& automation)
	{
		EditorLayer& editor = automation.GetEditor();

		automation.AddTool({
			.Name = "list_files",
			.Title = "List files",
			.Description =
				"Lists the folders and files of a folder of the assets: folders first, each in the order of "
				"their names, with the size of every file in bytes. With 'recursive', the folders inside follow "
				"after, with everything in them. At most 2000 entries; 'truncated' says when there were more.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"folder": { "type": "string", "description": "Asset path of the folder. Empty, the default, is the asset directory." },
					"recursive": { "type": "boolean", "description": "Whether the folders inside are listed too. Defaults to false." }
				},
				"additionalProperties": false
			})json"),
			.ReadOnly = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return ListFiles(editor, arguments);
			}
		});

		automation.AddTool({
			.Name = "read_file",
			.Title = "Read file",
			.Description =
				"Gives back the contents of a file of the assets: UTF-8 text as it is (up to 1 MiB), or any "
				"file in Base64 with the encoding 'base64' (up to 4 MiB).",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"path": { "type": "string", "minLength": 1, "description": "Asset path of the file, such as 'Scripts/Player.py'." },
					"encoding": { "type": "string", "enum": [ "text", "base64" ], "description": "How the contents come back. Defaults to text." }
				},
				"required": [ "path" ],
				"additionalProperties": false
			})json"),
			.ReadOnly = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return ReadFile(editor, arguments);
			}
		});

		automation.AddTool({
			.Name = "write_file",
			.Title = "Write file",
			.Description =
				"Writes a file of the assets, in place of what it held, with the folders on its way: a script, "
				"a scene file or any other file. Give the contents as 'text', or as 'base64' for other bytes, "
				"such as those of an image. When the file is that of the scene that is open, the scene is "
				"opened again from it, and its unsaved changes are dropped, which the tool refuses to while the "
				"user works with the editor too. Scripts are read again when they are used next. Gives back the asset path as the disk spells it.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"path": { "type": "string", "minLength": 1, "description": "Asset path of the file, such as 'Scripts/Player.py'." },
					"text": { "type": "string", "description": "The contents, as text." },
					"base64": { "type": "string", "description": "The contents, as Base64." }
				},
				"required": [ "path" ],
				"additionalProperties": false
			})json"),
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				const EditorScene* scene = editor.GetScene();
				if (scene && AssetPath::Equals(scene->GetPath(), arguments.at("path").get_ref<const std::string&>()))
				{
					if (std::optional<McpToolResult> error = automation.RequireNothingUnsaved())
						return *error;
				}
				return WriteFile(editor, arguments);
			}
		});

		automation.AddTool({
			.Name = "import_files",
			.Title = "Import files",
			.Description =
				"Copies files and directories of the computer into a folder of the assets, as dropping them on "
				"the editor does, under their names or, when those are taken, names with a number. Gives back "
				"the asset paths of the copies; it is an error when any could not be made.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"sources": { "type": "array", "items": { "type": "string", "minLength": 1 }, "minItems": 1, "description": "Absolute paths of the files and directories." },
					"folder": { "type": "string", "description": "Asset path of the folder they go into. Empty, the default, is the asset directory." }
				},
				"required": [ "sources" ],
				"additionalProperties": false
			})json"),
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return ImportFiles(editor, arguments);
			}
		});

		automation.AddTool({
			.Name = "create_folder",
			.Title = "Create folder",
			.Description = "Creates a folder in a folder of the assets. Gives back its asset path.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"parent": { "type": "string", "description": "Asset path of the folder it goes into. Empty, the default, is the asset directory." },
					"name": { "type": "string", "minLength": 1, "description": "The name of the new folder." }
				},
				"required": [ "name" ],
				"additionalProperties": false
			})json"),
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return PathResult(editor.CreateFolder(arguments.value("parent", std::string()), arguments.at("name").get<std::string>()), "The folder could not be created.");
			}
		});

		automation.AddTool({
			.Name = "rename_file",
			.Title = "Rename file",
			.Description =
				"Gives a folder or file of the assets another name, with its import settings. What refers to it "
				"follows: the scene and the scene the game starts with, and the components of the scene, of its "
				"history and of the scene and prefab files of the project, of which those that refer to it are "
				"written again. A scene or prefab file that cannot be read or written keeps its references, and "
				"the errors that come back name it. The game that plays, the values of the fields of scripts and "
				"the Python code of scripts stay as they are. Gives back the new asset path.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"path": { "type": "string", "minLength": 1, "description": "Asset path of the folder or file." },
					"name": { "type": "string", "minLength": 1, "description": "Its new name, without a folder." }
				},
				"required": [ "path", "name" ],
				"additionalProperties": false
			})json"),
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return PathResult(editor.RenameAsset(arguments.at("path").get<std::string>(), arguments.at("name").get<std::string>()), "The file could not be renamed.");
			}
		});

		automation.AddTool({
			.Name = "move_file",
			.Title = "Move file",
			.Description =
				"Moves a folder or file of the assets into another folder, with its import settings, as "
				"rename_file does with names: what refers to it follows. Gives back the new asset path.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"path": { "type": "string", "minLength": 1, "description": "Asset path of the folder or file." },
					"folder": { "type": "string", "description": "Asset path of the folder it goes into. Empty is the asset directory." }
				},
				"required": [ "path", "folder" ],
				"additionalProperties": false
			})json"),
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				return PathResult(editor.MoveAsset(arguments.at("path").get<std::string>(), arguments.at("folder").get<std::string>()), "The file could not be moved.");
			}
		});

		automation.AddTool({
			.Name = "delete_file",
			.Title = "Delete file",
			.Description =
				"Deletes a file of the assets, or a folder with everything in it, for good: it cannot be undone. "
				"A scene whose file is deleted has none, and holds unsaved changes then.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({
				"type": "object",
				"properties": {
					"path": { "type": "string", "minLength": 1, "description": "Asset path of the folder or file." }
				},
				"required": [ "path" ],
				"additionalProperties": false
			})json"),
			.Destructive = true,
			.Call = [&automation, &editor](const Json& arguments)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				if (!editor.DeleteAsset(arguments.at("path").get<std::string>()))
					return McpToolResult::Error("The file could not be deleted.");
				return McpToolResult::Text("Deleted.");
			}
		});

		automation.AddTool({
			.Name = "refresh_files",
			.Title = "Refresh files",
			.Description =
				"Looks at the asset directory again, after other programs changed its files: loaded assets "
				"are loaded again when they are used next, and so are the scripts. Files that the tools of "
				"the editor write need no refresh.",
			.InputSchema = EditorAutomation::ParseSchema(R"json({ "type": "object", "additionalProperties": false })json"),
			.Call = [&automation, &editor](const Json&)
			{
				if (std::optional<McpToolResult> error = automation.RequireProject())
					return *error;
				AssetManager::Refresh();
				editor.ReloadScripts();
				return McpToolResult::Text("The editor looked at the assets again.");
			}
		});
	}

}
