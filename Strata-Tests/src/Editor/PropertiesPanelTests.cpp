#include "Editor/EditorTestUtils.h"
#include "Scripting/ScriptTestUtils.h"
#include "TestUtils.h"

#include <Editor/EditorScene.h>
#include <Editor/PropertiesPanel.h>
#include <Editor/SceneHierarchyPanel.h>
#include <Editor/UI.h>

#include <Strata/Core/Application.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/ImGui/ImGuiItemRecorder.h>
#include <Strata/ImGui/ImGuiLayer.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>

#include <catch2/catch_test_macros.hpp>
#include <imgui.h>

#include <glm/glm.hpp>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	constexpr std::string_view c_Window = PropertiesPanel::Title;

	// An editor tall enough for the panel, above the import settings, to show every section of
	// the entities of the tests without scrolling.
	constexpr glm::uvec2 c_EditorSize = { 1280, 2100 };

	// Creates a project whose game starts with a scene that @p fill fills.
	Ref<Project> CreateProject(const std::string& directory, const std::function<void(Scene&)>& fill)
	{
		const Ref<Project> project = CreateTestProject(directory, "Ship Game");
		Scene scene;
		fill(scene);
		REQUIRE(SceneSerializer::Save(scene, project->GetAssetDirectory() / "Scenes" / "Ship.stscene"));
		project->GetSpecification().StartScene = "Scenes/Ship.stscene";
		REQUIRE(project->Save());
		return project;
	}

	// A ship with a sprite, a body and a box, and a beacon with a light.
	void FillShipScene(Scene& scene)
	{
		const Entity ship = scene.CreateEntity("Ship");
		ship.AddComponent<SpriteRendererComponent>();
		ship.AddComponent<Rigidbody2DComponent>();
		ship.AddComponent<BoxCollider2DComponent>();
		scene.CreateEntity("Beacon").AddComponent<Light2DComponent>();
	}

	void OpenProject(EditorFixture& fixture, const Ref<Project>& project)
	{
		REQUIRE(fixture.GetEditor().OpenProject(project->GetProjectFile()));
		fixture.RunFrames(2);
	}

	void Select(EditorFixture& fixture, std::string_view name)
	{
		fixture.GetScene().SelectEntity(fixture.FindEntity(name));
		fixture.RunFrames(2);
	}

	// Types @p text into a field of the panel in place of what it holds, and confirms it. A
	// double click turns a field of numbers into one of text.
	void TypeInto(EditorFixture& fixture, std::string_view field, std::string_view text)
	{
		fixture.WaitPastDoubleClickTime();
		fixture.DoubleClickItem(field, c_Window);
		fixture.PressKey(Key::A, KeyModifiers::Command);
		fixture.Type(text);
		fixture.PressKey(Key::Enter);
		fixture.RunFrames();
	}

	// Checks that the panel shows the items of @p texts from the top down.
	void CheckShown(const EditorFixture& fixture, const std::vector<std::string>& texts)
	{
		float previous = -1.0f;
		for (const std::string& text : texts)
		{
			const ImGuiItem& item = fixture.GetItem(text, c_Window);
			INFO("The item shows " << text);
			CHECK(item.Min.y > previous);
			previous = item.Min.y;
		}
	}

	// The button "..." on the header of the section @p title, which opens its menu.
	const ImGuiItem* FindMenuButton(EditorFixture& fixture, std::string_view title)
	{
		const ImGuiItem& header = fixture.GetItem(title, c_Window);
		for (const ImGuiItem& item : fixture.GetImGuiLayer().GetItems())
		{
			const float middle = (item.Min.y + item.Max.y) * 0.5f;
			if (item.Label == "..." && item.Window == c_Window && item.IsVisible() && middle > header.Min.y && middle < header.Max.y)
				return &item;
		}
		return nullptr;
	}

}

