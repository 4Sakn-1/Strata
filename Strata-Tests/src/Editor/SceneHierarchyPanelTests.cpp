#include "Editor/EditorTestUtils.h"
#include "Scene/SceneTestUtils.h"
#include "TestUtils.h"

#include <Editor/EditorScene.h>
#include <Editor/SceneHierarchyPanel.h>
#include <Editor/ViewportPanel.h>

#include <Strata/Core/Application.h>
#include <Strata/Core/KeyCodes.h>
#include <Strata/Core/MouseCodes.h>
#include <Strata/Events/MouseEvent.h>
#include <Strata/ImGui/ImGuiItemRecorder.h>
#include <Strata/ImGui/ImGuiLayer.h>
#include <Strata/Project/Project.h>
#include <Strata/Scene/Prefab.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>

#include <catch2/catch_test_macros.hpp>
#include <glm/glm.hpp>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Lines = std::vector<std::string>;

	constexpr std::string_view c_Window = SceneHierarchyPanel::Title;

	// How many entities the chain of CreateChainProject has, each a level below the one before:
	// enough for its lines to be wider than the hierarchy of an editor of the default width.
	constexpr int c_ChainLength = 30;
	// An editor tall enough to list every line of the chain.
	constexpr glm::uvec2 c_TallEditor = { 1280, 900 };

	// Creates a project whose game starts with a scene that holds a small hierarchy:
	//   Ship
	//   Planet
	//     Moon
	//       Crater
	//     Station
	//   Rock
	Ref<Project> CreatePlanetProject(const std::string& directory)
	{
		const Ref<Project> project = CreateTestProject(directory, "Space Game");
		Scene scene;
		scene.CreateEntity("Ship");
		const Entity planet = scene.CreateEntity("Planet");
		const Entity moon = scene.CreateEntity("Moon");
		moon.SetParent(planet, false);
		scene.CreateEntity("Crater").SetParent(moon, false);
		scene.CreateEntity("Station").SetParent(planet, false);
		scene.CreateEntity("Rock");
		REQUIRE(SceneSerializer::Save(scene, project->GetAssetDirectory() / "Scenes" / "Planet.stscene"));
		project->GetSpecification().StartScene = "Scenes/Planet.stscene";
		REQUIRE(project->Save());
		return project;
	}

	// Creates a project whose game starts with a scene that holds the root "Ship" and a chain
	// of entities from "Level 0" down, each the child of the one before.
	Ref<Project> CreateChainProject(const std::string& directory)
	{
		const Ref<Project> project = CreateTestProject(directory, "Deep Game");
		Scene scene;
		scene.CreateEntity("Ship");
		Entity parent;
		for (int level = 0; level < c_ChainLength; level++)
		{
			const Entity link = scene.CreateEntity("Level " + std::to_string(level));
			if (parent)
				link.SetParent(parent, false);
			parent = link;
		}
		REQUIRE(SceneSerializer::Save(scene, project->GetAssetDirectory() / "Scenes" / "Chain.stscene"));
		project->GetSpecification().StartScene = "Scenes/Chain.stscene";
		REQUIRE(project->Save());
		return project;
	}

	void OpenProject(EditorFixture& fixture, const Ref<Project>& project)
	{
		REQUIRE(fixture.GetEditor().OpenProject(project->GetProjectFile()));
		fixture.RunFrames(2);
	}

	void OpenPlanetScene(EditorFixture& fixture, const std::string& directory)
	{
		OpenProject(fixture, CreatePlanetProject(directory));
	}

	// The entities of the scene in the order of the hierarchy, each indented by two spaces
	// for every entity above it.
	Lines DescribeHierarchy(EditorFixture& fixture)
	{
		Lines lines;
		for (const Entity entity : GetAllEntities(*fixture.GetScene().GetScene()))
		{
			size_t depth = 0;
			for (Entity parent = entity.GetParent(); parent; parent = parent.GetParent())
				depth++;
			lines.push_back(std::string(depth * 2, ' ') + entity.GetName());
		}
		return lines;
	}

	// Checks that the panel lists the lines of @p names from the top down.
	void CheckListed(const EditorFixture& fixture, const Lines& names)
	{
		float previous = -1.0f;
		for (const std::string& name : names)
		{
			const ImGuiItem& item = fixture.GetItem(name, c_Window);
			INFO("The line is that of " << name);
			CHECK(item.Min.y > previous);
			previous = item.Min.y;
		}
	}

	// Where on the line of an entity the mouse is: between its top (0) and its bottom (1).
	glm::vec2 OnLine(const ImGuiItem& line, float height)
	{
		return { line.GetVisibleCenter().x, line.Min.y + (line.Max.y - line.Min.y) * height };
	}

	// Drags the line of one entity onto that of another, to the height @p height of it.
	void DragLine(EditorFixture& fixture, std::string_view from, std::string_view to, float height)
	{
		const glm::vec2 start = fixture.GetItem(from, c_Window).GetVisibleCenter();
		const glm::vec2 end = OnLine(fixture.GetItem(to, c_Window), height);
		fixture.Drag(start, end);
		fixture.WaitPastDoubleClickTime();
	}

	// Clicks the arrow at the start of the line of an entity among the roots, which opens and
	// closes it: as wide as the line is high.
	void ClickArrow(EditorFixture& fixture, std::string_view name)
	{
		const ImGuiItem& line = fixture.GetItem(name, c_Window);
		const float height = line.Max.y - line.Min.y;
		fixture.Click({ line.Min.x + height * 0.5f, line.Min.y + height * 0.5f });
		fixture.WaitPastDoubleClickTime();
	}

	// A color of the style of the user interface, in the 8 bits a channel that ImGui draws it
	// with.
	glm::ivec4 GetStyleColor(EditorFixture& fixture, ImGuiCol color)
	{
		const ImVec4& value = fixture.GetImGuiLayer().GetContext()->Style.Colors[color];
		return glm::ivec4(glm::round(glm::vec4(value.x, value.y, value.z, value.w) * 255.0f));
	}

	// The brightest pixel of the line of an entity, which is that of its text.
	glm::ivec4 GetTextColor(const Image& image, const ImGuiItem& line)
	{
		glm::ivec4 brightest(0);
		for (uint32_t y = (uint32_t)line.VisibleMin.y; y < (uint32_t)line.VisibleMax.y; y++)
		{
			for (uint32_t x = (uint32_t)line.VisibleMin.x; x < (uint32_t)line.VisibleMax.x; x++)
			{
				const glm::ivec4 pixel(image.GetPixel(x, y));
				if (pixel.r + pixel.g + pixel.b > brightest.r + brightest.g + brightest.b)
					brightest = pixel;
			}
		}
		return brightest;
	}

	// Whether what the panel shows of the line of an entity has text on it: the name of the
	// entity, which a line that is scrolled sideways can leave out of sight.
	bool ShowsName(EditorFixture& fixture, const Image& image, std::string_view name)
	{
		return ColorsMatch(GetTextColor(image, fixture.GetItem(name, c_Window)), GetStyleColor(fixture, ImGuiCol_Text));
	}

	// The window of the panel, as ImGui keeps it.
	const ImGuiWindow& GetPanelWindow(EditorFixture& fixture)
	{
		const ImGuiWindow* found = nullptr;
		for (const ImGuiWindow* window : fixture.GetImGuiLayer().GetContext()->Windows)
		{
			if (std::string_view(window->Name) == c_Window)
				found = window;
		}
		REQUIRE(found);
		return *found;
	}

	// Whether the panel shows the whole height of the line of an entity.
	bool ShowsWholeLine(const EditorFixture& fixture, std::string_view name)
	{
		const ImGuiItem* line = fixture.FindItem(name, c_Window);
		return line && line->VisibleMin.y == line->Min.y && line->VisibleMax.y == line->Max.y;
	}

	// Presses a key while the panel has the focus and checks which entity is selected then.
	void CheckKeySelects(EditorFixture& fixture, KeyCode key, std::string_view selected)
	{
		fixture.PressKey(key);
		INFO("The key " << key << " is pressed");
		CHECK(fixture.GetSelectedName() == selected);
	}

	// How wide the lines of entities with the names @p names are without their indents: their
	// arrows and their names, as ImGui measures them in a frame of the editor.
	std::vector<float> MeasureLines(EditorFixture& fixture, const std::vector<std::string>& names)
	{
		std::vector<float> widths;
		Layer* layer = new InterfaceLayer([&]
		{
			widths.clear();
			for (const std::string& name : names)
				widths.push_back(ImGui::GetTreeNodeToLabelSpacing() + ImGui::CalcTextSize(name.c_str()).x);
		});
		fixture.GetApplication().PushLayer(layer);
		fixture.RunFrames();
		fixture.GetApplication().PopLayer(layer);
		delete layer;
		return widths;
	}

	// The same for the line of one entity.
	float MeasureLine(EditorFixture& fixture, const std::string& name)
	{
		return MeasureLines(fixture, { name })[0];
	}

	// Creates a project with the scene "Crowd.stscene": the entity "Crowd" with the children
	// "Entity 0" to "Entity 99", more than the hierarchy of an editor of the default size has
	// room for.
	Ref<Project> CreateCrowdProject(const std::string& directory)
	{
		const Ref<Project> project = CreateTestProject(directory, "Crowded Game");
		Scene crowd;
		const Entity top = crowd.CreateEntity("Crowd");
		for (int i = 0; i < 100; i++)
			crowd.CreateEntity("Entity " + std::to_string(i)).SetParent(top, false);
		REQUIRE(SceneSerializer::Save(crowd, project->GetAssetDirectory() / "Crowd.stscene"));
		return project;
	}

	// The name on a line of the crowd when it is open: "Crowd" on the first, then its children.
	std::string GetCrowdLine(size_t line)
	{
		return line == 0 ? std::string("Crowd") : "Entity " + std::to_string(line - 1);
	}

}

