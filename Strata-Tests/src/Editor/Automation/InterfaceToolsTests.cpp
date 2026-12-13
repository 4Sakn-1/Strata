#include "Editor/Automation/AutomationTestUtils.h"
#include "Editor/EditorTestUtils.h"
#include "GraphicsTestUtils.h"
#include "ImGui/ImGuiTestUtils.h"
#include "TestUtils.h"

#include <Editor/Automation/EditorAutomation.h>
#include <Editor/Automation/GameTools.h>
#include <Editor/Automation/InterfaceTools.h>
#include <Editor/ContentBrowserPanel.h>
#include <Editor/EditorLayer.h>
#include <Editor/EditorScene.h>

#include <Strata/Core/Application.h>
#include <Strata/Core/Input.h>
#include <Strata/Core/KeyCodes.h>
#include <Strata/Core/MouseCodes.h>
#include <Strata/Events/ApplicationEvent.h>
#include <Strata/ImGui/ImGuiItemRecorder.h>
#include <Strata/ImGui/ImGuiLayer.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>

#include <glm/glm.hpp>
#include <imgui.h>
#include <imgui_internal.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// The key that the editor and ImGui read as Ctrl in shortcuts: Command on macOS.
#ifdef ST_PLATFORM_MACOS
	constexpr std::string_view c_CommandKey = "LEFT_SUPER";
#else
	constexpr std::string_view c_CommandKey = "LEFT_CONTROL";
#endif

	// The actions of send_ui_input that press @p key while the command key is held.
	Json PressWithCommand(std::string_view key)
	{
		Json actions = Json::array();
		actions.push_back({ { "key_down", c_CommandKey } });
		actions.push_back({ { "key_down", key } });
		actions.push_back({ { "key_up", key } });
		actions.push_back({ { "key_up", c_CommandKey } });
		return actions;
	}

	Json SendInput(AutomationFixture& fixture, const Json& actions)
	{
		Json arguments;
		arguments["actions"] = actions;
		return fixture.CallForJson("send_ui_input", arguments);
	}

	std::string SendInputForError(AutomationFixture& fixture, const std::string& actions)
	{
		Json arguments;
		arguments["actions"] = ParseJson(actions);
		return fixture.CallForError("send_ui_input", arguments);
	}

	// The item of a listing of list_ui_items whose label is @p label, or null.
	const Json* FindListed(const Json& listing, std::string_view label)
	{
		for (const Json& item : listing.at("items"))
		{
			if (item.at("label").get_ref<const std::string&>() == label)
				return &item;
		}
		return nullptr;
	}

	Json DescribeRect(const ImGuiItem& item)
	{
		return Json::array({ JsonUtils::FromFloat(item.Min.x), JsonUtils::FromFloat(item.Min.y),
			JsonUtils::FromFloat(item.Max.x - item.Min.x), JsonUtils::FromFloat(item.Max.y - item.Min.y) });
	}

	// A window of the size of a few rows that lists 40 rows of a tree, "Row 0" to "Row 39",
	// and counts the clicks of each. ImGui reports rows of trees that are scrolled out of
	// sight, unlike most items.
	void PushLongList(AutomationFixture& fixture, std::vector<int>& clicks)
	{
		clicks.assign(40, 0);
		fixture.GetApplication().PushLayer(new InterfaceLayer([&clicks]
		{
			ImGui::SetNextWindowPos(ImVec2(980.0f, 520.0f));
			ImGui::SetNextWindowSize(ImVec2(280.0f, 180.0f));
			ImGui::Begin("Long List", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking);
			for (size_t i = 0; i < clicks.size(); i++)
			{
				ImGui::TreeNodeEx(("Row " + std::to_string(i)).c_str(), ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen);
				if (ImGui::IsItemClicked())
					clicks[i]++;
			}
			ImGui::End();
		}));
		fixture.RunFrames(2);
	}

}