TEST_CASE("The properties show the components of the selected entity", "[editor][properties]")
{
	EditorFixture fixture({}, c_EditorSize);
	OpenProject(fixture, CreateProject("Editor-Properties-Sections", FillShipScene));

	// The settings of the scene, while nothing is selected.
	CHECK(fixture.FindItem("Scene", c_Window));
	CHECK(fixture.FindItem("##Name", c_Window) == nullptr);

	Select(fixture, "Ship");
	CHECK(fixture.FindItem("Scene", c_Window) == nullptr);
	CheckShown(fixture, { "##Name", "##Active", "Transform", "##Translation X", "##Rotation", "##Scale X", "Sprite Renderer", "##X", "##Texture", "##Pixels per Unit", "Rigidbody", "##Type", "Box Collider", "##Size X", "Add Component" });
	CHECK(fixture.FindItem("Circle Renderer", c_Window) == nullptr);
	CHECK(fixture.FindItem("Light", c_Window) == nullptr);

	// A section closes and opens with a click on its header.
	fixture.ClickItem("Sprite Renderer", c_Window);
	fixture.RunFrames();
	CHECK(fixture.FindItem("##Pixels per Unit", c_Window) == nullptr);
	CheckShown(fixture, { "Sprite Renderer", "Rigidbody" });
	fixture.WaitPastDoubleClickTime();
	fixture.ClickItem("Sprite Renderer", c_Window);
	fixture.RunFrames();
	CHECK(fixture.FindItem("##Pixels per Unit", c_Window));

	// Some fields are for some kinds of light only.
	Select(fixture, "Beacon");
	CheckShown(fixture, { "Light", "##Type", "##Intensity", "##Radius", "##Falloff", "##Height", "##Enabled" });
	CHECK(fixture.FindItem("##Inner Angle", c_Window) == nullptr);
	CHECK(fixture.FindItem("##Elevation", c_Window) == nullptr);

	Light2DComponent& light = fixture.FindEntity("Beacon").GetComponent<Light2DComponent>();
	light.Type = LightType::Spot;
	fixture.RunFrames();
	CheckShown(fixture, { "##Radius", "##Inner Angle", "##Outer Angle" });

	light.Type = LightType::Directional;
	fixture.RunFrames();
	CheckShown(fixture, { "##Intensity", "##Elevation", "##Enabled" });
	CHECK(fixture.FindItem("##Radius", c_Window) == nullptr);
}