TEST_CASE("The hierarchy lists the entities of the scene, the children of those that are open", "[editor][hierarchy]")
{
	EditorFixture fixture;
	OpenPlanetScene(fixture, "Editor-Hierarchy-List");

	// At first, only the roots.
	CheckListed(fixture, { "Ship", "Planet", "Rock" });
	CHECK(fixture.FindItem("Moon", c_Window) == nullptr);

	// The arrow opens an entity, and closes it again.
	ClickArrow(fixture, "Planet");
	CheckListed(fixture, { "Ship", "Planet", "Moon", "Station", "Rock" });
	CHECK(fixture.FindItem("Crater", c_Window) == nullptr);
	// Opening selects nothing.
	CHECK(fixture.GetSelectedName() == "nothing");

	// So does a double click on the name.
	fixture.DoubleClickItem("Moon", c_Window);
	fixture.RunFrames();
	CheckListed(fixture, { "Ship", "Planet", "Moon", "Crater", "Station", "Rock" });

	ClickArrow(fixture, "Planet");
	CheckListed(fixture, { "Ship", "Planet", "Rock" });
	CHECK(fixture.FindItem("Moon", c_Window) == nullptr);

	// What is open stays open below what is closed.
	ClickArrow(fixture, "Planet");
	CheckListed(fixture, { "Planet", "Moon", "Crater", "Station" });
}

TEST_CASE("The hierarchy shows the entities that are not active dimmed", "[editor][hierarchy]")
{
	EditorFixture fixture;
	OpenPlanetScene(fixture, "Editor-Hierarchy-Inactive");
	EditorScene& scene = fixture.GetScene();
	scene.SetEntityActive(fixture.FindEntity("Planet"), false);
	ClickArrow(fixture, "Planet");
	scene.SelectEntity(Entity());
	// The mouse leaves the panel, which would light up the line under it.
	fixture.MoveMouse({ 640.0f, 360.0f });
	fixture.RunFrames();

	// In the colors of text and of disabled text in the style of ImGui, with everything
	// below an entity that is not active.
	const Image image = fixture.Capture("Editor-Hierarchy-Inactive");
	const glm::ivec4 text = GetStyleColor(fixture, ImGuiCol_Text);
	const glm::ivec4 disabled = GetStyleColor(fixture, ImGuiCol_TextDisabled);
	REQUIRE(text != disabled);
	for (const auto& [name, color] : { std::pair("Ship", text), std::pair("Planet", disabled), std::pair("Moon", disabled), std::pair("Station", disabled), std::pair("Rock", text) })
	{
		const glm::ivec4 shown = GetTextColor(image, fixture.GetItem(name, c_Window));
		INFO("The line of " << name << " shows " << ToString(shown));
		CHECK(ColorsMatch(shown, color));
	}
}

