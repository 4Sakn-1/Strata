#include "Editor/Automation/AutomationTestUtils.h"
#include "Editor/EditorTestUtils.h"
#include "TestUtils.h"

#include <Editor/Automation/EditorAutomation.h>
#include <Editor/EditorLayer.h>

#include <Strata/Core/Application.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Log.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Renderer/Renderer.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::EndsWith;
using Catch::Matchers::StartsWith;

namespace {

	// A tool for the tests of what follows the results of tools, which logs what @p log does.
	McpTool MakeLoggingTool(const std::string& name, std::function<void()> log)
	{
		return McpTool{
			.Name = name,
			.Title = "Logging tool",
			.Description = "Logs messages.",
			.InputSchema = ParseJson(R"json({ "type": "object", "additionalProperties": false })json"),
			.Call = [log = std::move(log)](const Json&)
			{
				log();
				return McpToolResult::Text("Logged.");
			}
		};
	}

}

TEST_CASE("The editor tells agents what it is and how its tools go together", "[editor][automation]")
{
	EditorFixture fixture;
	EditorAutomation automation(fixture.GetEditor());

	std::vector<std::string> responses;
	CHECK(automation.HandleMessage(R"json({ "jsonrpc": "2.0", "id": 1, "method": "initialize", "params": { "protocolVersion": "2025-06-18" } })json", [&responses](std::string_view response)
	{
		responses.emplace_back(response);
		return true;
	}));
	REQUIRE(responses.size() == 1);

	const Json result = ParseJson(responses[0]).at("result");
	CHECK(result.at("protocolVersion") == "2025-06-18");
	CHECK(result.at("serverInfo").at("name") == "Strata Editor");
	CHECK(result.at("serverInfo").at("version") == STRATA_VERSION);
	CHECK_THAT(result.at("instructions").get<std::string>(), ContainsSubstring("get_scripting_api"));
}

TEST_CASE("The editor offers its tools to agents", "[editor][automation]")
{
	AutomationFixture fixture;
	const Json tools = fixture.Request("tools/list").at("result").at("tools");

	std::vector<std::string> names;
	std::set<std::string> readOnly;
	std::set<std::string> destructive;
	for (const Json& tool : tools)
	{
		const std::string name = tool.at("name").get<std::string>();
		INFO("The tool is " << name);
		names.push_back(name);
		CHECK_FALSE(tool.at("title").get<std::string>().empty());
		CHECK_FALSE(tool.at("description").get<std::string>().empty());

		// Agents hear of every argument that a tool does not take.
		CHECK(tool.at("inputSchema").at("type") == "object");
		CHECK(tool.at("inputSchema").at("additionalProperties") == false);

		if (tool.at("annotations").at("readOnlyHint") == true)
			readOnly.insert(name);
		if (tool.at("annotations").at("destructiveHint") == true)
			destructive.insert(name);
	}

	CHECK(names == GetToolNames());
	CHECK(readOnly == std::set<std::string>{
		"get_editor_state", "get_project_settings", "get_component_schemas", "list_entities", "get_entities", "render_scene", "list_files", "read_file",
		"get_scripting_api", "get_log", "capture_game", "capture_editor", "list_ui_items" });
	// What cannot be had back: undo takes back changes of the scene, but not of files, the
	// project file, import settings and exported games included. Hands on the user interface
	// can do all that the user can.
	CHECK(destructive == std::set<std::string>{
		"new_project", "open_project", "close_project", "new_scene", "open_scene", "save_scene", "set_start_scene", "save_prefab",
		"create_image", "set_texture_settings", "write_file", "rename_file", "move_file", "delete_file", "set_project_settings", "export_game",
		"click_ui_item", "send_ui_input" });
}

TEST_CASE("What the graphics device is done with is released after every message", "[editor][automation]")
{
	AutomationFixture fixture;

	// A texture that the graphics device has used, and that only the test holds besides the
	// commands that used it.
	FramebufferSpecification specification;
	specification.Width = 4;
	specification.Height = 4;
	specification.DebugName = "Released after a message";
	Ref<Framebuffer> framebuffer = Framebuffer::Create(specification);
	REQUIRE(framebuffer);
	framebuffer->Clear({ 1.0f, 0.0f, 0.0f, 1.0f });
	const nvrhi::TextureHandle texture = framebuffer->GetColorAttachment();
	framebuffer.reset();
	Renderer::FlushAndWait();

	// How many hold the texture: AddRef gives the count with one more, Release the count
	// without it again.
	const auto countReferences = [&texture]
	{
		texture->AddRef();
		return texture->Release();
	};
	CHECK(countReferences() > 1);

	// No frame runs, as in an editor that serves an agent without a window.
	fixture.CallForJson("get_editor_state");
	CHECK(countReferences() == 1);
}