TEST_CASE("Agents see the editor as the user does", "[editor][automation][interface]")
{
	const Ref<Project> project = CreateTestProject("Automation-Interface-Capture");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	const uint64_t frameCount = fixture.GetApplication().GetFrameCount();

	const ToolResult result = fixture.Call("capture_editor");
	REQUIRE_FALSE(result.IsError);
	REQUIRE(result.Texts.size() == 1);
	REQUIRE(result.Images.size() == 1);
	CHECK(ParseJson(result.Texts[0]) == ParseJson(R"json({ "width": 1280, "height": 720 })json"));
	CHECK(result.Images[0].MimeType == "image/png");
	const Image picture = Image::Decode(result.Images[0].Bytes, "capture_editor");
	REQUIRE(picture);

	// The pixels that the user interface drew in the last frame, wholly opaque.
	const Image drawn = fixture.GetImGuiLayer().GetFramebuffer()->ReadPixels();
	REQUIRE(drawn);
	REQUIRE(picture.GetWidth() == drawn.GetWidth());
	REQUIRE(picture.GetHeight() == drawn.GetHeight());
	uint64_t different = 0;
	for (uint32_t y = 0; y < drawn.GetHeight(); y++)
	{
		for (uint32_t x = 0; x < drawn.GetWidth(); x++)
		{
			const glm::u8vec4 color = drawn.GetPixel(x, y);
			if (picture.GetPixel(x, y) != glm::u8vec4(color.r, color.g, color.b, 255))
				different++;
		}
	}
	CHECK(different == 0);

	// Seeing runs no frame.
	CHECK(fixture.GetApplication().GetFrameCount() == frameCount);
}

TEST_CASE("Agents find the items of the user interface", "[editor][automation][interface]")
{
	const Ref<Project> project = CreateTestProject("Automation-Interface-Items");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });

	// The rows of the hierarchy are items of its window.
	const Json listing = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "window": "Hierarchy" })json"));
	REQUIRE(listing.at("items").size() >= 2);
	for (const Json& item : listing.at("items"))
		CHECK(item.at("window") == "Hierarchy");
	CHECK(listing.at("total") == listing.at("items").size());
	CHECK(listing.at("next_offset").is_null());
	const Json* row = FindListed(listing, "Main Camera");
	REQUIRE(row);
	CHECK(row->at("text") == "Main Camera");
	CHECK(row->at("visible") == true);
	CHECK(row->at("hovered") == false);
	CHECK(row->at("rect") == DescribeRect(fixture.GetItem("Main Camera", "Hierarchy")));
	// A row without children opens nothing.
	CHECK_FALSE(row->contains("open"));
	CHECK_FALSE(row->contains("checked"));

	// What labels hold, whatever the case of the letters; and the rest of a list that goes
	// on.
	const Json found = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "contains": "MAIN cam" })json"));
	REQUIRE(found.at("total") >= 1);
	for (const Json& item : found.at("items"))
		CHECK(item.at("label").get<std::string>().find("Main Camera") != std::string::npos);
	const Json all = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "limit": 500 })json"));
	REQUIRE(all.at("total") > 3);
	REQUIRE(all.at("total") <= InterfaceTools::MaxListedItems);
	Json part = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "limit": 2 })json"));
	CHECK(part.at("items") == Json::array({ all.at("items").at(0), all.at("items").at(1) }));
	CHECK(part.at("total") == all.at("total"));
	CHECK(part.at("next_offset") == 2);
	part = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "offset": 2, "limit": 1 })json"));
	CHECK(part.at("items") == Json::array({ all.at("items").at(2) }));
	CHECK(part.at("next_offset") == 3);
	part = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "offset": 100000 })json"));
	CHECK(part.at("items").empty());
	CHECK(part.at("next_offset").is_null());
	part = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "offset": 18446744073709551615, "limit": 500 })json"));
	CHECK(part.at("items").empty());
	CHECK(part.at("next_offset").is_null());

	// A window that shows no name is named by all of it, as the main menu bar is.
	const Json bar = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "window": "##MainMenuBar" })json"));
	const Json* file = FindListed(bar, "File");
	REQUIRE(file);
	CHECK(file->at("window") == "##MainMenuBar");

	// Menus say whether they are open, and are named by what they show as their windows; menu
	// items say whether they are checked. A click gives back the item as it left it.
	const Json opened = fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "View" })json"));
	CHECK(opened.at("item").at("label") == "View");
	CHECK(opened.at("item").at("open") == true);
	const Json menus = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "contains": "view" })json"));
	const Json* menu = FindListed(menus, "View");
	REQUIRE(menu);
	CHECK(menu->at("open") == true);
	const Json view = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "window": "View" })json"));
	const Json* hierarchy = FindListed(view, "Hierarchy");
	REQUIRE(hierarchy);
	CHECK(hierarchy->at("checked") == true);
	CHECK_FALSE(hierarchy->contains("open"));

	// A click on an item of a menu closes the menu, and the item is gone with it.
	const Json clicked = fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Hierarchy", "window": "View" })json"));
	CHECK(clicked.at("item").is_null());
	CHECK(fixture.CallForJson("list_ui_items", ParseJson(R"json({ "window": "Hierarchy" })json")).at("total") == 0);
	// The item that the mouse is over.
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "View" })json"));
	const Json reopened = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "window": "View" })json"));
	const Json* unchecked = FindListed(reopened, "Hierarchy");
	REQUIRE(unchecked);
	CHECK(unchecked->at("checked") == false);
	CHECK(unchecked->at("hovered") == false);
	const ImGuiItem& item = fixture.GetItem("Hierarchy", "View");
	const glm::vec2 center = item.GetVisibleCenter();
	Json move;
	move["actions"] = Json::array({ { { "move", Json::array({ center.x, center.y }) } } });
	fixture.CallForJson("send_ui_input", move);
	const Json pointed = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "window": "View" })json"));
	const Json* hovered = FindListed(pointed, "Hierarchy");
	REQUIRE(hovered);
	CHECK(hovered->at("hovered") == true);

	CHECK(fixture.CallForError("list_ui_items", ParseJson(R"json({ "limit": 501 })json")) == "The arguments do not fit the tool 'list_ui_items': 'limit' can be at most 500.");
	static_assert(InterfaceTools::MaxListedItems == 500);
}

