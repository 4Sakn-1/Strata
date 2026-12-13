#include "Editor/Automation/EditorAutomation.h"

#include "Editor/Automation/EntityTools.h"
#include "Editor/Automation/FileTools.h"
#include "Editor/Automation/GameTools.h"
#include "Editor/Automation/ImageTools.h"
#include "Editor/Automation/InterfaceTools.h"
#include "Editor/Automation/LogTools.h"
#include "Editor/Automation/ProjectTools.h"
#include "Editor/Automation/ReferenceTools.h"
#include "Editor/Automation/SceneTools.h"
#include "Editor/EditorLayer.h"

#include <Strata/Core/Application.h>
#include <Strata/Core/Assert.h>
#include <Strata/Core/Buffer.h>
#include <Strata/Core/Log.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Renderer/Renderer.h>
#include <Strata/Utils/Base64.h>
#include <Strata/Utils/Json.h>

#include <cstdint>
#include <span>
#include <string>
#include <utility>

namespace Strata {

	namespace {

		// How the tools treat what is not saved, which the instructions begin with.
		constexpr const char* c_AloneInstructions =
			"Strata Editor makes 2D games for Windows, macOS and Linux. These tools drive the editor as a "
			"person would, but without asking: what a scene has not saved is dropped when another scene or "
			"project opens.\n";
		constexpr const char* c_SharedInstructions =
			"Strata Editor makes 2D games for Windows, macOS and Linux. These tools drive the editor that the "
			"user works with and sees, as a person would. Tools that would drop what the scene has not saved, "
			"or steps that undo took back, which can be the work of the user, refuse to: save the scene with "
			"save_scene first, or ask the user to save it or drop its changes. Whether to drop them is for the "
			"user to answer, also in the dialogs of the editor. Files that tools delete, move or write over stay "
			"so, whoever made them.\n";

		constexpr const char* c_Instructions =
			"\n"
			"- A project is a project file (.stproj) with an asset directory next to it. new_project makes "
			"one and open_project opens one; get_editor_state says what is open.\n"
			"- Assets are files named by their path below the asset directory, with forward slashes: "
			"\"Scripts/Player.py\", \"Textures/Ship.png\". list_files, read_file and write_file work with "
			"them; write_file takes text, or Base64 for other files.\n"
			"- A scene (.stscene) holds entities: the things of a game, each with components that say what "
			"it is, a Transform for where it is and others for what it draws, how it collides, what it "
			"sounds like and which script runs it. get_component_schemas describes them. list_entities, "
			"get_entities, create_entity and update_entity work with entities by their ids; the editor "
			"edits one scene at a time, and save_scene writes it into its file. The game starts with the "
			"scene that set_start_scene names.\n"
			"- Every change of the scene is a step of its history, which undo and redo go through. A change "
			"that cannot be made whole is not made at all, and the tool says why.\n"
			"- render_scene shows the scene as an image, as the game would; create_image makes images for "
			"sprites to draw.\n"
			"- Games are scripted in Python: a class derived from strata.Script at the top level of a file "
			"among the assets. get_scripting_api gives the whole module strata.\n"
			"- play_game plays the scene as the game does. The game moves on with the frames of the editor, "
			"which run_frames runs, giving it keys, mouse buttons, gamepads and text as a player would, and "
			"capture_game shows it; pause_game, step_game and stop_game do what the buttons of the editor "
			"do. A headless editor moves on only in the frames that tools run, and so does a game that "
			"play_game starts with 'wait_for_tools' in an editor with a window: test games so there.\n"
			"- get_project_settings and set_project_settings work with the settings of the project, and "
			"export_game makes a game of it to pass on to players.\n"
			"- capture_editor shows the editor as the user sees it. list_ui_items, click_ui_item and "
			"send_ui_input use its user interface as hands do, for what the other tools do not do.\n"
			"- get_log gives what the engine and the scripts logged. A script that raises logs its "
			"traceback and stops. Every tool also says what was logged at the level of warnings and above "
			"while it worked.";

		// What the editor logged at the level of warnings and above since @p before, the count of
		// messages when a tool began, for the agent that called the tool. Empty when nothing was.
		std::string DescribeLoggedSince(uint64_t before)
		{
			const LogExcerpt excerpt = Log::GetHistorySince(before);
			std::string logged;
			if (excerpt.Missing > 0)
				logged += "(messages logged first that the log no longer holds: " + std::to_string(excerpt.Missing) + ")\n";

			size_t listed = 0;
			size_t more = 0;
			for (const LogMessage& message : excerpt.Messages)
			{
				if (message.Level < LogLevel::Warn)
					continue;
				if (listed == EditorAutomation::MaxLoggedMessages)
				{
					more++;
					continue;
				}

				listed++;
				logged += message.Level == LogLevel::Warn ? "warning: " : "error: ";
				logged += message.Message;
				logged += '\n';
			}
			if (more > 0)
				logged += "(warnings and errors left out here, which get_log gives with the 'since' " + std::to_string(before) + " and the 'min_level' \"warning\": " + std::to_string(more) + ")\n";

			return logged.empty() ? logged : "Logged meanwhile:\n" + logged;
		}

		// The call of a tool, for the editor to know (see EditorLayer::BeginToolCall).
		class ToolCall
		{
		public:
			explicit ToolCall(EditorLayer& editor)
				: m_Editor(editor)
			{
				m_Editor.BeginToolCall();
			}

