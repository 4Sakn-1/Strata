#include "Game/GameTestUtils.h"
#include "GraphicsTestUtils.h"
#include "Scene/SceneTestUtils.h"
#include "TestUtils.h"

#include <Editor/EditorScene.h>

#include <Strata/Asset/AssetManager.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Project/Project.h>
#include <Strata/Renderer/Image.h>
#include <Strata/Scene/Prefab.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <limits>
#include <string>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Names = std::vector<std::string>;

	// The names of the entities of a scene, in the order of its hierarchy.
	Names GetSceneNames(Scene& scene)
	{
		return GetNames(GetAllEntities(scene));
	}

	// The names of the children of an entity, or of the roots without one.
	Names GetChildNames(Scene& scene, Entity parent = Entity())
	{
		return GetNames(parent ? parent.GetChildren() : scene.GetRootEntities());
	}

	// An editor scene whose scene was made by @p build, as if it had been opened from a file.
	template<typename F>
	EditorScene MakeEditorScene(F&& build)
	{
		const Ref<Scene> scene = CreateRef<Scene>();
		build(*scene);
		return EditorScene(scene, "Scenes/Test.stscene");
	}

}

TEST_CASE("A new scene in the editor has a camera and nothing to undo", "[editor][scene]")
{
	EditorScene editorScene;
	Scene& scene = *editorScene.GetScene();

	CHECK(GetSceneNames(scene) == Names{ "Main Camera" });
	CHECK(scene.GetPrimaryCameraEntity());
	CHECK(editorScene.GetPath().empty());
	CHECK(editorScene.GetName() == "Untitled");
	CHECK_FALSE(editorScene.HasUnsavedChanges());
	CHECK_FALSE(editorScene.CanUndo());
	CHECK_FALSE(editorScene.CanRedo());
	CHECK(editorScene.GetUndoName().empty());
	CHECK(editorScene.GetRedoName().empty());
	CHECK_FALSE(editorScene.GetSelectedEntity());
}

TEST_CASE("Entities that the editor creates can be undone and redone", "[editor][scene]")
{
	EditorScene editorScene;
	Scene& scene = *editorScene.GetScene();

	const Entity player = editorScene.CreateEntity("Player");
	const Entity sword = editorScene.CreateEntity("Sword", player);
	const UUID swordID = sword.GetUUID();
	CHECK(GetSceneNames(scene) == Names{ "Main Camera", "Player", "Sword" });
	CHECK(editorScene.GetSelectedEntity() == sword);
	CHECK(editorScene.GetUndoName() == "Create Sword");
	CHECK(editorScene.HasUnsavedChanges());

	editorScene.Undo();
	CHECK(GetSceneNames(scene) == Names{ "Main Camera", "Player" });
	CHECK_FALSE(editorScene.GetSelectedEntity());
	CHECK(editorScene.GetUndoName() == "Create Player");
	CHECK(editorScene.GetRedoName() == "Create Sword");

	editorScene.Undo();
	CHECK(GetSceneNames(scene) == Names{ "Main Camera" });
	CHECK_FALSE(editorScene.CanUndo());
	CHECK_FALSE(editorScene.HasUnsavedChanges());

	// The entities come back as they were, under the identifiers they had.
	editorScene.Redo();
	editorScene.Redo();
	CHECK(GetSceneNames(scene) == Names{ "Main Camera", "Player", "Sword" });
	const Entity restored = scene.FindEntity(swordID);
	REQUIRE(restored);
	CHECK(restored.GetParent().GetName() == "Player");
	CHECK(editorScene.GetSelectedEntity() == restored);
	CHECK_FALSE(editorScene.CanRedo());

	// Redoing what is not there does nothing.
	editorScene.Redo();
	CHECK(GetSceneNames(scene) == Names{ "Main Camera", "Player", "Sword" });
}

TEST_CASE("Entities that the editor destroys come back with everything below them", "[editor][scene]")
{
	EditorScene editorScene = MakeEditorScene([](Scene& scene)
	{
		const Entity player = CreateEntityWithEverything(scene, "Player", 1);
		CreateEntityWithEverything(scene, "Sword", 2).SetParent(player, false);
		const Entity shield = CreateEntityWithEverything(scene, "Shield", 3);
		shield.SetParent(player, false);
		CreateEntityWithEverything(scene, "Strap", 4).SetParent(shield, false);
		CreateEntityWithEverything(scene, "Enemy", 5);
	});
	Scene& scene = *editorScene.GetScene();
	const Ref<Scene> original = Scene::Copy(scene);

	editorScene.SelectEntity(scene.FindEntityByName("Shield"));
	editorScene.DestroyEntity(scene.FindEntityByName("Player"));
	CHECK(GetSceneNames(scene) == Names{ "Enemy" });
	CHECK_FALSE(editorScene.GetSelectedEntity());
	CHECK(editorScene.GetUndoName() == "Delete Player");

	editorScene.Undo();
	CheckSameScene(scene, *original);
	CHECK(editorScene.GetSelectedEntity().GetName() == "Shield");

	editorScene.Redo();
	CHECK(GetSceneNames(scene) == Names{ "Enemy" });

	editorScene.Undo();
	CheckSameScene(scene, *original);
}