TEST_CASE("Agents click the items of the user interface as hands do", "[editor][automation][interface]")
{
	const Ref<Project> project = CreateTestProject("Automation-Interface-Click");
	std::error_code error;
	REQUIRE(std::filesystem::create_directories(project->GetAssetDirectory() / "Textures", error));
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	EditorLayer& editor = fixture.GetEditor();

	// A click selects, and takes frames of its own: to the item, down, up, and the one that
	// shows what it did.
	const uint64_t frameCount = fixture.GetApplication().GetFrameCount();
	Json result = fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Main Camera", "window": "Hierarchy" })json"));
	CHECK(fixture.GetSelectedName() == "Main Camera");
	CHECK(result.at("item").at("label") == "Main Camera");
	CHECK(result.at("item").at("window") == "Hierarchy");
	CHECK(result.at("frames") >= 4);
	CHECK(fixture.GetApplication().GetFrameCount() == frameCount + result.at("frames").get<uint64_t>());

	// The right button opens the menu of the entity, whose items are clicked in turn.
	const size_t entityCount = fixture.GetScene().GetScene()->GetEntityCount();
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Main Camera", "window": "Hierarchy", "button": "RIGHT" })json"));
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Duplicate" })json"));
	CHECK(fixture.GetScene().GetScene()->GetEntityCount() == entityCount + 1);
	CHECK(fixture.GetScene().CanUndo());

	// A click selects a folder, two quick ones open it; a click before is no part of them.
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Textures", "window": "Content" })json"));
	CHECK(editor.GetContentBrowser().GetSelection() == "Textures");
	CHECK(editor.GetContentBrowser().GetFolder().empty());
	result = fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Textures", "window": "Content" })json"));
	CHECK(editor.GetContentBrowser().GetFolder().empty());
	CHECK(result.at("frames") > 4);
	result = fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Textures", "window": "Content", "double": true })json"));
	CHECK(editor.GetContentBrowser().GetFolder() == "Textures");
	CHECK(result.at("frames") >= 6);

	// What there is not, and what is out of sight.
	CHECK(fixture.CallForError("click_ui_item", ParseJson(R"json({ "item": "Nothing Such" })json"))
		== "No item of the user interface shows 'Nothing Such': list_ui_items lists those there are, and send_ui_input scrolls windows to bring others into sight.");
	CHECK(fixture.CallForError("click_ui_item", ParseJson(R"json({ "item": "Main Camera", "window": "Properties" })json"))
		== "No item of the window 'Properties' shows 'Main Camera': list_ui_items lists those there are, and send_ui_input scrolls windows to bring others into sight.");
	CHECK(fixture.CallForError("click_ui_item", ParseJson(R"json({ "item": "Main Camera", "button": "BUTTON_4" })json")).starts_with("The arguments do not fit the tool 'click_ui_item': 'button' "));
	std::vector<int> clicks;
	PushLongList(fixture, clicks);
	const Json rows = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "window": "Long List" })json"));
	const Json* lastRow = FindListed(rows, "Row 39");
	REQUIRE(lastRow);
	CHECK(lastRow->at("visible") == false);
	CHECK(fixture.CallForError("click_ui_item", ParseJson(R"json({ "item": "Row 39" })json")) == "The item 'Row 39' is out of sight, scrolled away in its window: send_ui_input scrolls the window first.");

	// The wheel brings it into sight.
	result = fixture.CallForJson("send_ui_input", ParseJson(R"json({ "actions": [ { "move": [1100, 600] }, { "scroll": [0, -20] } ] })json"));
	CHECK(result.at("frames") == 3);
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Row 39" })json"));
	CHECK(clicks[39] == 1);
}