TEST_CASE("Tools say what the editor logged while they worked", "[editor][automation]")
{
	SECTION("Nothing above information")
	{
		AutomationFixture fixture;
		const ToolResult result = fixture.Call("get_editor_state");
		CHECK_FALSE(result.IsError);
		CHECK(result.Texts.size() == 1);
	}

	SECTION("Errors")
	{
		AutomationFixture fixture;
		const std::filesystem::path missing = CreateCleanDirectory("Automation-Logged-Error") / "Missing.stproj";
		Json arguments;
		arguments["project_file"] = FileSystem::ToString(missing);

		fixture.ExpectErrors(1);
		const ToolResult result = fixture.Call("open_project", arguments);
		CHECK(result.IsError);
		REQUIRE(result.Texts.size() == 2);
		CHECK(result.Texts[0] == "The project could not be opened.");
		CHECK_THAT(result.Texts[1], StartsWith("Logged meanwhile:\nerror: "));
		CHECK_THAT(result.Texts[1], ContainsSubstring("Missing.stproj"));
	}

	SECTION("Warnings")
	{
		// A project file with a size of the window that cannot be used, which takes its
		// default with a warning.
		const Ref<Project> project = CreateTestProject("Automation-Logged-Warning");
		const std::optional<std::string> text = FileSystem::ReadFileText(project->GetProjectFile());
		REQUIRE(text);
		Json root = ParseJson(*text);
		root["Window"]["Width"] = "wide";
		REQUIRE(FileSystem::WriteFileText(project->GetProjectFile(), root.dump(1, '\t')));

		AutomationFixture fixture;
		Json arguments;
		arguments["project_file"] = FileSystem::ToString(project->GetProjectFile());
		const ToolResult result = fixture.Call("open_project", arguments);
		CHECK_FALSE(result.IsError);
		REQUIRE(result.Texts.size() == 2);
		CHECK_THAT(result.Texts[1], StartsWith("Logged meanwhile:\nwarning: "));
		CHECK_THAT(result.Texts[1], ContainsSubstring("Width"));
		CHECK(result.Texts[1].ends_with("\n"));
	}

	SECTION("The first ones of many")
	{
		AutomationFixture fixture;
		fixture.GetAutomation().AddTool(MakeLoggingTool("log_many", []
		{
			for (size_t i = 0; i < EditorAutomation::MaxLoggedMessages + 3; i++)
				ST_WARN("Automation warning {0}", i);
		}));

		const ToolResult result = fixture.Call("log_many");
		REQUIRE(result.Texts.size() == 2);
		CHECK_THAT(result.Texts[1], StartsWith("Logged meanwhile:\nwarning: Automation warning 0\nwarning: Automation warning 1\n"));
		CHECK_THAT(result.Texts[1], ContainsSubstring("warning: Automation warning " + std::to_string(EditorAutomation::MaxLoggedMessages - 1) + "\n"));
		CHECK_THAT(result.Texts[1], !ContainsSubstring("Automation warning " + std::to_string(EditorAutomation::MaxLoggedMessages) + "\n"));
		CHECK_THAT(result.Texts[1], ContainsSubstring("(warnings and errors left out here, which get_log gives with the 'since' "));
		CHECK_THAT(result.Texts[1], EndsWith(" and the 'min_level' \"warning\": 3)\n"));
	}

	SECTION("What the log no longer holds")
	{
		AutomationFixture fixture;
		fixture.GetAutomation().AddTool(MakeLoggingTool("log_past_history", []
		{
			ST_WARN("Automation warning that the log forgets");
			for (size_t i = 0; i < LogSpecification().HistoryCapacity + 2; i++)
				ST_TRACE("Automation trace {0}", i);
		}));

		const ToolResult result = fixture.Call("log_past_history");
		REQUIRE(result.Texts.size() == 2);
		CHECK(result.Texts[1] == "Logged meanwhile:\n(messages logged first that the log no longer holds: 3)\n");
	}
}

TEST_CASE("The editor offers no tool that cannot be called", "[editor][automation]")
{
	AutomationFixture fixture;
	McpTool tool = MakeLoggingTool("no_call", [] {});
	tool.Call = nullptr;

	fixture.ExpectErrors(1);
	CHECK_THROWS_AS(fixture.GetAutomation().AddTool(std::move(tool)), AssertionException);
	const Json tools = fixture.Request("tools/list").at("result").at("tools");
	for (const Json& offered : tools)
		CHECK(offered.at("name") != "no_call");
}

TEST_CASE("The schemas of the tools of the editor are JSON", "[editor][automation]")
{
	const Json schema = EditorAutomation::ParseSchema(R"json({ "type": "object", "additionalProperties": false })json");
	CHECK(schema.at("type") == "object");

	const ScopedErrorCounter errors;
	CHECK_THROWS_AS(EditorAutomation::ParseSchema(R"json({ "type": )json"), AssertionException);
	CHECK(errors.GetErrorCount() == 1);
}

TEST_CASE("The editor says when its responses do not reach the agent", "[editor][automation]")
{
	AutomationFixture fixture;
	bool sent = false;
	const auto failingSend = [&sent](std::string_view)
	{
		sent = true;
		return false;
	};

	// Messages that take no response send nothing.
	CHECK(fixture.GetAutomation().HandleMessage(R"json({ "jsonrpc": "2.0", "method": "notifications/initialized" })json", failingSend));
	CHECK_FALSE(sent);

	// What becomes of the editor then is for the one that serves the agent to say.
	fixture.ExpectErrors(1);
	CHECK_FALSE(fixture.GetAutomation().HandleMessage(R"json({ "jsonrpc": "2.0", "id": 1, "method": "ping" })json", failingSend));
	CHECK(sent);
	CHECK(fixture.GetApplication().IsRunning());
}