TEST_CASE("Copies that the editor makes come right after what they copy", "[editor][scene]")
{
	EditorScene editorScene = MakeEditorScene([](Scene& scene)
	{
		const Entity player = CreateEntityWithEverything(scene, "Player", 1);
		CreateEntityWithEverything(scene, "Sword", 2).SetParent(player, false);
		CreateEntityWithEverything(scene, "Enemy", 3);
	});
	Scene& scene = *editorScene.GetScene();
	const Ref<Scene> original = Scene::Copy(scene);

	const Entity copy = editorScene.DuplicateEntity(scene.FindEntityByName("Player"));
	CHECK(GetSceneNames(scene) == Names{ "Player", "Sword", "Player", "Sword", "Enemy" });
	CHECK(editorScene.GetSelectedEntity() == copy);
	CHECK(copy.GetSiblingIndex() == 1);
	CheckSameEntities(GetHierarchy(copy), GetHierarchy(scene.FindEntityByName("Player")), false);
	const Ref<Scene> duplicated = Scene::Copy(scene);

	editorScene.Undo();
	CheckSameScene(scene, *original);

	editorScene.Redo();
	CheckSameScene(scene, *duplicated);
}

TEST_CASE("Entities that the editor moves stay where they are in the world", "[editor][scene]")
{
	EditorScene editorScene = MakeEditorScene([](Scene& scene)
	{
		const Entity player = scene.CreateEntity("Player");
		player.GetComponent<TransformComponent>().Translation = { 10.0f, 0.0f, 0.0f };
		player.GetComponent<TransformComponent>().Scale = { 2.0f, 2.0f };
		scene.CreateEntity("Sword").SetParent(player, false);
		scene.CreateEntity("Shield").SetParent(player, false);
		const Entity gem = scene.CreateEntity("Gem");
		gem.GetComponent<TransformComponent>().Translation = { 4.0f, 2.0f, 0.0f };
	});
	Scene& scene = *editorScene.GetScene();
	const Ref<Scene> original = Scene::Copy(scene);
	const Entity player = scene.FindEntityByName("Player");
	const Entity gem = scene.FindEntityByName("Gem");

	REQUIRE(editorScene.MoveEntity(gem, player, 1));
	CHECK(GetChildNames(scene, player) == Names{ "Sword", "Gem", "Shield" });
	CHECK(glm::vec3(gem.GetWorldTransform()[3]) == glm::vec3(4.0f, 2.0f, 0.0f));
	CHECK(gem.GetComponent<TransformComponent>().Translation == glm::vec3(-3.0f, 1.0f, 0.0f));
	CHECK(editorScene.GetUndoName() == "Move Gem");

	// Among the same siblings, the place is the one it ends up in.
	REQUIRE(editorScene.MoveEntity(gem, player, 0));
	CHECK(GetChildNames(scene, player) == Names{ "Gem", "Sword", "Shield" });
	REQUIRE(editorScene.MoveEntity(gem, player, std::numeric_limits<size_t>::max()));
	CHECK(GetChildNames(scene, player) == Names{ "Sword", "Shield", "Gem" });

	// Nothing can go below itself.
	CHECK_FALSE(editorScene.MoveEntity(player, gem, 0));
	CHECK_FALSE(editorScene.MoveEntity(player, player, 0));
	CHECK(editorScene.GetUndoName() == "Move Gem");

	editorScene.Undo();
	editorScene.Undo();
	editorScene.Undo();
	CheckSameScene(scene, *original);
	CHECK_FALSE(editorScene.CanUndo());
}