TEST_CASE("The fields of the properties change the components, one step at a time", "[editor][properties]")
{
	EditorFixture fixture({}, c_EditorSize);
	OpenProject(fixture, CreateProject("Editor-Properties-Fields", FillShipScene));
	Select(fixture, "Ship");
	EditorScene& scene = fixture.GetScene();
	const Entity ship = fixture.FindEntity("Ship");
	const TransformComponent& transform = ship.GetComponent<TransformComponent>();

	SECTION("numbers that are typed")
	{
		TypeInto(fixture, "##Translation X", "2.5");
		CHECK(transform.Translation == glm::vec3(2.5f, 0.0f, 0.0f));
		CHECK(scene.GetUndoName() == "Change Transform");
		CHECK(scene.HasUnsavedChanges());

		scene.Undo();
		CHECK(transform.Translation == glm::vec3(0.0f));
		CHECK_FALSE(scene.CanUndo());
	}

	SECTION("numbers that are dragged, however long it takes")
	{
		// 60 pixels to the right at half a degree a pixel, in four moves of the mouse.
		const glm::vec2 start = fixture.GetItem("##Rotation", c_Window).GetVisibleCenter();
		fixture.Drag(start, start + glm::vec2(60.0f, 0.0f));
		fixture.RunFrames();
		CHECK(transform.Rotation == glm::radians(30.0f));

		scene.Undo();
		CHECK(transform.Rotation == 0.0f);
		CHECK_FALSE(scene.CanUndo());
	}

	SECTION("numbers within the limits of the component")
	{
		SpriteRendererComponent& sprite = ship.GetComponent<SpriteRendererComponent>();
		TypeInto(fixture, "##Pixels per Unit", "-5");
		CHECK(sprite.PixelsPerUnit == 0.0f);
		CHECK_FALSE(scene.CanUndo());

		TypeInto(fixture, "##Pixels per Unit", "32");
		CHECK(sprite.PixelsPerUnit == 32.0f);

		// What a float cannot hold is not taken.
		TypeInto(fixture, "##Translation Y", "1e40");
		CHECK(transform.Translation.y == 0.0f);
		CHECK(scene.GetUndoName() == "Change Sprite Renderer");
	}

	SECTION("checkboxes")
	{
		fixture.ClickItem("##Visible", c_Window);
		fixture.RunFrames();
		CHECK_FALSE(ship.GetComponent<SpriteRendererComponent>().Visible);
		CHECK(scene.GetUndoName() == "Change Sprite Renderer");
	}

	SECTION("lists of names")
	{
		fixture.ClickItem("##Type", c_Window);
		fixture.RunFrames();
		fixture.ClickItem("Kinematic");
		fixture.RunFrames();
		CHECK(ship.GetComponent<Rigidbody2DComponent>().Type == RigidbodyType::Kinematic);
		CHECK(scene.GetUndoName() == "Change Rigidbody");
		CHECK(fixture.FindItem("Kinematic") == nullptr);
	}

	SECTION("the name, once it is typed")
	{
		fixture.ClickItem("##Name", c_Window);
		fixture.PressKey(Key::A, KeyModifiers::Command);
		fixture.Type("Frigate");
		CHECK(ship.GetName() == "Ship");

		fixture.PressKey(Key::Enter);
		fixture.RunFrames();
		CHECK(ship.GetName() == "Frigate");
		CHECK(scene.GetUndoName() == "Rename Ship");
	}

	SECTION("the activity")
	{
		fixture.ClickItem("##Active", c_Window);
		fixture.RunFrames();
		CHECK_FALSE(ship.IsActive());
		CHECK(scene.GetUndoName() == "Deactivate Ship");
	}

	SECTION("the ambient color of the scene, while nothing is selected")
	{
		scene.SelectEntity(Entity());
		fixture.RunFrames(2);

		// The color shows its channels from 0 to 255.
		TypeInto(fixture, "##X", "128");
		CHECK(scene.GetScene()->GetAmbientColor() == glm::vec3(128.0f / 255.0f, 1.0f, 1.0f));
		CHECK(scene.GetUndoName() == "Change Ambient Color");

		scene.Undo();
		CHECK(scene.GetScene()->GetAmbientColor() == glm::vec3(1.0f));
	}
}

TEST_CASE("Components are added and removed in the properties", "[editor][properties]")
{
	EditorFixture fixture({}, c_EditorSize);
	OpenProject(fixture, CreateProject("Editor-Properties-Components", FillShipScene));
	Select(fixture, "Ship");
	EditorScene& scene = fixture.GetScene();
	const Entity ship = fixture.FindEntity("Ship");

	SECTION("those it does not have yet, added from a menu")
	{
		fixture.ClickItem("Add Component", c_Window);
		fixture.RunFrames();

		// The menu offers what the entity does not have.
		const std::string menu = fixture.GetItem("Circle Renderer").Window;
		for (const char* title : { "Text", "Camera", "Light", "Circle Collider", "Capsule Collider", "Audio Source", "Audio Listener", "Script" })
		{
			INFO("The component is " << title);
			CHECK(fixture.FindItem(title, menu));
		}
		for (const char* title : { "Transform", "Sprite Renderer", "Rigidbody", "Box Collider" })
		{
			INFO("The component is " << title);
			CHECK(fixture.FindItem(title, menu) == nullptr);
		}

		fixture.ClickItem("Circle Renderer", menu);
		fixture.RunFrames();
		CHECK(ship.HasComponent<CircleRendererComponent>());
		CHECK(scene.GetUndoName() == "Add Circle Renderer");
		CheckShown(fixture, { "Sprite Renderer", "Circle Renderer", "##Thickness", "Rigidbody" });
	}

	SECTION("with the menu of the right mouse button on their headers")
	{
		fixture.ClickItem("Rigidbody", c_Window, Mouse::ButtonRight);
		fixture.RunFrames();
		fixture.ClickItem("Remove Component");
		fixture.RunFrames();
		CHECK_FALSE(ship.HasComponent<Rigidbody2DComponent>());
		CHECK(scene.GetUndoName() == "Remove Rigidbody");
		CHECK(fixture.FindItem("Rigidbody", c_Window) == nullptr);

		scene.Undo();
		CHECK(ship.HasComponent<Rigidbody2DComponent>());
	}

	SECTION("with the button on their headers")
	{
		const ImGuiItem* button = FindMenuButton(fixture, "Sprite Renderer");
		REQUIRE(button);
		fixture.Click(button->GetVisibleCenter());
		fixture.RunFrames();
		fixture.ClickItem("Remove Component");
		fixture.RunFrames();
		CHECK_FALSE(ship.HasComponent<SpriteRendererComponent>());
		CHECK(scene.GetUndoName() == "Remove Sprite Renderer");
	}

	SECTION("except for the transform, which every entity has")
	{
		CHECK(FindMenuButton(fixture, "Transform") == nullptr);
		fixture.ClickItem("Transform", c_Window, Mouse::ButtonRight);
		fixture.RunFrames();
		CHECK(fixture.FindItem("Remove Component") == nullptr);
		CHECK(ship.HasComponent<TransformComponent>());
	}
}