TEST_CASE("The hierarchy selects the entities that are clicked and shows those selected elsewhere", "[editor][hierarchy]")
{
	EditorFixture fixture;
	OpenPlanetScene(fixture, "Editor-Hierarchy-Select");
	EditorScene& scene = fixture.GetScene();

	fixture.ClickItem("Rock", c_Window);
	CHECK(fixture.GetSelectedName() == "Rock");
	fixture.ClickItem("Ship", c_Window, Mouse::ButtonRight);
	CHECK(fixture.GetSelectedName() == "Ship");
	fixture.PressKey(Key::Escape);

	// A click below the entities selects none.
	fixture.ClickItem("##Below", c_Window);
	CHECK(fixture.GetSelectedName() == "nothing");

	// Selecting is no change of the scene.
	CHECK_FALSE(scene.CanUndo());
	CHECK_FALSE(scene.HasUnsavedChanges());

	// An entity selected elsewhere opens what is above it.
	scene.SelectEntity(fixture.FindEntity("Crater"));
	fixture.RunFrames(2);
	CheckListed(fixture, { "Planet", "Moon", "Crater", "Station" });
}

TEST_CASE("The hierarchy scrolls to an entity selected elsewhere", "[editor][hierarchy]")
{
	EditorFixture fixture;
	const Ref<Project> project = CreateTestProject("Editor-Hierarchy-Scroll", "Crowded Game");
	Scene crowd;
	for (int i = 0; i < 300; i++)
		crowd.CreateEntity("Entity " + std::to_string(i));
	REQUIRE(SceneSerializer::Save(crowd, project->GetAssetDirectory() / "Crowd.stscene"));
	REQUIRE(fixture.GetEditor().OpenProject(project->GetProjectFile()));
	REQUIRE(fixture.GetEditor().OpenScene("Crowd.stscene"));
	fixture.RunFrames(2);

	// Only what the panel shows is drawn.
	CHECK(fixture.FindItem("Entity 0", c_Window));
	CHECK(fixture.FindItem("Entity 299", c_Window) == nullptr);

	fixture.GetScene().SelectEntity(fixture.FindEntity("Entity 299"));
	fixture.RunFrames(2);
	CHECK(fixture.FindItem("Entity 299", c_Window));
	CHECK(fixture.FindItem("Entity 0", c_Window) == nullptr);

	// Clicked entities are where the user looks: the list stays where it is.
	const glm::vec2 before = fixture.GetItem("Entity 290", c_Window).Min;
	fixture.ClickItem("Entity 290", c_Window);
	fixture.RunFrames();
	CHECK(fixture.GetSelectedName() == "Entity 290");
	CHECK(fixture.GetItem("Entity 290", c_Window).Min == before);
}

TEST_CASE("The keys of lists move the selection through the hierarchy and open and close entities", "[editor][hierarchy]")
{
	EditorFixture fixture;
	OpenPlanetScene(fixture, "Editor-Hierarchy-Keys");
	EditorScene& scene = fixture.GetScene();

	// The keys act while the panel has the focus, which a click below the entities gives it.
	// Without a selection, Down starts above the first line.
	fixture.ClickItem("##Below", c_Window);
	REQUIRE(fixture.GetSelectedName() == "nothing");
	CheckKeySelects(fixture, Key::Down, "Ship");
	CheckKeySelects(fixture, Key::Down, "Planet");
	CheckKeySelects(fixture, Key::Down, "Rock");
	CheckKeySelects(fixture, Key::Down, "Rock");
	CheckKeySelects(fixture, Key::Up, "Planet");

	// Right opens an entity and then goes into it, to its first child.
	CheckKeySelects(fixture, Key::Right, "Planet");
	CheckListed(fixture, { "Ship", "Planet", "Moon", "Station", "Rock" });
	CheckKeySelects(fixture, Key::Right, "Moon");
	CheckKeySelects(fixture, Key::Right, "Moon");
	CheckListed(fixture, { "Moon", "Crater", "Station" });
	CheckKeySelects(fixture, Key::Down, "Crater");
	CheckKeySelects(fixture, Key::Right, "Crater");

	// Left closes an entity and then goes out of it, to its parent.
	CheckKeySelects(fixture, Key::Left, "Moon");
	CheckKeySelects(fixture, Key::Left, "Moon");
	CHECK(fixture.FindItem("Crater", c_Window) == nullptr);
	CheckKeySelects(fixture, Key::Left, "Planet");
	CheckKeySelects(fixture, Key::Left, "Planet");
	CheckListed(fixture, { "Ship", "Planet", "Rock" });
	CHECK(fixture.FindItem("Moon", c_Window) == nullptr);
	CheckKeySelects(fixture, Key::Left, "Planet");

	// Home and End go to the first line and the last.
	CheckKeySelects(fixture, Key::End, "Rock");
	CheckKeySelects(fixture, Key::Home, "Ship");
	CheckKeySelects(fixture, Key::Up, "Ship");

	// Held with other keys, they are left to the shortcuts of the editor.
	fixture.PressKey(Key::Down, KeyModifiers::Shift);
	CHECK(fixture.GetSelectedName() == "Ship");
	fixture.PressKey(Key::Down, KeyModifiers::Command);
	CHECK(fixture.GetSelectedName() == "Ship");

	// Selecting is no change of the scene.
	CHECK_FALSE(scene.CanUndo());
	CHECK_FALSE(scene.HasUnsavedChanges());

	// Without a selection, Up starts below the last line.
	fixture.ClickItem("##Below", c_Window);
	REQUIRE(fixture.GetSelectedName() == "nothing");
	CheckKeySelects(fixture, Key::Up, "Rock");

	// A window that has the focus in its place has the keys.
	fixture.ClickItem(ViewportPanel::Title);
	fixture.PressKey(Key::Up);
	CHECK(fixture.GetSelectedName() == "Rock");
}

TEST_CASE("The keys of lists move from the line of the entity that hides the selection", "[editor][hierarchy]")
{
	EditorFixture fixture;
	OpenPlanetScene(fixture, "Editor-Hierarchy-Keys-Hidden");
	EditorScene& scene = fixture.GetScene();

	// The crater, selected elsewhere, is listed below the planet, which a click on its arrow
	// closes. The click gives the panel the focus and leaves the selection as it is.
	const auto hideCrater = [&]
	{
		scene.SelectEntity(fixture.FindEntity("Crater"));
		fixture.RunFrames(2);
		REQUIRE(fixture.FindItem("Crater", c_Window));
		ClickArrow(fixture, "Planet");
		REQUIRE(fixture.FindItem("Crater", c_Window) == nullptr);
		REQUIRE(fixture.GetSelectedName() == "Crater");
	};

	// The keys take it to be on the line of the planet.
	hideCrater();
	CheckKeySelects(fixture, Key::Down, "Rock");
	hideCrater();
	CheckKeySelects(fixture, Key::Up, "Ship");
	hideCrater();
	CheckKeySelects(fixture, Key::PageDown, "Rock");
	hideCrater();
	CheckKeySelects(fixture, Key::Home, "Ship");

	// The planet has no parent to go to, and opens for Right, which shows the crater again, as
	// the moon below it has stayed open.
	hideCrater();
	CheckKeySelects(fixture, Key::Left, "Crater");
	CheckKeySelects(fixture, Key::Right, "Crater");
	CheckListed(fixture, { "Ship", "Planet", "Moon", "Crater", "Station", "Rock" });
}