TEST_CASE("Names, activity and components that the editor changes can be undone", "[editor][scene]")
{
	EditorScene editorScene;
	Scene& scene = *editorScene.GetScene();
	const Entity entity = editorScene.CreateEntity("Player");

	editorScene.RenameEntity(entity, "Hero");
	CHECK(entity.GetName() == "Hero");
	CHECK(editorScene.GetUndoName() == "Rename Player");

	editorScene.SetEntityActive(entity, false);
	CHECK_FALSE(entity.IsActive());
	CHECK(editorScene.GetUndoName() == "Deactivate Hero");

	SpriteRendererComponent& sprite = editorScene.AddComponent<SpriteRendererComponent>(entity);
	sprite.Color = { 1.0f, 0.0f, 0.0f, 1.0f };
	CHECK(editorScene.GetUndoName() == "Add Sprite Renderer");

	editorScene.RemoveComponent<SpriteRendererComponent>(entity);
	CHECK_FALSE(entity.HasComponent<SpriteRendererComponent>());
	CHECK(editorScene.GetUndoName() == "Remove Sprite Renderer");

	// The component comes back as it was when it was removed.
	editorScene.Undo();
	REQUIRE(entity.HasComponent<SpriteRendererComponent>());
	CHECK(entity.GetComponent<SpriteRendererComponent>().Color == glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));

	editorScene.Undo();
	CHECK_FALSE(entity.HasComponent<SpriteRendererComponent>());

	editorScene.Undo();
	CHECK(entity.IsActive());

	editorScene.Undo();
	CHECK(entity.GetName() == "Player");

	editorScene.SetAmbientColor({ 0.25f, 0.5f, 0.75f });
	CHECK(scene.GetAmbientColor() == glm::vec3(0.25f, 0.5f, 0.75f));
	CHECK(editorScene.GetUndoName() == "Change Ambient Color");
	editorScene.Undo();
	CHECK(scene.GetAmbientColor() == glm::vec3(1.0f));
	editorScene.Redo();
	CHECK(scene.GetAmbientColor() == glm::vec3(0.25f, 0.5f, 0.75f));
}

TEST_CASE("Changes that tools make to entities themselves become one step", "[editor][scene]")
{
	EditorScene editorScene;
	const Entity entity = editorScene.CreateEntity("Player");
	TransformComponent& transform = entity.GetComponent<TransformComponent>();

	// A drag that goes on over many frames is one step.
	editorScene.BeginChange("Move Player");
	CHECK(editorScene.IsChanging());
	CHECK(editorScene.HasUnsavedChanges());
	editorScene.Record(entity);
	for (int frame = 1; frame <= 10; frame++)
	{
		transform.Translation.x = (float)frame;
		editorScene.Record(entity);
	}
	editorScene.EndChange();
	CHECK_FALSE(editorScene.IsChanging());
	CHECK(editorScene.GetUndoName() == "Move Player");

	editorScene.Undo();
	CHECK(entity.GetComponent<TransformComponent>().Translation.x == 0.0f);
	CHECK(editorScene.GetUndoName() == "Create Player");
	editorScene.Redo();
	CHECK(entity.GetComponent<TransformComponent>().Translation.x == 10.0f);

	// A change that changes nothing is no step.
	editorScene.BeginChange("Nothing");
	editorScene.Record(entity);
	editorScene.RecordAmbientColor();
	editorScene.EndChange();
	CHECK(editorScene.GetUndoName() == "Move Player");

	// A state taken before the change began counts as well.
	const EntitySnapshot before = EntitySnapshot::Capture(entity);
	entity.GetComponent<TransformComponent>().Rotation = 1.0f;
	editorScene.BeginChange("Turn Player");
	editorScene.Record(before);
	editorScene.EndChange();
	editorScene.Undo();
	CHECK(entity.GetComponent<TransformComponent>().Rotation == 0.0f);

	// Undoing ends a change that is open, which becomes the step that is undone.
	editorScene.BeginChange("Scale Player");
	editorScene.Record(entity);
	entity.GetComponent<TransformComponent>().Scale = { 3.0f, 3.0f };
	editorScene.Undo();
	CHECK_FALSE(editorScene.IsChanging());
	CHECK(entity.GetComponent<TransformComponent>().Scale == glm::vec2(1.0f, 1.0f));
	CHECK(editorScene.GetRedoName() == "Scale Player");
}