TEST_CASE("The properties choose the asset files of components", "[editor][properties]")
{
	// Two pictures and a sound among the assets.
	const Ref<Project> project = CreateProject("Editor-Properties-Assets", FillShipScene);
	Image picture(2, 2);
	picture.SetPixel(0, 0, { 255, 0, 0, 255 });
	REQUIRE(FileSystem::CreateDirectories(project->GetAssetDirectory() / "Textures"));
	REQUIRE(picture.SavePNG(project->GetAssetDirectory() / "Textures" / "Ship.png"));
	REQUIRE(picture.SavePNG(project->GetAssetDirectory() / "Textures" / "Rock.png"));
	REQUIRE(FileSystem::WriteFileText(project->GetAssetDirectory() / "Sounds" / "Boom.wav", "RIFF"));

	EditorFixture fixture({}, c_EditorSize);
	OpenProject(fixture, project);
	Select(fixture, "Ship");
	EditorScene& scene = fixture.GetScene();
	SpriteRendererComponent& sprite = fixture.FindEntity("Ship").GetComponent<SpriteRendererComponent>();

	SECTION("from a list of the files of their kind")
	{
		fixture.ClickItem("...##Texture", c_Window);
		fixture.RunFrames();
		const std::string list = fixture.GetItem("Textures/Ship.png").Window;
		CHECK(fixture.FindItem("Textures/Rock.png", list));
		CHECK(fixture.FindItem("None", list));
		CHECK(fixture.FindItem("Sounds/Boom.wav", list) == nullptr);
		CHECK(fixture.FindItem("Scenes/Ship.stscene", list) == nullptr);

		// The filter has the keyboard.
		fixture.Type("ro");
		fixture.RunFrames();
		CHECK(fixture.FindItem("Textures/Ship.png", list) == nullptr);
		fixture.ClickItem("Textures/Rock.png", list);
		fixture.RunFrames();
		CHECK(sprite.Texture.GetPath() == "Textures/Rock.png");
		CHECK(scene.GetUndoName() == "Change Sprite Renderer");

		// None, from the list or with the button beside it.
		fixture.ClickItem("...##Texture", c_Window);
		fixture.RunFrames();
		fixture.ClickItem("None", fixture.GetItem("Textures/Ship.png").Window);
		fixture.RunFrames();
		CHECK(sprite.Texture.GetPath().empty());

		sprite.Texture.SetPath("Textures/Ship.png");
		fixture.ClickItem("x##Texture", c_Window);
		fixture.RunFrames();
		CHECK(sprite.Texture.GetPath().empty());
	}

	SECTION("dropped on them")
	{
		fixture.GetApplication().PushLayer(new InterfaceLayer([]
		{
			ImGui::SetNextWindowPos(ImVec2(980.0f, 520.0f));
			ImGui::SetNextWindowSize(ImVec2(280.0f, 180.0f));
			ImGui::Begin("Assets", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking);
			for (const std::string_view path : { std::string_view("Textures/Ship.png"), std::string_view("Sounds/Boom.wav") })
			{
				const std::string label(path);
				ImGui::Button(label.c_str());
				if (ImGui::BeginDragDropSource())
				{
					ImGui::SetDragDropPayload(UI::AssetPayload, path.data(), path.size());
					ImGui::TextUnformatted(label.c_str());
					ImGui::EndDragDropSource();
				}
			}
			ImGui::End();
		}));
		fixture.RunFrames(2);

		// Only files of their kind.
		fixture.Drag(fixture.GetItem("Sounds/Boom.wav", "Assets").GetVisibleCenter(), fixture.GetItem("##Texture", c_Window).GetVisibleCenter());
		fixture.RunFrames();
		CHECK(sprite.Texture.GetPath().empty());
		CHECK_FALSE(scene.CanUndo());

		fixture.Drag(fixture.GetItem("Textures/Ship.png", "Assets").GetVisibleCenter(), fixture.GetItem("##Texture", c_Window).GetVisibleCenter());
		fixture.RunFrames();
		CHECK(sprite.Texture.GetPath() == "Textures/Ship.png");
		CHECK(scene.GetUndoName() == "Change Sprite Renderer");
	}
}