TEST_CASE("Agents see what their input did once the user interface stands still", "[editor][automation][interface]")
{
	const Ref<Project> project = CreateTestProject("Automation-Interface-Settle");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });

	// A button that opens a window a frame later, in the middle of where it is put, which
	// ImGui measures in a frame before it shows it, and a window that moves in every frame.
	bool open = false;
	bool moving = false;
	int inside = 0;
	float offset = 0.0f;
	fixture.GetApplication().PushLayer(new InterfaceLayer([&]
	{
		if (open)
		{
			ImGui::SetNextWindowPos(ImVec2(1000.0f, 300.0f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
			ImGui::Begin("Opened", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking);
			if (ImGui::Button("Inside", ImVec2(120.0f, 40.0f)))
				inside++;
			ImGui::End();
		}

		ImGui::SetNextWindowPos(ImVec2(900.0f, 100.0f));
		ImGui::SetNextWindowSize(ImVec2(200.0f, 100.0f));
		ImGui::Begin("Opener", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking);
		if (ImGui::Button("Open"))
			open = true;
		ImGui::End();

		if (moving)
		{
			offset += 1.0f;
			ImGui::SetNextWindowPos(ImVec2(900.0f + offset, 450.0f));
			ImGui::SetNextWindowSize(ImVec2(200.0f, 100.0f));
			ImGui::Begin("Moving", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking);
			ImGui::Button("Along");
			ImGui::End();
		}
	}));
	fixture.RunFrames(2);

	// The click runs frames until the window that it opened stands still, which can be
	// clicked at once.
	Json result = fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Open" })json"));
	CHECK(result.at("frames") > 4);
	const Json opened = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "window": "Opened" })json"));
	const Json* button = FindListed(opened, "Inside");
	REQUIRE(button);
	CHECK(button->at("visible") == true);
	CHECK(button->at("rect") == DescribeRect(fixture.GetItem("Inside", "Opened")));
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Inside" })json"));
	CHECK(inside == 1);

	// Input runs those frames too, up to the most there are.
	moving = true;
	result = fixture.CallForJson("send_ui_input", ParseJson(R"json({ "actions": [ { "wait": 1 } ] })json"));
	CHECK(result.at("frames") == 1 + InterfaceTools::MaxSettleFrames);
}