TEST_CASE("Undoing puts entities back in the places they had among their siblings", "[editor][scene]")
{
	EditorScene editorScene = MakeEditorScene([](Scene& scene)
	{
		const Entity parent = scene.CreateEntity("Parent");
		for (const char* name : { "A", "B", "C", "D", "E" })
			scene.CreateEntity(name).SetParent(parent, false);
	});
	Scene& scene = *editorScene.GetScene();
	const Entity parent = scene.FindEntityByName("Parent");
	const Ref<Scene> original = Scene::Copy(scene);
	const auto find = [&](const char* name)
	{
		return scene.FindEntityByName(name);
	};

	SECTION("entities that go from different places")
	{
		editorScene.BeginChange("Delete");
		editorScene.RecordHierarchy(find("B"));
		editorScene.RecordHierarchy(find("D"));
		scene.DestroyEntity(find("B"));
		scene.DestroyEntity(find("D"));
		editorScene.EndChange();
		CHECK(GetChildNames(scene, parent) == Names{ "A", "C", "E" });

		editorScene.Undo();
		CheckSameScene(scene, *original);
		editorScene.Redo();
		CHECK(GetChildNames(scene, parent) == Names{ "A", "C", "E" });
	}

	SECTION("an entity that goes while another one takes its place")
	{
		editorScene.BeginChange("Replace");
		editorScene.RecordHierarchy(find("A"));
		editorScene.Record(find("E"));
		scene.DestroyEntity(find("A"));
		find("E").SetSiblingIndex(1);
		editorScene.EndChange();
		CHECK(GetChildNames(scene, parent) == Names{ "B", "E", "C", "D" });

		editorScene.Undo();
		CheckSameScene(scene, *original);
		editorScene.Redo();
		CHECK(GetChildNames(scene, parent) == Names{ "B", "E", "C", "D" });
	}

	SECTION("entities that trade places with others that stay where they are")
	{
		editorScene.BeginChange("Reorder");
		editorScene.Record(find("E"));
		editorScene.Record(find("B"));
		find("E").SetSiblingIndex(0);
		find("B").SetSiblingIndex(4);
		editorScene.EndChange();
		CHECK(GetChildNames(scene, parent) == Names{ "E", "A", "C", "D", "B" });

		editorScene.Undo();
		CheckSameScene(scene, *original);
		editorScene.Redo();
		CHECK(GetChildNames(scene, parent) == Names{ "E", "A", "C", "D", "B" });
	}

	SECTION("a parent and a child that change roles")
	{
		editorScene.BeginChange("Swap");
		editorScene.Record(parent);
		editorScene.Record(find("C"));
		find("C").SetParent(Entity(), false);
		parent.SetParent(find("C"), false);
		editorScene.EndChange();
		CHECK(GetSceneNames(scene) == Names{ "C", "Parent", "A", "B", "D", "E" });

		editorScene.Undo();
		CheckSameScene(scene, *original);
		editorScene.Redo();
		CHECK(GetSceneNames(scene) == Names{ "C", "Parent", "A", "B", "D", "E" });
	}
}

TEST_CASE("The editor knows whether a scene has changes that are not saved", "[editor][scene]")
{
	EditorScene editorScene = MakeEditorScene([](Scene& scene)
	{
		scene.CreateEntity("Player");
	});
	const Entity player = editorScene.GetScene()->FindEntityByName("Player");
	CHECK_FALSE(editorScene.HasUnsavedChanges());

	editorScene.RenameEntity(player, "Hero");
	CHECK(editorScene.HasUnsavedChanges());
	editorScene.Undo();
	CHECK_FALSE(editorScene.HasUnsavedChanges());
	editorScene.Redo();
	CHECK(editorScene.HasUnsavedChanges());

	// A change after an undo takes the place of what was undone.
	editorScene.Undo();
	editorScene.RenameEntity(player, "Villain");
	CHECK(editorScene.HasUnsavedChanges());
	CHECK_FALSE(editorScene.CanRedo());
	editorScene.Undo();
	CHECK_FALSE(editorScene.HasUnsavedChanges());
	editorScene.Redo();
	CHECK(editorScene.HasUnsavedChanges());
}

TEST_CASE("The history of a scene in the editor forgets its oldest steps", "[editor][scene]")
{
	EditorScene editorScene;
	const Entity entity = editorScene.CreateEntity("0");
	for (size_t step = 1; step <= EditorScene::MaxHistory; step++)
		editorScene.RenameEntity(entity, std::to_string(step));

	// The step that created the entity is forgotten; undoing all the others renames it back
	// to the name it was created with.
	size_t undone = 0;
	while (editorScene.CanUndo())
	{
		editorScene.Undo();
		undone++;
	}
	CHECK(undone == EditorScene::MaxHistory);
	CHECK(entity.GetName() == "0");
	CHECK(editorScene.HasUnsavedChanges());
}

TEST_CASE("Hierarchies in the editor can be deeper than the call stack", "[editor][scene]")
{
	EditorScene editorScene;
	Scene& scene = *editorScene.GetScene();

	Entity parent = scene.CreateEntity("Root");
	const Entity root = parent;
	for (size_t level = 1; level < SmallStackDepth; level++)
	{
		const Entity child = scene.CreateEntity("Level");
		child.SetParent(parent, false);
		parent = child;
	}
	const Entity deepest = parent;
	const UUID deepestID = deepest.GetUUID();

	RunWithSmallStack([&]()
	{
		editorScene.DestroyEntity(root);
		CHECK(scene.GetEntityCount() == 1);

		editorScene.Undo();
		CHECK(scene.GetEntityCount() == SmallStackDepth + 1);
		const Entity restored = scene.FindEntity(deepestID);
		REQUIRE(restored);
		CHECK(restored.IsDescendantOf(scene.FindEntityByName("Root")));

		const Entity copy = editorScene.DuplicateEntity(scene.FindEntityByName("Root"));
		CHECK(scene.GetEntityCount() == 2 * SmallStackDepth + 1);
		CHECK(GetHierarchy(copy).size() == SmallStackDepth);
		editorScene.Undo();
		CHECK(scene.GetEntityCount() == SmallStackDepth + 1);
	});
}