TEST_CASE("The properties choose the collision layers of colliders", "[editor][properties]")
{
	EditorFixture fixture({}, c_EditorSize);
	OpenProject(fixture, CreateProject("Editor-Properties-Layers", FillShipScene));
	Select(fixture, "Ship");
	const Entity ship = fixture.FindEntity("Ship");
	const BoxCollider2DComponent& box = ship.GetComponent<BoxCollider2DComponent>();

	// The buttons say which layers are chosen.
	CHECK(fixture.FindItem("Layer 0##Collision Layers", c_Window));
	CHECK(fixture.FindItem("Everything##Collision Mask", c_Window));

	fixture.ClickItem("Layer 0##Collision Layers", c_Window);
	fixture.RunFrames();
	fixture.ClickItem("Layer 3");
	fixture.RunFrames();
	CHECK(box.CollisionLayers == 0b1001u);
	fixture.ClickItem("Nothing");
	fixture.RunFrames();
	CHECK(box.CollisionLayers == 0u);
	fixture.PressKey(Key::Escape);
	CHECK(fixture.FindItem("Nothing##Collision Layers", c_Window));

	fixture.ClickItem("Everything##Collision Mask", c_Window);
	fixture.RunFrames();
	fixture.ClickItem("Layer 31");
	fixture.RunFrames();
	CHECK(box.CollisionMask == 0x7FFFFFFFu);
	fixture.PressKey(Key::Escape);
	CHECK(fixture.FindItem("31 layers##Collision Mask", c_Window));
}