TEST_CASE("The keys of lists move no selection while the menu of the hierarchy is open or the list is empty", "[editor][hierarchy]")
{
	EditorFixture fixture;
	OpenPlanetScene(fixture, "Editor-Hierarchy-Keys-Menu");
	EditorScene& scene = fixture.GetScene();

	// The menu, opened while the panel has the focus, has the keys until Escape closes it and
	// gives the focus back.
	fixture.ClickItem("Planet", c_Window);
	fixture.WaitPastDoubleClickTime();
	fixture.ClickItem("Planet", c_Window, Mouse::ButtonRight);
	REQUIRE(fixture.FindItem("Duplicate"));
	CheckKeySelects(fixture, Key::Down, "Planet");
	CheckKeySelects(fixture, Key::Up, "Planet");
	fixture.PressKey(Key::Escape);
	fixture.RunFrames();
	CHECK(fixture.FindItem("Duplicate") == nullptr);
	CheckKeySelects(fixture, Key::Down, "Rock");

	// Without entities, there is nothing for the keys to select.
	for (const Entity entity : scene.GetScene()->GetRootEntities())
		scene.DestroyEntity(entity);
	fixture.ClickItem("##Below", c_Window);
	for (const KeyCode key : { Key::Down, Key::Up, Key::PageDown, Key::PageUp, Key::Home, Key::End, Key::Right, Key::Left })
		CheckKeySelects(fixture, key, "nothing");
}

TEST_CASE("The page keys move the selection through the hierarchy by as many lines as fit into it", "[editor][hierarchy]")
{
	EditorFixture fixture;
	REQUIRE(fixture.GetEditor().OpenProject(CreateCrowdProject("Editor-Hierarchy-Pages")->GetProjectFile()));
	REQUIRE(fixture.GetEditor().OpenScene("Crowd.stscene"));
	fixture.RunFrames(2);
	ClickArrow(fixture, "Crowd");
	fixture.ClickItem("Crowd", c_Window);
	REQUIRE(fixture.GetSelectedName() == "Crowd");

	// As many lines as fit into the height of the window, from one line to the next.
	const float pitch = fixture.GetItem("Entity 1", c_Window).Min.y - fixture.GetItem("Entity 0", c_Window).Min.y;
	const size_t page = (size_t)(GetPanelWindow(fixture).InnerClipRect.GetHeight() / pitch);
	REQUIRE(page > 1);
	REQUIRE(2 * page < 100);

	// The line that a key selects is brought into sight.
	const auto check = [&](KeyCode key, size_t line)
	{
		fixture.PressKey(key);
		fixture.RunFrames(2);
		INFO("The key " << key << " is pressed");
		CHECK(fixture.GetSelectedName() == GetCrowdLine(line));
		CHECK(ShowsWholeLine(fixture, GetCrowdLine(line)));
	};
	check(Key::PageDown, page);
	check(Key::PageDown, 2 * page);
	check(Key::PageUp, page);
	check(Key::End, 100);
	check(Key::PageDown, 100);
	check(Key::PageUp, 100 - page);
	check(Key::Home, 0);
	CHECK(GetPanelWindow(fixture).Scroll.y == 0.0f);
	check(Key::PageUp, 0);

	// Without a selection, Page Down starts above the first line and Page Up below the last.
	fixture.GetScene().SelectEntity(Entity());
	check(Key::PageDown, page - 1);
	fixture.GetScene().SelectEntity(Entity());
	check(Key::PageUp, 101 - page);
}

TEST_CASE("The hierarchy moves the entities that are dragged onto others", "[editor][hierarchy]")
{
	EditorFixture fixture;
	OpenPlanetScene(fixture, "Editor-Hierarchy-Drag");
	EditorScene& scene = fixture.GetScene();
	ClickArrow(fixture, "Planet");

	SECTION("before an entity, on the top of its line")
	{
		DragLine(fixture, "Rock", "Ship", 0.1f);
		CHECK(DescribeHierarchy(fixture) == Lines{ "Rock", "Ship", "Planet", "  Moon", "    Crater", "  Station" });
		CHECK(scene.GetUndoName() == "Move Rock");

		DragLine(fixture, "Ship", "Station", 0.1f);
		CHECK(DescribeHierarchy(fixture) == Lines{ "Rock", "Planet", "  Moon", "    Crater", "  Ship", "  Station" });
	}

	SECTION("after an entity, on the bottom of its line")
	{
		DragLine(fixture, "Ship", "Rock", 0.9f);
		CHECK(DescribeHierarchy(fixture) == Lines{ "Planet", "  Moon", "    Crater", "  Station", "Rock", "Ship" });

		// After an entity that is open is before its first child.
		DragLine(fixture, "Rock", "Planet", 0.9f);
		CHECK(DescribeHierarchy(fixture) == Lines{ "Planet", "  Rock", "  Moon", "    Crater", "  Station", "Ship" });
	}

	SECTION("into an entity, in the middle of its line")
	{
		DragLine(fixture, "Rock", "Ship", 0.5f);
		CHECK(DescribeHierarchy(fixture) == Lines{ "Ship", "  Rock", "Planet", "  Moon", "    Crater", "  Station" });
		// Pressing on an entity to drag it selects it, as a click does.
		CHECK(fixture.GetSelectedName() == "Rock");

		// The entity stays where it is in the world.
		DragLine(fixture, "Moon", "Station", 0.5f);
		CHECK(DescribeHierarchy(fixture) == Lines{ "Ship", "  Rock", "Planet", "  Station", "    Moon", "      Crater" });
	}

	SECTION("among the roots, below the entities")
	{
		const glm::vec2 start = fixture.GetItem("Moon", c_Window).GetVisibleCenter();
		fixture.Drag(start, fixture.GetItem("##Below", c_Window).GetVisibleCenter());
		fixture.RunFrames();
		CHECK(DescribeHierarchy(fixture) == Lines{ "Ship", "Planet", "  Station", "Rock", "Moon", "  Crater" });
	}

	SECTION("never into themselves or what is below them")
	{
		DragLine(fixture, "Planet", "Moon", 0.5f);
		DragLine(fixture, "Planet", "Station", 0.9f);
		// From one end of its line to the other.
		const ImGuiItem& planet = fixture.GetItem("Planet", c_Window);
		const glm::vec2 middle = planet.GetVisibleCenter();
		fixture.Drag(middle + glm::vec2(60.0f, 0.0f), middle - glm::vec2(60.0f, 0.0f));
		fixture.RunFrames();
		CHECK(DescribeHierarchy(fixture) == Lines{ "Ship", "Planet", "  Moon", "    Crater", "  Station", "Rock" });
		CHECK_FALSE(scene.CanUndo());
	}

	SECTION("as steps that are undone")
	{
		DragLine(fixture, "Rock", "Ship", 0.5f);
		DragLine(fixture, "Station", "Ship", 0.1f);
		scene.Undo();
		CHECK(DescribeHierarchy(fixture) == Lines{ "Ship", "  Rock", "Planet", "  Moon", "    Crater", "  Station" });
		scene.Undo();
		CHECK(DescribeHierarchy(fixture) == Lines{ "Ship", "Planet", "  Moon", "    Crater", "  Station", "Rock" });
		CHECK_FALSE(scene.CanUndo());
	}
}