TEST_CASE("Scenes follow their files when they move or are deleted", "[editor][scene][project]")
{
	const Ref<Project> project = Project::Create(CreateCleanDirectory("EditorScene-FileMoved"), "Moving");
	REQUIRE(project);
	const ScopedActiveProject active(project);

	EditorScene editorScene;
	{
		const ScopedErrorCounter errors;
		CHECK_THROWS_AS(editorScene.OnFileMoved("Scenes/Level.stscene"), AssertionException);
		CHECK(errors.GetErrorCount() == 1);
	}
	REQUIRE(editorScene.SaveAs("Scenes/Level.stscene"));
	REQUIRE_FALSE(editorScene.HasUnsavedChanges());

	editorScene.OnFileMoved("Levels/Stage.stscene");
	CHECK(editorScene.GetPath() == "Levels/Stage.stscene");
	CHECK(editorScene.GetName() == "Stage");
	CHECK_FALSE(editorScene.HasUnsavedChanges());
	{
		const ScopedErrorCounter errors;
		CHECK_THROWS_AS(editorScene.OnFileMoved("Levels/Stage.txt"), AssertionException);
		CHECK(errors.GetErrorCount() == 1);
	}

	editorScene.OnFileDeleted();
	CHECK(editorScene.GetPath().empty());
	CHECK(editorScene.HasUnsavedChanges());
	editorScene.CreateEntity("Rock");
	editorScene.Undo();
	CHECK(editorScene.HasUnsavedChanges());

	REQUIRE(editorScene.SaveAs("Scenes/Level.stscene"));
	CHECK_FALSE(editorScene.HasUnsavedChanges());
}

TEST_CASE("A scene whose file no longer holds it has unsaved changes", "[editor][scene]")
{
	EditorScene unsaved;
	{
		const ScopedErrorCounter errors;
		CHECK_THROWS_AS(unsaved.OnFileOutdated(), AssertionException);
		CHECK(errors.GetErrorCount() == 1);
	}

	EditorScene editorScene(CreateRef<Scene>(), "Scenes/Level.stscene");
	REQUIRE_FALSE(editorScene.HasUnsavedChanges());
	editorScene.OnFileOutdated();
	CHECK(editorScene.HasUnsavedChanges());
	CHECK(editorScene.GetPath() == "Scenes/Level.stscene");

	// No state of its history is in its file.
	editorScene.CreateEntity("Rock");
	editorScene.Undo();
	CHECK(editorScene.HasUnsavedChanges());
}

TEST_CASE("The scene and its history follow the files that move", "[editor][scene]")
{
	const Ref<Scene> scene = CreateRef<Scene>();
	const Entity ship = scene->CreateEntity("Ship");
	ship.AddComponent<SpriteRendererComponent>().Texture = "Textures/Ship.png";
	EditorScene editorScene(scene, "Scenes/Level.stscene");
	const auto paint = [&](std::string_view path)
	{
		editorScene.BeginChange("Paint Ship");
		editorScene.Record(ship);
		ship.GetComponent<SpriteRendererComponent>().Texture = path;
		editorScene.EndChange();
	};
	const auto getTexture = [&]() { return ship.GetComponent<SpriteRendererComponent>().Texture.GetPath(); };

	// A step to undo and one to redo.
	paint("Textures/Hero.png");
	paint("Textures/Wreck.png");
	editorScene.Undo();
	REQUIRE(editorScene.HasUnsavedChanges());

	CHECK(editorScene.FollowAsset("Textures", "Art"));
	CHECK(getTexture() == "Art/Hero.png");
	CHECK(editorScene.HasUnsavedChanges());
	CHECK(editorScene.GetUndoName() == "Paint Ship");
	editorScene.Redo();
	CHECK(getTexture() == "Art/Wreck.png");
	editorScene.Undo();
	editorScene.Undo();
	CHECK(getTexture() == "Art/Ship.png");
	CHECK_FALSE(editorScene.HasUnsavedChanges());

	// The scene stays as saved as it was, as its file is to follow as well.
	CHECK(editorScene.FollowAsset("Art", "Pictures"));
	CHECK(getTexture() == "Pictures/Ship.png");
	CHECK_FALSE(editorScene.HasUnsavedChanges());
	CHECK_FALSE(editorScene.FollowAsset("Sounds", "Audio"));
	editorScene.Redo();
	CHECK(getTexture() == "Pictures/Hero.png");

	// A change that is open follows as well.
	editorScene.BeginChange("Paint Ship");
	editorScene.Record(ship);
	ship.GetComponent<SpriteRendererComponent>().Texture = "Pictures/Ghost.png";
	CHECK(editorScene.FollowAsset("Pictures", "Art"));
	CHECK(getTexture() == "Art/Ghost.png");
	CHECK(editorScene.IsChanging());
	editorScene.EndChange();
	editorScene.Undo();
	CHECK(getTexture() == "Art/Hero.png");
	editorScene.Redo();
	CHECK(getTexture() == "Art/Ghost.png");
}