TEST_CASE("Agents give the user interface the keyboard and the mouse as hands do", "[editor][automation][interface]")
{
	const Ref<Project> project = CreateTestProject("Automation-Interface-Input");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });

	// A name is typed into its field, which takes it when Enter is pressed.
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Main Camera", "window": "Hierarchy" })json"));
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "##Name", "window": "Properties" })json"));
	Json actions = PressWithCommand("A");
	actions.push_back(ParseJson(R"json({ "type": "Player" })json"));
	actions.push_back(ParseJson(R"json({ "key_down": "ENTER" })json"));
	actions.push_back(ParseJson(R"json({ "key_up": "ENTER" })json"));
	Json result = SendInput(fixture, actions);
	CHECK(result.at("frames") == actions.size() + 1);
	CHECK(fixture.GetSelectedName() == "Player");

	// Shortcuts of the editor act as they do for the user.
	SendInput(fixture, PressWithCommand("Z"));
	CHECK(fixture.GetSelectedName() == "Main Camera");

	// Frames go by without input as well.
	const uint64_t frameCount = fixture.GetApplication().GetFrameCount();
	result = fixture.CallForJson("send_ui_input", ParseJson(R"json({ "actions": [ { "wait": 5 }, { "move": [10, 10] } ] })json"));
	CHECK(result.at("frames") == 7);
	CHECK(fixture.GetApplication().GetFrameCount() == frameCount + 7);

	// Actions that cannot be carried out whole are not carried out at all.
	CHECK(SendInputForError(fixture, R"json([ { "key_down": "A", "key_up": "A" } ])json") == "'actions[0]' has 2 members, where each action has one, such as { \"key_down\": \"S\" }.");
	CHECK(SendInputForError(fixture, R"json([ {} ])json") == "'actions[0]' has 0 members, where each action has one, such as { \"key_down\": \"S\" }.");
	CHECK(SendInputForError(fixture, R"json([ { "key_down": "Ctrl" } ])json") == "'actions[0].key_down' is 'Ctrl', which names no key: keys have the names of strata.Key, such as 'A', 'SPACE', 'LEFT' or 'LEFT_CONTROL'.");
	CHECK(SendInputForError(fixture, R"json([ { "key_down": "A" }, { "key_down": "A" }, { "key_up": "A" } ])json") == "'actions[1]' presses 'A', which is down already.");
	CHECK(SendInputForError(fixture, R"json([ { "key_up": "A" } ])json") == "'actions[0]' lets go of 'A', which no action before it pressed.");
	CHECK(SendInputForError(fixture, R"json([ { "mouse_down": "LEFT" }, { "key_down": "B" }, { "key_up": "B" } ])json") == "'LEFT' is pressed and never let go: a later action has to let go of it.");
	CHECK(SendInputForError(fixture, R"json([ { "key_down": "B" }, { "mouse_down": "LEFT" }, { "mouse_up": "LEFT" } ])json") == "'B' is pressed and never let go: a later action has to let go of it.");
	CHECK(SendInputForError(fixture, R"json([ { "move": [100001, 0] } ])json") == "The arguments do not fit the tool 'send_ui_input': 'actions[0].move[0]' can be at most 100000.");
	CHECK(SendInputForError(fixture, R"json([ { "scroll": [0, -1001] } ])json") == "The arguments do not fit the tool 'send_ui_input': 'actions[0].scroll[1]' has to be at least -1000.");
	CHECK(SendInputForError(fixture, R"json([ { "wait": 3000 }, { "wait": 591 } ])json")
		== "The actions take 3591 frames, and those that show what they did up to 10 more: more than the 3600 that a call runs.");
	CHECK(SendInputForError(fixture, R"json([ { "wait": 3591 } ])json") == "The arguments do not fit the tool 'send_ui_input': 'actions[0].wait' can be at most 3590.");
	static_assert(InterfaceTools::MaxSettleFrames == 10);
	CHECK(SendInputForError(fixture, R"json([ { "mouse_down": "Left" }, { "mouse_up": "Left" } ])json").starts_with("The arguments do not fit the tool 'send_ui_input': 'actions[0].mouse_down' "));
	CHECK(SendInputForError(fixture, R"json([])json") == "The arguments do not fit the tool 'send_ui_input': 'actions' has to hold at least 1 item.");
	CHECK(fixture.GetApplication().GetFrameCount() == frameCount + 7);
	static_assert(GameTools::MaxFrames == 3600);

	// The farthest the mouse goes and the wheels turn.
	CHECK(SendInput(fixture, ParseJson(R"json([ { "move": [-100000, 100000] }, { "scroll": [-1000, 1000] }, { "move": [10, 10] } ])json")).at("frames") == 4);
	static_assert(InterfaceTools::MaxPosition == 100000.0f);
	static_assert(InterfaceTools::MaxScroll == 1000.0f);

	// The most frames that the actions of a call take, which leave room for those that show
	// what they did.
	CHECK(fixture.CallForJson("send_ui_input", ParseJson(R"json({ "actions": [ { "wait": 3000 }, { "wait": 590 } ] })json")).at("frames") == 3591);
}

TEST_CASE("Agents see the user interface once it is drawn, and its items while they are recorded", "[editor][automation][interface]")
{
	GraphicsFixture graphics(GetHeadlessSpecification("InterfaceToolsTests"));
	Application& application = graphics.GetApplication();
	ImGuiLayer* imGuiLayer = new ImGuiLayer();
	application.PushOverlay(imGuiLayer);
	EditorLayer* editor = new EditorLayer(*imGuiLayer, EditorSpecification{});
	application.PushLayer(editor);
	REQUIRE(application.GetFrameCount() == 0);

	EditorAutomation automation(*editor);
	AgentSession session(automation);
	CHECK(session.CallForError("capture_editor") == "The editor has not been drawn yet: run_frames draws it.");
	CHECK(session.CallForError("list_ui_items") == "The editor has not been drawn yet: run_frames draws it.");
	CHECK(session.CallForError("click_ui_item", ParseJson(R"json({ "item": "File" })json")) == "The editor has not been drawn yet: run_frames draws it.");

	// As it says, whether a project is open or not.
	CHECK(session.CallForJson("run_frames").at("frames") == 1);
	CHECK(session.Call("capture_editor").Images.size() == 1);

	// Input goes in as well.
	CHECK(session.CallForJson("send_ui_input", ParseJson(R"json({ "actions": [ { "move": [10, 10] } ] })json")).at("frames") == 2);
	CHECK(session.CallForError("list_ui_items") == "The editor does not record the items of its user interface, which it does while it serves agents (--mcp).");
	CHECK(session.CallForError("click_ui_item", ParseJson(R"json({ "item": "File" })json")) == "The editor does not record the items of its user interface, which it does while it serves agents (--mcp).");
}