TEST_CASE("The menu of the hierarchy creates, copies and deletes entities", "[editor][hierarchy]")
{
	EditorFixture fixture;
	OpenPlanetScene(fixture, "Editor-Hierarchy-Menu");
	EditorScene& scene = fixture.GetScene();

	SECTION("a child of the entity it is opened on")
	{
		fixture.ClickItem("Ship", c_Window, Mouse::ButtonRight);
		CHECK(fixture.FindItem("Create Entity") == nullptr);
		fixture.ClickItem("Create Child");
		fixture.RunFrames();
		CHECK(DescribeHierarchy(fixture) == Lines{ "Ship", "  Entity", "Planet", "  Moon", "    Crater", "  Station", "Rock" });
		CHECK(fixture.GetSelectedName() == "Entity");

		// The new entity is shown, as it is selected.
		CheckListed(fixture, { "Ship", "Entity", "Planet" });
	}

	SECTION("a root below the entities")
	{
		fixture.ClickItem("##Below", c_Window, Mouse::ButtonRight);
		CHECK(fixture.FindItem("Create Child") == nullptr);
		CHECK(fixture.FindItem("Duplicate") == nullptr);
		CHECK(fixture.FindItem("Delete") == nullptr);
		fixture.ClickItem("Create Entity");
		fixture.RunFrames();
		CHECK(DescribeHierarchy(fixture) == Lines{ "Ship", "Planet", "  Moon", "    Crater", "  Station", "Rock", "Entity" });
		CHECK(fixture.GetSelectedName() == "Entity");
	}

	SECTION("a copy of the entity and everything below it")
	{
		fixture.ClickItem("Planet", c_Window, Mouse::ButtonRight);
		fixture.ClickItem("Duplicate");
		fixture.RunFrames();
		CHECK(DescribeHierarchy(fixture) == Lines{ "Ship", "Planet", "  Moon", "    Crater", "  Station", "Planet", "  Moon", "    Crater", "  Station", "Rock" });
		CHECK(scene.GetSelectedEntity() != fixture.FindEntity("Planet"));
		CHECK(fixture.GetSelectedName() == "Planet");
	}

	SECTION("the entity and everything below it gone")
	{
		fixture.ClickItem("Planet", c_Window, Mouse::ButtonRight);
		fixture.ClickItem("Delete");
		fixture.RunFrames();
		CHECK(DescribeHierarchy(fixture) == Lines{ "Ship", "Rock" });
		CHECK(fixture.GetSelectedName() == "nothing");

		scene.Undo();
		CHECK(DescribeHierarchy(fixture) == Lines{ "Ship", "Planet", "  Moon", "    Crater", "  Station", "Rock" });
	}

	SECTION("nothing when it is closed")
	{
		fixture.ClickItem("Ship", c_Window, Mouse::ButtonRight);
		fixture.PressKey(Key::Escape);
		CHECK(fixture.FindItem("Create Child") == nullptr);
		CHECK_FALSE(scene.CanUndo());
	}
}

TEST_CASE("The hierarchy puts prefabs that are dropped on it into the scene", "[editor][hierarchy]")
{
	// A project with a prefab of a satellite with an antenna.
	const Ref<Project> project = CreatePlanetProject("Editor-Hierarchy-Prefab");
	{
		Scene source;
		const Entity satellite = source.CreateEntity("Satellite");
		source.CreateEntity("Antenna").SetParent(satellite, false);
		const Ref<Prefab> prefab = Prefab::Create(satellite);
		REQUIRE(prefab);
		REQUIRE(prefab->Save(project->GetAssetDirectory() / "Prefabs" / "Satellite.stprefab"));
	}

	EditorFixture fixture;
	OpenProject(fixture, project);
	EditorScene& scene = fixture.GetScene();
	fixture.PushAssetWindow({ "Prefabs/Satellite.stprefab", "Textures/Satellite.png" });

	SECTION("into the entity they are dropped on")
	{
		fixture.Drag(fixture.GetItem("Prefabs/Satellite.stprefab", "Assets").GetVisibleCenter(), OnLine(fixture.GetItem("Ship", c_Window), 0.5f));
		fixture.RunFrames();
		CHECK(DescribeHierarchy(fixture) == Lines{ "Ship", "  Satellite", "    Antenna", "Planet", "  Moon", "    Crater", "  Station", "Rock" });
		CHECK(fixture.GetSelectedName() == "Satellite");
		CHECK(scene.GetUndoName() == "Instantiate Satellite");
	}

	SECTION("among the roots below the entities")
	{
		fixture.Drag(fixture.GetItem("Prefabs/Satellite.stprefab", "Assets").GetVisibleCenter(), fixture.GetItem("##Below", c_Window).GetVisibleCenter());
		fixture.RunFrames();
		CHECK(DescribeHierarchy(fixture) == Lines{ "Ship", "Planet", "  Moon", "    Crater", "  Station", "Rock", "Satellite", "  Antenna" });
	}

	SECTION("and no other files")
	{
		fixture.Drag(fixture.GetItem("Textures/Satellite.png", "Assets").GetVisibleCenter(), OnLine(fixture.GetItem("Ship", c_Window), 0.5f));
		fixture.RunFrames();
		CHECK(DescribeHierarchy(fixture) == Lines{ "Ship", "Planet", "  Moon", "    Crater", "  Station", "Rock" });
		CHECK_FALSE(scene.CanUndo());
	}
}

