#include "Editor/Automation/AutomationTestUtils.h"

#include <Strata/Core/Application.h>
#include <Strata/Events/ApplicationEvent.h>
#include <Strata/Utils/Base64.h>

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <utility>

namespace Strata::Tests {

	namespace {

		std::string Join(const std::vector<std::string>& texts)
		{
			std::string joined;
			for (const std::string& text : texts)
				joined += "\n" + text;
			return joined;
		}

	}

	AgentSession::AgentSession(EditorAutomation& automation)
		: m_Automation(automation)
	{
		Json params;
		params["protocolVersion"] = "2025-11-25";
		params["capabilities"] = Json::object();
		params["clientInfo"]["name"] = "Strata Tests";
		params["clientInfo"]["version"] = STRATA_VERSION;
		const Json response = Request("initialize", params);
		REQUIRE(response.contains("result"));
	}

	Json AgentSession::Request(std::string_view method, const Json& params)
	{
		Json request;
		request["jsonrpc"] = "2.0";
		request["id"] = m_NextID++;
		request["method"] = std::string(method);
		request["params"] = params;

		std::vector<std::string> responses;
		m_Automation.HandleMessage(request.dump(), [&responses](std::string_view response)
		{
			responses.emplace_back(response);
			return true;
		});

		REQUIRE(responses.size() == 1);
		const Json response = ParseJson(responses[0]);
		REQUIRE(response.is_object());
		CHECK(response.value("id", Json()) == request["id"]);
		return response;
	}

	ToolResult AgentSession::Call(std::string_view name, const Json& arguments)
	{
		Json params;
		params["name"] = std::string(name);
		params["arguments"] = arguments;
		const Json response = Request("tools/call", params);
		INFO("The response is " << response.dump());
		REQUIRE(response.contains("result"));

		ToolResult result;
		result.Result = response["result"];
		result.IsError = result.Result.at("isError").get<bool>();
		for (const Json& content : result.Result.at("content"))
		{
			if (content.at("type") == "image")
			{
				std::optional<std::vector<uint8_t>> bytes = Base64::Decode(content.at("data").get<std::string>());
				REQUIRE(bytes);
				result.Images.push_back({ content.at("mimeType").get<std::string>(), std::move(*bytes) });
				continue;
			}

			REQUIRE(content.at("type") == "text");
			result.Texts.push_back(content.at("text").get<std::string>());
		}
		return result;
	}

	Json AgentSession::CallForJson(std::string_view name, const Json& arguments)
	{
		const ToolResult result = Call(name, arguments);
		INFO("The tool '" << name << "' gave back:" << Join(result.Texts));
		REQUIRE_FALSE(result.IsError);
		REQUIRE_FALSE(result.Texts.empty());
		return ParseJson(result.Texts[0]);
	}

	std::string AgentSession::CallForText(std::string_view name, const Json& arguments)
	{
		const ToolResult result = Call(name, arguments);
		INFO("The tool '" << name << "' gave back:" << Join(result.Texts));
		REQUIRE_FALSE(result.IsError);
		REQUIRE_FALSE(result.Texts.empty());
		return result.Texts[0];
	}

	std::string AgentSession::CallForError(std::string_view name, const Json& arguments)
	{
		const ToolResult result = Call(name, arguments);
		INFO("The tool '" << name << "' gave back:" << Join(result.Texts));
		REQUIRE(result.IsError);
		REQUIRE_FALSE(result.Texts.empty());
		return result.Texts[0];
	}

	AutomationFixture::AutomationFixture(const EditorSpecification& specification, const glm::uvec2& size, bool enableScripting)
		: EditorFixture(specification, size, enableScripting), m_Automation(CreateScope<EditorAutomation>(GetEditor()))
	{
		m_Session = CreateScope<AgentSession>(*m_Automation);
	}

	MinimizingLayer::MinimizingLayer()
		: Layer("MinimizingLayer")
	{
	}

	void MinimizingLayer::OnUpdate(Timestep)
	{
		if (m_Updates == 0 || --m_Updates > 0)
			return;

		WindowResizeEvent event(0, 0);
		Application::Get().OnEvent(event);
	}

	Json ParseJson(std::string_view text)
	{
		Json value;
		std::string error;
		INFO("The text is " << text);
		REQUIRE(JsonUtils::Parse(text, value, error));
		return value;
	}

	std::vector<Json> ParseMessages(std::string_view output)
	{
		std::vector<Json> messages;
		while (!output.empty())
		{
			const size_t end = output.find('\n');
			REQUIRE(end != std::string_view::npos);
			messages.push_back(ParseJson(output.substr(0, end)));
			output.remove_prefix(end + 1);
		}
		return messages;
	}

	const std::vector<std::string>& GetToolNames()
	{
		static const std::vector<std::string> s_Names = {
			"get_editor_state", "new_project", "open_project", "close_project", "get_project_settings", "set_project_settings", "export_game",
			"new_scene", "open_scene", "save_scene", "set_start_scene", "set_ambient_color", "undo", "redo",
			"get_component_schemas", "list_entities", "get_entities", "create_entity", "update_entity", "delete_entities", "duplicate_entity", "select_entity",
			"instantiate_prefab", "save_prefab",
			"render_scene", "create_image", "set_texture_settings",
			"list_files", "read_file", "write_file", "import_files", "create_folder", "rename_file", "move_file", "delete_file", "refresh_files",
			"get_scripting_api", "get_log",
			"play_game", "pause_game", "step_game", "stop_game", "run_frames", "capture_game",
			"capture_editor", "list_ui_items", "click_ui_item", "send_ui_input" };
		return s_Names;
	}

}