TEST_CASE("An editor without graphics has no user interface for agents", "[editor][automation][interface]")
{
	const Ref<Project> project = CreateTestProject("Automation-Interface-No-Graphics");

	ApplicationSpecification specification;
	specification.Name = "InterfaceToolsTests";
	specification.Headless = true;
	specification.EnableGraphics = false;
	specification.EnableScripting = false;
	specification.FixedTimestep = 1.0f / 60.0f;

	const ScopedErrorCounter errors;
	{
		Application application(specification);
		ImGuiLayerSpecification imGuiSpecification;
		imGuiSpecification.RecordItems = true;
		ImGuiLayer* imGuiLayer = new ImGuiLayer(imGuiSpecification);
		application.PushOverlay(imGuiLayer);
		EditorLayer* editor = new EditorLayer(*imGuiLayer, EditorSpecification{ project->GetProjectFile() });
		application.PushLayer(editor);
		application.RunFrame();
		REQUIRE(editor->GetProject());

		EditorAutomation automation(*editor);
		AgentSession session(automation);
		const std::string expected = "The editor has no graphics device to draw with, and so no user interface.";
		CHECK(session.CallForError("capture_editor") == expected);
		CHECK(session.CallForError("list_ui_items") == expected);
		CHECK(session.CallForError("click_ui_item", ParseJson(R"json({ "item": "File" })json")) == expected);
		CHECK(session.CallForError("send_ui_input", ParseJson(R"json({ "actions": [ { "wait": 1 } ] })json")) == expected);
	}
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Agents click only items that no other window covers", "[editor][automation][interface]")
{
	const Ref<Project> project = CreateTestProject("Automation-Interface-Covered");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });

	// A window over the middle of a button of another, with a button that has a context menu,
	// one that is disabled and one that opens a popup, and a dialog when it is asked for. The
	// context menu opens away from the buttons, which a popup that opens at the mouse would
	// cover with its corner.
	int covered = 0;
	int front = 0;
	int marked = 0;
	int inert = 0;
	int picked = 0;
	int answered = 0;
	bool ask = false;
	fixture.GetApplication().PushLayer(new InterfaceLayer([&]
	{
		ImGui::SetNextWindowPos(ImVec2(400.0f, 200.0f));
		ImGui::SetNextWindowSize(ImVec2(300.0f, 150.0f));
		ImGui::Begin("Under", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking);
		if (ImGui::Button("Covered", ImVec2(260.0f, 80.0f)))
			covered++;
		ImGui::End();

		ImGui::SetNextWindowPos(ImVec2(500.0f, 250.0f));
		ImGui::SetNextWindowSize(ImVec2(300.0f, 150.0f));
		ImGui::Begin("Over", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking);
		if (ImGui::Button("Front"))
			front++;
		ImGui::SetNextWindowPos(ImVec2(850.0f, 250.0f));
		if (ImGui::BeginPopupContextItem("Front Menu"))
		{
			if (ImGui::MenuItem("Mark"))
				marked++;
			ImGui::EndPopup();
		}
		ImGui::BeginDisabled();
		if (ImGui::Button("Inert"))
			inert++;
		ImGui::EndDisabled();
		if (ImGui::Button("Choose"))
			ImGui::OpenPopup("Choices");
		if (ImGui::BeginPopup("Choices"))
		{
			if (ImGui::MenuItem("Pick"))
				picked++;
			ImGui::EndPopup();
		}
		ImGui::End();

		if (ask)
			ImGui::OpenPopup("Sure?");
		ask = false;
		ImGui::SetNextWindowPos(ImVec2(100.0f, 100.0f));
		if (ImGui::BeginPopupModal("Sure?", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
		{
			if (ImGui::Button("Yes"))
			{
				answered++;
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
	}));
	fixture.RunFrames(2);

	// The window in front would take the click: nothing is pressed.
	const ImGuiItem& button = fixture.GetItem("Covered", "Under");
	CHECK(button.IsVisible());
	CHECK(fixture.CallForError("click_ui_item", ParseJson(R"json({ "item": "Covered" })json"))
		== "The item 'Covered' is covered by the window 'Over', which would take the click: list_ui_items lists what that window holds.");
	fixture.RunFrames(2);
	CHECK(covered == 0);
	CHECK(front == 0);
	// The mouse is within it all the same, which the item says.
	const Json under = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "window": "Under" })json"));
	const Json* listed = FindListed(under, "Covered");
	REQUIRE(listed);
	CHECK(listed->at("hovered") == true);
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Front" })json"));
	CHECK(front == 1);

	// While a dialog waits for an answer, only the dialog takes clicks.
	ask = true;
	fixture.RunFrames(2);
	CHECK(fixture.CallForError("click_ui_item", ParseJson(R"json({ "item": "Front" })json"))
		== "The item 'Front' cannot be clicked while the dialog 'Sure?' waits for an answer: list_ui_items lists what the dialog holds.");
	fixture.RunFrames(2);
	CHECK(front == 1);
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Yes", "window": "Sure?" })json"));
	CHECK(answered == 1);
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Front" })json"));
	CHECK(front == 2);

	// A disabled item takes no clicks, which its listing says.
	const uint64_t frameCount = fixture.GetApplication().GetFrameCount();
	CHECK(fixture.CallForError("click_ui_item", ParseJson(R"json({ "item": "Inert" })json"))
		== "The item 'Inert' is disabled: it takes no clicks while what it does cannot be done.");
	CHECK(fixture.GetApplication().GetFrameCount() == frameCount);
	const Json over = fixture.CallForJson("list_ui_items", ParseJson(R"json({ "window": "Over" })json"));
	const Json* listedInert = FindListed(over, "Inert");
	const Json* listedFront = FindListed(over, "Front");
	REQUIRE(listedInert);
	REQUIRE(listedFront);
	CHECK(listedInert->at("disabled") == true);
	CHECK_FALSE(listedFront->contains("disabled"));

	// While a popup is open, a click away from it would only close it: the tool says so and
	// clicks nothing. A click in the popup chooses, and the key Escape closes it.
	const ImGuiContext& context = *fixture.GetEditor().GetImGuiLayer().GetContext();
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Choose" })json"));
	REQUIRE(context.OpenPopupStack.Size == 1);
	const std::string popup = context.OpenPopupStack[0].Window->Name;
	const std::string blocked = "The item 'Front' cannot be clicked while the popup '" + popup + "' is open, as a click away from a menu, a list or another popup "
		"only closes it: click_ui_item on an item of '" + popup + "' chooses it, and send_ui_input with key_down and key_up ESCAPE closes it.";
	CHECK(fixture.CallForError("click_ui_item", ParseJson(R"json({ "item": "Front" })json")) == blocked);
	fixture.RunFrames(2);
	CHECK(front == 2);
	CHECK(context.OpenPopupStack.Size == 1);
	const Json chosen = fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Pick" })json"));
	CHECK(chosen.at("item").is_null());
	CHECK(picked == 1);
	CHECK(context.OpenPopupStack.Size == 0);

	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Choose" })json"));
	REQUIRE(context.OpenPopupStack.Size == 1);
	fixture.CallForJson("send_ui_input", ParseJson(R"json({ "actions": [ { "key_down": "ESCAPE" }, { "key_up": "ESCAPE" } ] })json"));
	CHECK(context.OpenPopupStack.Size == 0);
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Front" })json"));
	CHECK(front == 3);

	// A window takes the click all the same, which closes the popup and brings the window
	// to the front, as a click does.
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Choose" })json"));
	REQUIRE(context.OpenPopupStack.Size == 1);
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Over", "window": "Over" })json"));
	CHECK(context.OpenPopupStack.Size == 0);
	CHECK(context.NavWindow == context.HoveredWindow);
	CHECK(front == 3);

	// The right button closes the popup as it goes down, and reaches the items that act on it
	// going up, as one that opens a context menu does. The middle button does nothing there,
	// on a window too, and the tool says so.
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Choose" })json"));
	REQUIRE(context.OpenPopupStack.Size == 1);
	const ImGuiID choices = context.OpenPopupStack[0].PopupId;
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Front", "button": "RIGHT" })json"));
	REQUIRE(context.OpenPopupStack.Size == 1);
	CHECK(context.OpenPopupStack[0].PopupId != choices);
	CHECK(front == 3);
	const std::string menu = context.OpenPopupStack[0].Window->Name;
	const std::string middle = "' cannot be clicked with the middle button while the popup '" + menu + "' is open, which keeps that button from the "
		"items of other windows and stays open: send_ui_input with key_down and key_up ESCAPE closes it.";
	CHECK(fixture.CallForError("click_ui_item", ParseJson(R"json({ "item": "Front", "button": "MIDDLE" })json")) == "The item 'Front" + middle);
	CHECK(fixture.CallForError("click_ui_item", ParseJson(R"json({ "item": "Over", "window": "Over", "button": "MIDDLE" })json")) == "The item 'Over" + middle);
	REQUIRE(context.OpenPopupStack.Size == 1);
	CHECK(context.OpenPopupStack[0].Window->Name == menu);
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Mark" })json"));
	CHECK(marked == 1);
	CHECK(context.OpenPopupStack.Size == 0);

	// A right click on a window closes the popup too.
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Choose" })json"));
	REQUIRE(context.OpenPopupStack.Size == 1);
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Over", "window": "Over", "button": "RIGHT" })json"));
	CHECK(context.OpenPopupStack.Size == 0);
	CHECK(front == 3);
	CHECK(marked == 1);

	// The items of the menu bar that a menu opened from take clicks while it is open, as
	// ImGui lets them, though no other window does: a click on another menu opens that one.
	fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "File", "window": "##MainMenuBar" })json"));
	REQUIRE(context.OpenPopupStack.Size == 1);
	CHECK(fixture.CallForError("click_ui_item", ParseJson(R"json({ "item": "Front" })json")).starts_with("The item 'Front' cannot be clicked while the popup 'File' is open"));
	const Json edit = fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Edit", "window": "##MainMenuBar" })json"));
	CHECK(edit.at("item").at("open") == true);
	REQUIRE(context.OpenPopupStack.Size == 1);
	CHECK(std::string_view(context.OpenPopupStack[0].Window->Name).starts_with("Edit###"));
	CHECK(front == 3);
}