TEST_CASE("The hierarchy scrolls sideways through lines that are wider than it", "[editor][hierarchy]")
{
	EditorFixture fixture(EditorSpecification(), c_TallEditor);
	OpenProject(fixture, CreateChainProject("Editor-Hierarchy-Sideways"));
	EditorScene& scene = fixture.GetScene();
	const float indent = fixture.GetImGuiLayer().GetContext()->Style.IndentSpacing;
	const glm::vec2 away = { 640.0f, 360.0f };

	// A list that fits scrolls not sideways.
	CHECK_FALSE(GetPanelWindow(fixture).ScrollbarX);
	const float deepestLine = 29.0f * indent + MeasureLine(fixture, "Level 29");

	// An entity selected elsewhere is shown: the list scrolls sideways as far as it reaches,
	// and the deepest line ends it. The whole chain fits into the height of the window: in
	// none of the frames does the horizontal scrollbar bring up the vertical one.
	scene.SelectEntity(fixture.FindEntity("Level 29"));
	for (int frame = 1; frame <= 3; frame++)
	{
		fixture.RunFrames();
		INFO("In frame " << frame);
		CHECK_FALSE(GetPanelWindow(fixture).ScrollbarY);
	}
	{
		const ImGuiWindow& window = GetPanelWindow(fixture);
		CHECK(window.ScrollbarX);
		CHECK(window.ContentSize.x == deepestLine);
		REQUIRE(window.ScrollMax.x > 14.0f * indent);
		CHECK(window.Scroll.x == window.ScrollMax.x);
		const Image image = fixture.Capture("Editor-Hierarchy-Sideways-Deepest");
		CHECK(ShowsName(fixture, image, "Level 29"));
		CHECK_FALSE(ShowsName(fixture, image, "Level 0"));
		CHECK_FALSE(ShowsName(fixture, image, "Ship"));
	}

	// A line whose start is out of sight starts a level in, below the arrow of its parent.
	scene.SelectEntity(fixture.FindEntity("Level 15"));
	fixture.RunFrames(2);
	CHECK(GetPanelWindow(fixture).Scroll.x == 14.0f * indent);
	{
		const Image image = fixture.Capture("Editor-Hierarchy-Sideways-Middle");
		CHECK(ShowsName(fixture, image, "Level 15"));
		CHECK(ShowsName(fixture, image, "Level 14"));
		CHECK_FALSE(ShowsName(fixture, image, "Level 29"));
	}

	// The wheel scrolls it sideways as well.
	fixture.MoveMouse(fixture.GetItem("Ship", c_Window).GetVisibleCenter());
	fixture.ScrollSideways(50.0f);
	fixture.MoveMouse(away);
	fixture.RunFrames();
	CHECK(GetPanelWindow(fixture).Scroll.x == 0.0f);
	{
		const Image image = fixture.Capture("Editor-Hierarchy-Sideways-Start");
		CHECK(ShowsName(fixture, image, "Ship"));
		CHECK(ShowsName(fixture, image, "Level 0"));
		CHECK_FALSE(ShowsName(fixture, image, "Level 15"));
	}

	// Once the list fits again, it scrolls sideways no more.
	ClickArrow(fixture, "Level 0");
	fixture.RunFrames(2);
	CHECK(fixture.FindItem("Level 1", c_Window) == nullptr);
	CHECK_FALSE(GetPanelWindow(fixture).ScrollbarX);
}

TEST_CASE("The hierarchy scrolls not sideways through long lists that fit into its width", "[editor][hierarchy]")
{
	// More entities than the hierarchy of an editor of the default size is high, below one
	// that is closed.
	EditorFixture fixture;
	REQUIRE(fixture.GetEditor().OpenProject(CreateCrowdProject("Editor-Hierarchy-Long")->GetProjectFile()));
	REQUIRE(fixture.GetEditor().OpenScene("Crowd.stscene"));
	fixture.RunFrames(2);
	CHECK_FALSE(GetPanelWindow(fixture).ScrollbarY);

	// Opened, the list takes the vertical scrollbar, which leaves the window narrower: in
	// none of the frames does that bring up the horizontal one.
	fixture.GetScene().SelectEntity(fixture.FindEntity("Entity 0"));
	for (int frame = 1; frame <= 4; frame++)
	{
		fixture.RunFrames();
		INFO("In frame " << frame);
		CHECK_FALSE(GetPanelWindow(fixture).ScrollbarX);
	}
	CHECK(GetPanelWindow(fixture).ScrollbarY);
}

TEST_CASE("The hierarchy brings up no vertical scrollbar when the horizontal one comes as the vertical one goes", "[editor][hierarchy]")
{
	EditorFixture fixture;
	REQUIRE(fixture.GetEditor().OpenProject(CreateCrowdProject("Editor-Hierarchy-Scrollbars")->GetProjectFile()));
	REQUIRE(fixture.GetEditor().OpenScene("Crowd.stscene"));
	fixture.RunFrames(2);
	ClickArrow(fixture, "Crowd");
	fixture.RunFrames(2);
	const ImGuiWindow& window = GetPanelWindow(fixture);
	const float scrollbar = fixture.GetImGuiLayer().GetContext()->Style.ScrollbarSize;
	REQUIRE(window.ScrollbarY);
	REQUIRE_FALSE(window.ScrollbarX);

	// Two names of a root: one whose line is wider than the window while the vertical
	// scrollbar takes room from it, but not wider than the whole window, and a longer one.
	const float room = window.ContentRegionRect.GetWidth() + scrollbar;
	std::vector<std::string> names;
	for (std::string name = "Wide"; name.size() < 200; name += 'x')
		names.push_back(name);
	const std::vector<float> widths = MeasureLines(fixture, names);
	const auto narrow = std::find_if(widths.begin(), widths.end(), [&](float width) { return width > room - scrollbar; });
	const auto wide = std::find_if(widths.begin(), widths.end(), [&](float width) { return width > room; });
	REQUIRE(wide != widths.end());
	REQUIRE(*narrow <= room);

	// Among the crowd, the line has the window show both scrollbars.
	Scene& scene = *fixture.GetScene().GetScene();
	Entity root = scene.CreateEntity(names[(size_t)(narrow - widths.begin())]);
	fixture.RunFrames(4);
	REQUIRE(window.ScrollbarY);
	REQUIRE(window.ScrollbarX);

	// Without the crowd, the vertical scrollbar goes, which leaves the line room in the width
	// of the window: the horizontal one goes in the same frame. The longer name, given in that
	// frame, has the list wider than the window again, and brings the horizontal scrollbar
	// back in the next frame, which leaves no room for the vertical one.
	scene.DestroyEntity(fixture.FindEntity("Crowd"));
	fixture.RunFrames();
	REQUIRE(window.ScrollbarY);
	root.SetName(names[(size_t)(wide - widths.begin())]);
	fixture.RunFrames();
	REQUIRE_FALSE(window.ScrollbarY);
	REQUIRE_FALSE(window.ScrollbarX);
	for (int frame = 1; frame <= 3; frame++)
	{
		fixture.RunFrames();
		INFO("In frame " << frame);
		CHECK_FALSE(window.ScrollbarY);
	}
	CHECK(window.ScrollbarX);
}