TEST_CASE("The properties show the fields of scripts", "[editor][properties][scripting]")
{
	// A ship whose script has values for two fields, one of which its class does not have.
	const auto fillScene = [](Scene& scene)
	{
		ScriptComponent& script = scene.CreateEntity("Ship").AddComponent<ScriptComponent>();
		script.File = "Scripts/Mover.py";
		script.ClassName = "Mover";
		script.Fields["speed"] = 5.0;
		script.Fields["retired"] = int64_t(1);
	};
	const Ref<Project> project = CreateProject("Editor-Properties-Scripts", fillScene);
	REQUIRE(FileSystem::WriteFileText(project->GetAssetDirectory() / "Scripts" / "Mover.py", Dedent(R"py(
		from strata import Entity, Script, Vec2

		class Mover(Script):
			speed: float = 2.0
			lives: int = 3
			title: str = "Mover"
			heading: Vec2 = Vec2(0, 1)
			target: Entity | None = None
	)py")));

	SECTION("with the values of the component, or else those of the class")
	{
		EditorFixture fixture({}, c_EditorSize);
		OpenProject(fixture, project);
		Select(fixture, "Ship");
		EditorScene& scene = fixture.GetScene();
		ScriptComponent& script = fixture.FindEntity("Ship").GetComponent<ScriptComponent>();
		CheckShown(fixture, { "Script", "##File", "##Class", "##speed", "##lives", "##title", "##heading X", "None##target" });
		CHECK(fixture.FindItem("##heading Y", c_Window));

		// A value typed for a field becomes the component's.
		TypeInto(fixture, "##lives", "7");
		CHECK(script.Fields.at("lives") == ScriptFieldValue(int64_t(7)));
		CHECK(scene.GetUndoName() == "Change Script");

		TypeInto(fixture, "##speed", "4.5");
		CHECK(script.Fields.at("speed") == ScriptFieldValue(4.5));

		// The value of the class comes back with the menu of the right mouse button.
		fixture.WaitPastDoubleClickTime();
		fixture.ClickItem("##speed", c_Window, Mouse::ButtonRight);
		fixture.RunFrames();
		fixture.ClickItem("Use the Value of the Class");
		fixture.RunFrames();
		CHECK_FALSE(script.Fields.contains("speed"));

		// Values for fields that the class does not have can go.
		fixture.ClickItem("Remove Unused Values", c_Window);
		fixture.RunFrames();
		CHECK_FALSE(script.Fields.contains("retired"));
		CHECK(script.Fields.contains("lives"));
		CHECK(fixture.FindItem("Remove Unused Values", c_Window) == nullptr);

		scene.Undo();
		CHECK(script.Fields.contains("retired"));
	}

	SECTION("with entities that are dragged onto them")
	{
		EditorFixture fixture({}, c_EditorSize);
		OpenProject(fixture, project);
		Select(fixture, "Ship");
		const Entity ship = fixture.FindEntity("Ship");
		ScriptComponent& script = ship.GetComponent<ScriptComponent>();

		fixture.Drag(fixture.GetItem("Ship", SceneHierarchyPanel::Title).GetVisibleCenter(), fixture.GetItem("None##target", c_Window).GetVisibleCenter());
		fixture.RunFrames();
		CHECK(script.Fields.at("target") == ScriptFieldValue(ship.GetUUID()));
		CHECK(fixture.FindItem("Ship##target", c_Window));

		fixture.ClickItem("x##target", c_Window);
		fixture.RunFrames();
		CHECK(script.Fields.at("target") == ScriptFieldValue(UUID::Null()));
		CHECK(fixture.FindItem("None##target", c_Window));
	}

	SECTION("once the class can be read")
	{
		EditorFixture fixture({}, c_EditorSize);
		OpenProject(fixture, project);
		ScriptComponent& script = fixture.FindEntity("Ship").GetComponent<ScriptComponent>();
		script.ClassName = "Missing";

		// The log says why it cannot, once.
		fixture.ExpectErrors(1);
		Select(fixture, "Ship");
		fixture.RunFrames(2);
		CHECK(fixture.FindItem("##speed", c_Window) == nullptr);
		CHECK(fixture.FindItem("Read Again", c_Window));

		// Asked again, it reads the class again.
		fixture.ExpectErrors(1);
		fixture.ClickItem("Read Again", c_Window);
		fixture.RunFrames(2);
		CHECK(fixture.FindItem("Read Again", c_Window));

		// Another class is read when it is named.
		TypeInto(fixture, "##Class", "Mover");
		CHECK(script.ClassName == "Mover");
		CHECK(fixture.FindItem("##speed", c_Window));
		CHECK(fixture.FindItem("Read Again", c_Window) == nullptr);
	}

	SECTION("only while scripts run")
	{
		EditorFixture fixture({}, c_EditorSize, false);
		OpenProject(fixture, project);
		Select(fixture, "Ship");
		CheckShown(fixture, { "Script", "##File", "##Class" });
		CHECK(fixture.FindItem("##speed", c_Window) == nullptr);
		CHECK(fixture.FindItem("Remove Unused Values", c_Window) == nullptr);
	}
}