TEST_CASE("The editor saves scenes into the project and opens them from there", "[editor][scene][project]")
{
	const Ref<Project> project = Project::Create(CreateCleanDirectory("EditorScene-Save"), "Saving");
	REQUIRE(project);
	const ScopedActiveProject active(project);

	EditorScene editorScene;
	const Entity player = editorScene.CreateEntity("Player");
	CreateEntityWithEverything(*editorScene.GetScene(), "Everything", 1).SetParent(player, false);
	CHECK(editorScene.HasUnsavedChanges());

	{
		const ScopedErrorCounter errors;
		REQUIRE(editorScene.SaveAs("Scenes/../Scenes/Level.stscene"));
		CHECK(errors.GetErrorCount() == 0);
	}
	CHECK(editorScene.GetPath() == "Scenes/Level.stscene");
	CHECK(editorScene.GetName() == "Level");
	CHECK_FALSE(editorScene.HasUnsavedChanges());
	CHECK(FileSystem::IsFile(project->GetAssetDirectory() / "Scenes" / "Level.stscene"));
	CHECK(AssetManager::Exists("Scenes/Level.stscene"));

	editorScene.RenameEntity(player, "Hero");
	CHECK(editorScene.HasUnsavedChanges());
	REQUIRE(editorScene.Save());
	CHECK_FALSE(editorScene.HasUnsavedChanges());

	// Once the history has gone another way, the step that was saved is out of reach, and so
	// is knowing that the scene is as its file is.
	editorScene.Undo();
	CHECK(editorScene.HasUnsavedChanges());
	editorScene.SetEntityActive(player, false);
	editorScene.Undo();
	CHECK(editorScene.HasUnsavedChanges());
	editorScene.RenameEntity(player, "Hero");
	CHECK(editorScene.HasUnsavedChanges());
	REQUIRE(editorScene.Save());
	CHECK_FALSE(editorScene.HasUnsavedChanges());

	// Opened by any spelling of its path, the scene has the name its file has.
	const Scope<EditorScene> opened = EditorScene::Open("scenes/LEVEL.stscene");
	REQUIRE(opened);
	CHECK(opened->GetPath() == "Scenes/Level.stscene");
	CHECK_FALSE(opened->HasUnsavedChanges());
	CHECK_FALSE(opened->CanUndo());
	CheckSameScene(*opened->GetScene(), *editorScene.GetScene());

	// Saved by any spelling of its path, it goes into the file there is, whose name stays as
	// it was: a file system that tells case apart gets no second file of the same asset path.
	{
		const ScopedErrorCounter errors;
		REQUIRE(editorScene.SaveAs("SCENES/level.stscene"));
		CHECK(errors.GetErrorCount() == 0);
	}
	CHECK(editorScene.GetPath() == "Scenes/Level.stscene");
	CHECK(FileSystem::ListFiles(project->GetAssetDirectory(), true) == std::vector<std::filesystem::path>{ std::filesystem::path("Scenes") / "Level.stscene" });
}

TEST_CASE("The editor refuses to save scenes where they cannot go", "[editor][scene][project]")
{
	EditorScene editorScene;
	const ScopedErrorCounter errors;

	// Nowhere yet, and without a project.
	CHECK_FALSE(editorScene.Save());
	CHECK_FALSE(editorScene.SaveAs("Scenes/Level.stscene"));
	CHECK(errors.GetErrorCount() == 2);

	const Ref<Project> project = Project::Create(CreateCleanDirectory("EditorScene-Refuse"), "Refusing");
	REQUIRE(project);
	const ScopedActiveProject active(project);

	// Nowhere that the assets cannot have a file, as IsScenePath says first.
	for (const char* path : { "Level.txt", "Level", "../Level.stscene", "C:/Level.stscene", "", ".hidden/Level.stscene", "Scenes/.stscene", "Scenes/__pycache__/Level.stscene", "Old.meta/Level.stscene" })
	{
		INFO(path);
		CHECK_FALSE(EditorScene::IsScenePath(path));
		CHECK_FALSE(editorScene.SaveAs(path));
	}
	CHECK(errors.GetErrorCount() == 11);
	CHECK(editorScene.GetPath().empty());
	CHECK(FileSystem::ListFiles(project->GetAssetDirectory(), true).empty());
	CHECK(EditorScene::IsScenePath("Scenes/Levels/Level 1.stscene"));

	CHECK_FALSE(EditorScene::Open("Scenes/Missing.stscene"));
	CHECK(errors.GetErrorCount() == 12);
}