TEST_CASE("The hierarchy shows where a dragged entity goes in what it shows of lines wider than it", "[editor][hierarchy]")
{
	EditorFixture fixture(EditorSpecification(), c_TallEditor);
	OpenProject(fixture, CreateChainProject("Editor-Hierarchy-Sideways-Drop"));

	// Scrolled sideways to the middle of the whole chain, the window shows neither end of a
	// line.
	EditorScene& scene = fixture.GetScene();
	scene.SelectEntity(fixture.FindEntity("Level 29"));
	fixture.RunFrames(3);
	scene.SelectEntity(fixture.FindEntity("Level 15"));
	fixture.RunFrames(2);
	const ImGuiItem target = fixture.GetItem("Level 20", c_Window);
	REQUIRE(target.Min.x < target.VisibleMin.x);
	REQUIRE(target.Max.x > target.VisibleMax.x);

	// The frame around the line that the entity goes into is around what the window shows of
	// it: its sides are as bright as its top, where the line within is not.
	fixture.MoveMouse(fixture.GetItem("Ship", c_Window).GetVisibleCenter());
	MouseButtonPressedEvent press(Mouse::ButtonLeft);
	fixture.GetApplication().OnEvent(press);
	fixture.RunFrames();
	const glm::vec2 start = fixture.GetItem("Ship", c_Window).GetVisibleCenter();
	const glm::vec2 end = OnLine(target, 0.5f);
	for (int step = 1; step <= 4; step++)
		fixture.MoveMouse(glm::mix(start, end, (float)step / 4.0f));
	const Image image = fixture.Capture("Editor-Hierarchy-Sideways-Drop");
	const uint32_t left = (uint32_t)target.VisibleMin.x;
	const uint32_t right = (uint32_t)target.VisibleMax.x - 1;
	const uint32_t top = (uint32_t)target.Min.y;
	const uint32_t middle = (uint32_t)((target.Min.y + target.Max.y) * 0.5f);
	const glm::ivec4 frame(image.GetPixel(left + 3, top));
	CHECK(glm::ivec4(image.GetPixel(right - 3, top)) == frame);
	CHECK(glm::ivec4(image.GetPixel(left, middle)) == frame);
	CHECK(glm::ivec4(image.GetPixel(right, middle)) == frame);
	CHECK(glm::ivec4(image.GetPixel(left + 3, middle)) != frame);
	CHECK(glm::ivec4(image.GetPixel(right - 3, middle)) != frame);

	MouseButtonReleasedEvent release(Mouse::ButtonLeft);
	fixture.GetApplication().OnEvent(release);
	fixture.RunFrames();
	CHECK(fixture.FindEntity("Ship").GetParent() == fixture.FindEntity("Level 20"));
}

TEST_CASE("The keys of lists keep the hierarchy scrolled sideways while what they select is in sight", "[editor][hierarchy]")
{
	EditorFixture fixture(EditorSpecification(), c_TallEditor);
	OpenProject(fixture, CreateChainProject("Editor-Hierarchy-Sideways-Keys"));
	EditorScene& scene = fixture.GetScene();
	const float indent = fixture.GetImGuiLayer().GetContext()->Style.IndentSpacing;

	// Scrolled sideways as far as the list reaches, to the deepest line, which a click gives
	// the keys to.
	scene.SelectEntity(fixture.FindEntity("Level 29"));
	fixture.RunFrames(3);
	const float scroll = GetPanelWindow(fixture).Scroll.x;
	REQUIRE(scroll > 14.0f * indent);
	fixture.ClickItem("Level 29", c_Window);
	REQUIRE(GetPanelWindow(fixture).Scroll.x == scroll);

	// The lines that the keys select are in sight: the list stays where it is.
	for (const auto& [key, selected] : { std::pair(Key::Up, "Level 28"), std::pair(Key::Down, "Level 29"), std::pair(Key::Left, "Level 28") })
	{
		CheckKeySelects(fixture, key, selected);
		fixture.RunFrames(2);
		CHECK(GetPanelWindow(fixture).Scroll.x == scroll);
	}

	// A line whose start is out of sight starts a level in once a key selects it.
	scene.SelectEntity(fixture.FindEntity("Level 15"));
	fixture.RunFrames(2);
	REQUIRE(GetPanelWindow(fixture).Scroll.x == 14.0f * indent);
	CheckKeySelects(fixture, Key::Up, "Level 14");
	fixture.RunFrames(2);
	CHECK(GetPanelWindow(fixture).Scroll.x == 14.0f * indent);
	CheckKeySelects(fixture, Key::Up, "Level 13");
	fixture.RunFrames(2);
	CHECK(GetPanelWindow(fixture).Scroll.x == 12.0f * indent);
}