			~ToolCall()
			{
				m_Editor.EndToolCall();
			}

			ToolCall(const ToolCall&) = delete;
			ToolCall& operator=(const ToolCall&) = delete;
		private:
			EditorLayer& m_Editor;
		};

	}

	EditorAutomation::EditorAutomation(EditorLayer& editor, Sharing sharing)
		: m_Editor(editor), m_Sharing(sharing),
		m_Server({ "Strata Editor", STRATA_VERSION, std::string(sharing == Sharing::WithUser ? c_SharedInstructions : c_AloneInstructions) + c_Instructions })
	{
		ProjectTools::Add(*this);
		SceneTools::Add(*this);
		EntityTools::Add(*this);
		ImageTools::Add(*this);
		FileTools::Add(*this);
		ReferenceTools::Add(*this);
		LogTools::Add(*this);
		GameTools::Add(*this);
		InterfaceTools::Add(*this);
	}

	bool EditorAutomation::HandleMessage(std::string_view message, const std::function<bool(std::string_view response)>& send)
	{
		const std::optional<std::string> response = m_Server.HandleMessage(message);

		// What the tools rendered is released once the graphics device is done with it, as at
		// the end of every frame: an editor that serves an agent without a window runs none.
		Renderer::EndFrame();

		if (!response || send(*response))
			return true;

		ST_ERROR("The responses of the editor do not reach the agent any more");
		return false;
	}

	void EditorAutomation::AddTool(McpTool tool)
	{
		ST_VERIFY(tool.Call, "The tool '{0}' has no function", tool.Name);

		tool.Call = [&editor = m_Editor, call = std::move(tool.Call)](const Json& arguments)
		{
			const uint64_t before = Log::GetMessageCount();
			McpToolResult result;
			{
				// A game that waits for the tools moves on in the frames of the call alone.
				const ToolCall toolCall(editor);
				result = call(arguments);
			}

			std::string logged = DescribeLoggedSince(before);
			if (!logged.empty())
				result.Content.push_back({ McpContent::Type::Text, std::move(logged), {} });
			return result;
		};

		m_Server.AddTool(std::move(tool));
	}

	std::optional<McpToolResult> EditorAutomation::RequireProject() const
	{
		if (m_Editor.GetProject())
			return std::nullopt;

		return McpToolResult::Error("No project is open: open one with open_project or make one with new_project.");
	}

	std::optional<McpToolResult> EditorAutomation::RequireNothingUnsaved() const
	{
		const EditorScene* scene = m_Editor.GetScene();
		if (m_Sharing == Sharing::AgentAlone || !scene)
			return std::nullopt;

		if (scene->HasUnsavedChanges())
		{
			return McpToolResult::Error(
				"The scene '" + scene->GetName() + "' has changes that are not saved, which this tool would drop, and "
				"the user works with this editor too: save them with save_scene first, or ask the user to save them or "
				"drop them.");
		}
		if (scene->CanRedo())
		{
			return McpToolResult::Error(
				"The scene '" + scene->GetName() + "' has steps that undo took back, which this tool would drop, and the "
				"user works with this editor too: take them up again with redo and save the scene with save_scene, or "
				"ask the user whether they can go.");
		}
		return std::nullopt;
	}

	std::optional<McpToolResult> EditorAutomation::RequireNoQuestionForUser() const
	{
		if (m_Sharing == Sharing::AgentAlone || !m_Editor.IsAskingToDropChanges())
			return std::nullopt;

		return McpToolResult::Error(
			"The editor asks the user whether to drop the unsaved changes of the scene, which is for the user to "
			"answer: wait for the user, or save the scene with save_scene first next time.");
	}

	std::optional<McpToolResult> EditorAutomation::RequireFrames(std::optional<uint32_t> ran)
	{
		if (!Application::Get().IsMinimized())
			return std::nullopt;

		if (ran)
			return McpToolResult::Error(fmt::format("The window of the editor was minimized while the call ran its frames, and runs no more until it is restored. Frames that ran: {0}.", *ran));
		return McpToolResult::Error("The window of the editor is minimized, and runs no frames until it is restored.");
	}

	McpToolResult EditorAutomation::JsonResult(const Json& value)
	{
		return McpToolResult::Text(value.dump(-1, ' ', false, Json::error_handler_t::replace));
	}

	McpToolResult EditorAutomation::PictureResult(const Json& value, Framebuffer& framebuffer)
	{
		Image image = framebuffer.ReadPixels();
		if (!image)
			return McpToolResult::Error("The picture could not be read back from the graphics device.");

		uint8_t* pixels = image.GetData();
		for (size_t i = 3; i < image.GetDataSize(); i += 4)
			pixels[i] = 255;
		const Buffer png = image.EncodePNG();
		if (!png)
			return McpToolResult::Error("The picture could not be encoded as PNG.");

		McpToolResult result = JsonResult(value);
		McpContent picture;
		picture.ContentType = McpContent::Type::Image;
		picture.Data = Base64::Encode(std::span<const uint8_t>(png.Data(), (size_t)png.Size()));
		picture.MimeType = "image/png";
		result.Content.push_back(std::move(picture));
		return result;
	}

	Json EditorAutomation::ParseSchema(std::string_view text)
	{
		Json schema;
		std::string error;
		ST_VERIFY(JsonUtils::Parse(text, schema, error), "The schema of a tool is no JSON: {0}", error);
		return schema;
	}

}