TEST_CASE("The editor puts copies of prefabs into scenes", "[editor][scene][prefab]")
{
	const Ref<Project> project = Project::Create(CreateCleanDirectory("EditorScene-Prefab"), "Prefabs");
	REQUIRE(project);
	{
		Scene source;
		const Entity enemy = CreateEntityWithEverything(source, "Enemy", 1);
		CreateEntityWithEverything(source, "Gun", 2).SetParent(enemy, false);
		WriteProjectFile(*project, "Prefabs/Enemy.stprefab", Prefab::Create(enemy)->Serialize());
	}
	project->GetAssetSource()->Refresh();
	const ScopedActiveProject active(project);

	EditorScene editorScene;
	Scene& scene = *editorScene.GetScene();
	const Entity group = editorScene.CreateEntity("Enemies");

	const Entity instance = editorScene.InstantiatePrefab("Prefabs/Enemy.stprefab", group);
	REQUIRE(instance);
	const float depth = instance.GetComponent<TransformComponent>().Translation.z;
	CHECK(GetSceneNames(scene) == Names{ "Main Camera", "Enemies", "Enemy", "Gun" });
	CHECK(editorScene.GetSelectedEntity() == instance);
	CHECK(editorScene.GetUndoName() == "Instantiate Enemy");

	editorScene.Undo();
	CHECK(GetSceneNames(scene) == Names{ "Main Camera", "Enemies" });
	editorScene.Redo();
	CHECK(GetSceneNames(scene) == Names{ "Main Camera", "Enemies", "Enemy", "Gun" });

	// Put somewhere in the world: the last root, with its root there.
	const Entity placed = editorScene.InstantiatePrefab("Prefabs/Enemy.stprefab", glm::vec2(3.0f, -4.0f));
	REQUIRE(placed);
	CHECK(GetSceneNames(scene) == Names{ "Main Camera", "Enemies", "Enemy", "Gun", "Enemy", "Gun" });
	CHECK(GetChildNames(scene) == Names{ "Main Camera", "Enemies", "Enemy" });
	CHECK(editorScene.GetSelectedEntity() == placed);
	const glm::vec3& translation = placed.GetComponent<TransformComponent>().Translation;
	CHECK(translation == glm::vec3(3.0f, -4.0f, depth));
	CHECK(editorScene.GetUndoName() == "Instantiate Enemy");
	editorScene.Undo();
	CHECK(GetSceneNames(scene) == Names{ "Main Camera", "Enemies", "Enemy", "Gun" });

	// Put somewhere below a parent, which is where the position is taken.
	group.GetComponent<TransformComponent>().Translation = { 10.0f, 0.0f, 0.0f };
	const Entity below = editorScene.InstantiatePrefab("Prefabs/Enemy.stprefab", group, glm::vec2(-1.0f, 2.0f));
	REQUIRE(below);
	CHECK(GetSceneNames(scene) == Names{ "Main Camera", "Enemies", "Enemy", "Gun", "Enemy", "Gun" });
	CHECK(below.GetParent() == group);
	CHECK(below.GetSiblingIndex() == 1);
	CHECK(editorScene.GetSelectedEntity() == below);
	CHECK(below.GetComponent<TransformComponent>().Translation == glm::vec3(-1.0f, 2.0f, depth));
	CHECK(below.GetWorldTransform()[3] == glm::vec4(9.0f, 2.0f, depth, 1.0f));
	CHECK(editorScene.GetUndoName() == "Instantiate Enemy");
	editorScene.Undo();
	CHECK(GetSceneNames(scene) == Names{ "Main Camera", "Enemies", "Enemy", "Gun" });

	// The missing file is reported once (see AssetManager).
	const ScopedErrorCounter errors;
	CHECK_FALSE(editorScene.InstantiatePrefab("Prefabs/Missing.stprefab"));
	CHECK_FALSE(editorScene.InstantiatePrefab("Prefabs/Missing.stprefab", glm::vec2(0.0f)));
	CHECK(errors.GetErrorCount() == 1);
	CHECK_THROWS_AS(editorScene.InstantiatePrefab("Prefabs/Enemy.stprefab", glm::vec2(std::numeric_limits<float>::infinity(), 0.0f)), AssertionException);
	CHECK_THROWS_AS(editorScene.InstantiatePrefab("Prefabs/Enemy.stprefab", group, glm::vec2(0.0f, std::numeric_limits<float>::quiet_NaN())), AssertionException);
	Scene other;
	CHECK_THROWS_AS(editorScene.InstantiatePrefab("Prefabs/Enemy.stprefab", other.CreateEntity("Elsewhere"), glm::vec2(0.0f)), AssertionException);
	CHECK(errors.GetErrorCount() == 4);
	CHECK(GetSceneNames(scene) == Names{ "Main Camera", "Enemies", "Enemy", "Gun" });
	CHECK(editorScene.GetUndoName() == "Instantiate Enemy");
}