TEST_CASE("The hierarchy shows an entity selected elsewhere whole when the horizontal scrollbar comes", "[editor][hierarchy]")
{
	// A chain of entities that is closed, and more roots below it than the window has room
	// for, so that its vertical scrollbar is there from the start.
	constexpr int levels = 60;
	const Ref<Project> project = CreateTestProject("Editor-Hierarchy-Sideways-Reveal", "Deep Game");
	{
		Scene scene;
		Entity parent;
		for (int level = 0; level < levels; level++)
		{
			const Entity link = scene.CreateEntity("Level " + std::to_string(level));
			if (parent)
				link.SetParent(parent, false);
			parent = link;
		}
		for (int i = 0; i < 60; i++)
			scene.CreateEntity("Root " + std::to_string(i));
		REQUIRE(SceneSerializer::Save(scene, project->GetAssetDirectory() / "Reveal.stscene"));
	}
	EditorFixture fixture(EditorSpecification(), c_TallEditor);
	REQUIRE(fixture.GetEditor().OpenProject(project->GetProjectFile()));
	REQUIRE(fixture.GetEditor().OpenScene("Reveal.stscene"));
	fixture.RunFrames(2);

	// Opened down to an entity, the chain lists it on the line of its depth. The entity chosen
	// is on the last line that the window shows whole, which ends closer to the bottom of the
	// window than the horizontal scrollbar is high: the scrollbar that comes with the lines of
	// the chain, which are wider than the window, covers it unless the list scrolls.
	const ImGuiWindow& window = GetPanelWindow(fixture);
	REQUIRE_FALSE(window.ScrollbarX);
	const ImGuiItem first = fixture.GetItem("Level 0", c_Window);
	const float pitch = fixture.GetItem("Root 0", c_Window).Min.y - first.Min.y;
	const float height = first.Max.y - first.Min.y;
	const int depth = (int)((window.InnerClipRect.Max.y - first.Min.y - height) / pitch);
	const float gap = window.InnerClipRect.Max.y - (first.Min.y + (float)depth * pitch + height);
	const ImGuiStyle& style = fixture.GetImGuiLayer().GetContext()->Style;
	REQUIRE(depth < levels);
	REQUIRE((float)depth * style.IndentSpacing > window.InnerRect.GetWidth());
	REQUIRE(gap < style.ScrollbarSize);

	const std::string name = "Level " + std::to_string(depth);
	fixture.GetScene().SelectEntity(fixture.FindEntity(name));
	fixture.RunFrames(4);
	CHECK(GetPanelWindow(fixture).ScrollbarX);
	CHECK(ShowsWholeLine(fixture, name));
}

TEST_CASE("The hierarchy keeps an entity that the keys open in sight when the horizontal scrollbar comes", "[editor][hierarchy]")
{
	// More roots than the window has room for, so that its vertical scrollbar is there from
	// the start, each with a child whose line is wider than the window.
	const Ref<Project> project = CreateTestProject("Editor-Hierarchy-Open-Reveal", "Wide Game");
	const auto getChild = [](int root)
	{
		return "Moon of Root " + std::to_string(root) + ", whose name is longer than the hierarchy is wide";
	};
	{
		Scene scene;
		for (int i = 0; i < 60; i++)
		{
			const Entity root = scene.CreateEntity("Root " + std::to_string(i));
			scene.CreateEntity(getChild(i)).SetParent(root, false);
		}
		REQUIRE(SceneSerializer::Save(scene, project->GetAssetDirectory() / "Roots.stscene"));
	}
	EditorFixture fixture(EditorSpecification(), c_TallEditor);
	REQUIRE(fixture.GetEditor().OpenProject(project->GetProjectFile()));
	REQUIRE(fixture.GetEditor().OpenScene("Roots.stscene"));
	fixture.RunFrames(2);

	// The root chosen is on the last line that the window shows whole, which ends closer to
	// the bottom of the window than the horizontal scrollbar is high: the scrollbar that comes
	// with the line of its child covers it unless the list scrolls.
	const ImGuiWindow& window = GetPanelWindow(fixture);
	const ImGuiStyle& style = fixture.GetImGuiLayer().GetContext()->Style;
	REQUIRE_FALSE(window.ScrollbarX);
	const ImGuiItem first = fixture.GetItem("Root 0", c_Window);
	const float pitch = fixture.GetItem("Root 1", c_Window).Min.y - first.Min.y;
	const float height = first.Max.y - first.Min.y;
	const int line = (int)((window.InnerClipRect.Max.y - first.Min.y - height) / pitch);
	const float gap = window.InnerClipRect.Max.y - (first.Min.y + (float)line * pitch + height);
	REQUIRE(line < 60);
	REQUIRE(gap < style.ScrollbarSize);
	REQUIRE(style.IndentSpacing + MeasureLine(fixture, getChild(line)) > window.InnerRect.GetWidth());

	// Selected with a click, the root is opened with Right.
	const std::string name = "Root " + std::to_string(line);
	fixture.ClickItem(name, c_Window);
	REQUIRE(fixture.GetSelectedName() == name);
	REQUIRE(ShowsWholeLine(fixture, name));
	CheckKeySelects(fixture, Key::Right, name);
	fixture.RunFrames(3);
	CHECK(GetPanelWindow(fixture).ScrollbarX);
	CHECK(ShowsWholeLine(fixture, name));
}

TEST_CASE("The hierarchy lists hierarchies of any depth", "[editor][hierarchy]")
{
	// On a stack this small, nothing that calls itself once for every level of the
	// hierarchy gets to the bottom of it.
	RunWithSmallStack([]()
	{
		Scene scene;
		const Entity top = scene.CreateEntity("Top");
		std::unordered_set<UUID> open = { top.GetUUID() };
		Entity bottom = top;
		for (size_t i = 1; i < SmallStackDepth; i++)
		{
			const Entity link = scene.CreateEntity("Link");
			link.SetParent(bottom, false);
			bottom = link;
			open.insert(link.GetUUID());
		}
		scene.CreateEntity("Last");

		std::vector<SceneHierarchyPanel::Row> rows = SceneHierarchyPanel::ListRows(scene, open);
		REQUIRE(rows.size() == SmallStackDepth + 1);
		CHECK(rows[0].Handle == top);
		CHECK(rows[0].ID == top.GetUUID());
		CHECK(rows[0].Depth == 0);
		CHECK(rows[0].HasChildren);
		CHECK(rows[SmallStackDepth - 1].Handle == bottom);
		CHECK(rows[SmallStackDepth - 1].Depth == SmallStackDepth - 1);
		CHECK_FALSE(rows[SmallStackDepth - 1].HasChildren);
		CHECK(rows[SmallStackDepth].Handle.GetName() == "Last");
		CHECK(rows[SmallStackDepth].Depth == 0);

		// What is below an entity that is not active is not active in the hierarchy.
		top.GetChildren()[0].SetActive(false);
		rows = SceneHierarchyPanel::ListRows(scene, open);
		REQUIRE(rows.size() == SmallStackDepth + 1);
		CHECK(rows[0].ActiveInHierarchy);
		CHECK_FALSE(rows[1].ActiveInHierarchy);
		CHECK_FALSE(rows[SmallStackDepth - 1].ActiveInHierarchy);
		CHECK(rows[SmallStackDepth].ActiveInHierarchy);

		// Below an entity that is closed, nothing is listed.
		open.erase(top.GetChildren()[0].GetUUID());
		rows = SceneHierarchyPanel::ListRows(scene, open);
		CHECK(rows.size() == 3);
		CHECK(SceneHierarchyPanel::ListRows(scene, {}).size() == 2);
	});
}