TEST_CASE("The tools of the user interface run no frames while the window of the editor is minimized", "[editor][automation][interface]")
{
	const Ref<Project> project = CreateTestProject("Automation-Interface-Minimized");
	AutomationFixture fixture(EditorSpecification{ project->GetProjectFile() });
	Application& application = fixture.GetApplication();
	const glm::uvec2 size = application.GetDrawingSize();
	REQUIRE(fixture.GetSelectedName() == "nothing");

	WindowResizeEvent minimized(0, 0);
	application.OnEvent(minimized);
	REQUIRE(application.IsMinimized());
	const uint64_t frameCount = application.GetFrameCount();
	const std::string expected = "The window of the editor is minimized, and runs no frames until it is restored.";
	CHECK(fixture.CallForError("click_ui_item", ParseJson(R"json({ "item": "Main Camera", "window": "Hierarchy" })json")) == expected);
	CHECK(fixture.CallForError("send_ui_input", ParseJson(R"json({ "actions": [ { "move": [10, 10] }, { "wait": 1 } ] })json")) == expected);
	CHECK(application.GetFrameCount() == frameCount);

	// Nothing of it acts once the window is restored.
	WindowResizeEvent restored(size.x, size.y);
	application.OnEvent(restored);
	REQUIRE_FALSE(application.IsMinimized());
	fixture.RunFrames(3);
	CHECK(fixture.GetSelectedName() == "nothing");

	// A window minimized while the input goes in stops it, which the agent hears of.
	application.SubmitToMainThread([&application]
	{
		WindowResizeEvent event(0, 0);
		application.OnEvent(event);
	});
	CHECK(fixture.CallForError("send_ui_input", ParseJson(R"json({ "actions": [ { "wait": 5 } ] })json"))
		== "The window of the editor was minimized while the call ran its frames, and runs no more until it is restored. Frames that ran: 1.");
	application.OnEvent(restored);
	CHECK(fixture.CallForJson("send_ui_input", ParseJson(R"json({ "actions": [ { "wait": 1 } ] })json")).at("frames") == 2);

	// What a call that is cut short pressed goes up all the same: here a key, and the button
	// over the empty end of the menu bar.
	MinimizingLayer* minimizing = new MinimizingLayer();
	application.PushOverlay(minimizing);
	minimizing->MinimizeIn(3);
	const std::string actions = R"json({ "actions": [ { "move": [1270, 5] }, { "key_down": "A" }, { "mouse_down": "LEFT" }, { "wait": 2 }, { "mouse_up": "LEFT" }, { "key_up": "A" } ] })json";
	CHECK(fixture.CallForError("send_ui_input", ParseJson(actions))
		== "The window of the editor was minimized while the call ran its frames, and runs no more until it is restored. Frames that ran: 3.");
	REQUIRE(Input::IsEnabled());
	CHECK_FALSE(Input::IsKeyPressed(Key::A));
	CHECK_FALSE(Input::IsMouseButtonPressed(Mouse::ButtonLeft));
	application.OnEvent(restored);

	// A window minimized in the last frame of the input, or of a click, does not cut the call
	// short, though no frames show what the input did.
	minimizing->MinimizeIn(1);
	CHECK(fixture.CallForJson("send_ui_input", ParseJson(R"json({ "actions": [ { "wait": 1 } ] })json")).at("frames") == 1);
	REQUIRE(application.IsMinimized());
	application.OnEvent(restored);
	fixture.WaitPastDoubleClickTime();
	minimizing->MinimizeIn(3);
	const Json clicked = fixture.CallForJson("click_ui_item", ParseJson(R"json({ "item": "Main Camera", "window": "Hierarchy" })json"));
	CHECK(clicked.at("frames") == 3);
	CHECK(clicked.at("item").at("label") == "Main Camera");
	CHECK(fixture.GetSelectedName() == "Main Camera");
	REQUIRE(application.IsMinimized());
	application.OnEvent(restored);
}