TEST_CASE_METHOD(GraphicsFixture, "The editor makes sprites of textures", "[editor][scene]")
{
	const ScopedAssetDirectory assets("EditorScene-Sprite");
	assets.WriteImage("Textures/Wide Box.png", Image(30, 10));
	EditorScene editorScene;
	Scene& scene = *editorScene.GetScene();

	// Named after the file, where it is put, in the shape of the texture and a unit wide.
	const Entity sprite = editorScene.CreateSprite("Textures/Wide Box.png", { 2.0f, -1.0f });
	REQUIRE(sprite);
	CHECK(GetSceneNames(scene) == Names{ "Main Camera", "Wide Box" });
	CHECK(editorScene.GetSelectedEntity() == sprite);
	CHECK(editorScene.GetUndoName() == "Create Wide Box");
	CHECK(sprite.GetComponent<TransformComponent>().Translation == glm::vec3(2.0f, -1.0f, 0.0f));
	{
		const SpriteRendererComponent& component = sprite.GetComponent<SpriteRendererComponent>();
		CHECK(component.Texture.GetPath() == "Textures/Wide Box.png");
		CHECK(component.PixelsPerUnit == 30.0f);
		CHECK(component.GetSize() == glm::vec2(1.0f, 1.0f / 3.0f));
		CHECK(component.Color == glm::vec4(1.0f));
	}

	editorScene.Undo();
	CHECK(GetSceneNames(scene) == Names{ "Main Camera" });
	editorScene.Redo();
	REQUIRE(GetSceneNames(scene) == Names{ "Main Camera", "Wide Box" });
	CHECK(scene.FindEntityByName("Wide Box").GetComponent<SpriteRendererComponent>().PixelsPerUnit == 30.0f);

	// A texture that cannot be loaded leaves the sprite a unit wide and high.
	ExpectErrors(1);
	const Entity missing = editorScene.CreateSprite("Textures/Missing.png", { 0.0f, 0.0f });
	REQUIRE(missing);
	CHECK(missing.GetName() == "Missing");
	CHECK(missing.GetComponent<SpriteRendererComponent>().Texture.GetPath() == "Textures/Missing.png");
	CHECK(missing.GetComponent<SpriteRendererComponent>().PixelsPerUnit == 0.0f);
	CHECK(editorScene.GetUndoName() == "Create Missing");

	ExpectErrors(1);
	CHECK_THROWS_AS(editorScene.CreateSprite("Textures/Wide Box.png", { 0.0f, std::numeric_limits<float>::quiet_NaN() }), AssertionException);
	CHECK(GetSceneNames(scene) == Names{ "Main Camera", "Wide Box", "Missing" });
}

TEST_CASE("The editor refuses entities of other scenes and changes that are not open", "[editor][scene]")
{
	EditorScene editorScene;
	Scene other;
	const Entity stranger = other.CreateEntity("Stranger");
	const Entity camera = editorScene.GetScene()->FindEntityByName("Main Camera");
	const ScopedErrorCounter errors;

	CHECK_THROWS_AS(editorScene.SelectEntity(stranger), AssertionException);
	CHECK_THROWS_AS(editorScene.DestroyEntity(stranger), AssertionException);
	CHECK_THROWS_AS(editorScene.CreateEntity("Child", stranger), AssertionException);
	CHECK_THROWS_AS(editorScene.MoveEntity(camera, stranger, 0), AssertionException);
	CHECK_THROWS_AS(editorScene.AddComponent<SpriteRendererComponent>(stranger), AssertionException);
	CHECK_THROWS_AS(editorScene.AddComponent<CameraComponent>(camera), AssertionException);
	CHECK_THROWS_AS(editorScene.RemoveComponent<SpriteRendererComponent>(camera), AssertionException);
	CHECK_FALSE(editorScene.IsChanging());

	CHECK_THROWS_AS(editorScene.EndChange(), AssertionException);
	CHECK_THROWS_AS(editorScene.Record(camera), AssertionException);
	CHECK_THROWS_AS(editorScene.RecordAmbientColor(), AssertionException);
	editorScene.BeginChange("Open");
	CHECK_THROWS_AS(editorScene.BeginChange("Again"), AssertionException);
	CHECK_THROWS_AS(editorScene.Record(stranger), AssertionException);
	editorScene.EndChange();

	CHECK(errors.GetErrorCount() == 12);
	CHECK_FALSE(editorScene.CanUndo());
}
