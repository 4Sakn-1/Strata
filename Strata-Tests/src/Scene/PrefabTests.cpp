#include "SceneTestUtils.h"
#include "TestUtils.h"

#include <Strata/Asset/AssetManager.h>
#include <Strata/Asset/AssetRef.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Prefab.h>
#include <Strata/Scene/SceneSerializer.h>

#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Names = std::vector<std::string>;

	// The name the prefabs of these tests are read under: it is what warnings start with.
	constexpr std::string_view c_FileName = "Test.stprefab";

	Ref<Prefab> ReadPrefab(std::string_view text)
	{
		return Prefab::Deserialize(text, c_FileName);
	}

	// An enemy with everything, a gun with a muzzle below it and a shadow:
	//
	//   Enemy
	//     Gun
	//       Muzzle
	//     Shadow
	Entity CreateEnemy(Scene& scene)
	{
		const Entity enemy = CreateEntityWithEverything(scene, "Enemy", 1);
		const Entity gun = CreateEntityWithEverything(scene, "Gun", 2);
		const Entity muzzle = scene.CreateEntity("Muzzle");
		const Entity shadow = CreateEntityWithEverything(scene, "Shadow", 3);
		gun.SetParent(enemy, false);
		muzzle.SetParent(gun, false);
		shadow.SetParent(enemy, false);
		return enemy;
	}

	// The names of what a prefab puts into a scene, in the order of the hierarchy.
	Names GetInstanceNames(const Prefab& prefab)
	{
		Scene scene;
		return GetNames(GetHierarchy(prefab.Instantiate(scene)));
	}

}

TEST_CASE("A prefab is made of an entity and everything below it", "[scene][prefab]")
{
	Scene scene;
	const Entity bystander = scene.CreateEntity("Bystander");
	const Entity enemy = CreateEnemy(scene);
	enemy.SetParent(bystander, false);

	const Ref<Prefab> prefab = Prefab::Create(enemy);

	REQUIRE(prefab);
	CHECK(prefab->GetName() == "Enemy");
	CHECK(prefab->GetEntityCount() == 4);
	CHECK(GetInstanceNames(*prefab) == Names{ "Enemy", "Gun", "Muzzle", "Shadow" });

	// The scene it was made from is as it was.
	CHECK(scene.GetEntityCount() == 5);
	CHECK(enemy.GetParent() == bystander);

	SECTION("a part of a hierarchy makes a prefab as well")
	{
		const Ref<Prefab> gun = Prefab::Create(enemy.GetChild(0));
		REQUIRE(gun);
		CHECK(gun->GetName() == "Gun");
		CHECK(gun->GetEntityCount() == 2);
		CHECK(GetInstanceNames(*gun) == Names{ "Gun", "Muzzle" });
	}

	SECTION("the prefab is a copy: what it was made from can change or go")
	{
		Scene before;
		const std::vector<Entity> expected = GetHierarchy(prefab->Instantiate(before));

		enemy.SetName("Changed");
		enemy.GetComponent<SpriteRendererComponent>().SortingLayer = 99;
		enemy.RemoveComponent<Light2DComponent>();
		scene.DestroyEntity(enemy.GetChild(0));

		Scene after;
		CheckSameEntities(GetHierarchy(prefab->Instantiate(after)), expected, false);
		CHECK(prefab->GetName() == "Enemy");

		scene.DestroyEntity(bystander);
		CHECK(prefab->GetEntityCount() == 4);
		CHECK(GetInstanceNames(*prefab) == Names{ "Enemy", "Gun", "Muzzle", "Shadow" });
	}

	SECTION("only an entity that exists makes a prefab")
	{
		scene.DestroyEntity(enemy);
		CHECK_THROWS_AS(Prefab::Create(enemy), AssertionException);
		CHECK_THROWS_AS(Prefab::Create(Entity()), AssertionException);
	}
}

TEST_CASE("Prefabs put copies of their entities into scenes", "[scene][prefab]")
{
	Scene source;
	const Entity enemy = CreateEnemy(source);
	const Ref<Prefab> prefab = Prefab::Create(enemy);
	REQUIRE(prefab);

	Scene scene;
	const Entity resident = scene.CreateEntity("Resident");

	SECTION("as roots")
	{
		const Entity instance = prefab->Instantiate(scene);

		REQUIRE(instance.IsValid());
		CHECK(instance.GetScene() == &scene);
		CHECK(scene.GetEntityCount() == 5);
		CHECK(GetNames(scene.GetRootEntities()) == Names{ "Resident", "Enemy" });
		CHECK_FALSE(instance.GetParent().IsValid());

		// Everything about the entities is as it was when the prefab was made, the transform
		// of the one at the top included. Only the identifiers are new.
		CheckSameEntities(GetHierarchy(instance), GetHierarchy(enemy), false);
	}

	SECTION("as children")
	{
		const Entity first = scene.CreateEntity("First child");
		first.SetParent(resident);

		const Entity instance = prefab->Instantiate(scene, resident);

		CHECK(instance.GetParent() == resident);
		CHECK(GetNames(resident.GetChildren()) == Names{ "First child", "Enemy" });
		CHECK(GetNames(scene.GetRootEntities()) == Names{ "Resident" });
		CheckSameEntities(GetHierarchy(instance), GetHierarchy(enemy), false);
	}

	SECTION("as often as they are asked, every copy with identifiers of its own")
	{
		const Entity first = prefab->Instantiate(scene);
		const Entity second = prefab->Instantiate(scene);
		const Entity third = prefab->Instantiate(scene, second);

		CHECK(scene.GetEntityCount() == 13);
		CHECK(GetNames(scene.GetRootEntities()) == Names{ "Resident", "Enemy", "Enemy" });
		CHECK(GetNames(second.GetChildren()) == Names{ "Gun", "Shadow", "Enemy" });
		CHECK(third.GetParent() == second);
		CheckSameEntities(GetHierarchy(first), GetHierarchy(enemy), false);
		CheckSameEntities(GetHierarchy(third), GetHierarchy(enemy), false);

		// The copies do not have one identifier in common.
		std::unordered_set<UUID> identifiers;
		for (const Entity entity : GetAllEntities(scene))
			identifiers.insert(entity.GetUUID());
		CHECK(identifiers.size() == 13);
	}

	SECTION("the copies lead lives of their own")
	{
		const Entity first = prefab->Instantiate(scene);
		const Entity second = prefab->Instantiate(scene);

		first.SetName("Changed");
		first.GetComponent<TransformComponent>().Translation = { 50.0f, 50.0f, 50.0f };
		first.RemoveComponent<SpriteRendererComponent>();
		scene.DestroyEntity(first.GetChild(0));

		CheckSameEntities(GetHierarchy(second), GetHierarchy(enemy), false);
		CHECK(prefab->GetEntityCount() == 4);

		// And the prefab still makes what it made before.
		CheckSameEntities(GetHierarchy(prefab->Instantiate(scene)), GetHierarchy(enemy), false);
	}

	SECTION("into the scene they were made from")
	{
		const Entity instance = prefab->Instantiate(source, enemy);

		CHECK(instance.GetParent() == enemy);
		CHECK(source.GetEntityCount() == 8);
		CHECK(GetNames(enemy.GetChildren()) == Names{ "Gun", "Shadow", "Enemy" });
	}

	SECTION("only below an entity of the scene they are put into")
	{
		const Entity gone = scene.CreateEntity("Gone");
		scene.DestroyEntity(gone);

		CHECK_THROWS_AS(prefab->Instantiate(scene, enemy), AssertionException);
		CHECK_THROWS_AS(prefab->Instantiate(scene, gone), AssertionException);
		CHECK(scene.GetEntityCount() == 1);
		CHECK(source.GetEntityCount() == 4);
	}
}

TEST_CASE("Prefab files have a format that does not change by accident", "[scene][prefab]")
{
	// The form of a scene file, without what belongs to a scene as a whole.
	const std::string text =
		"{\n"
		"  \"Version\": 1,\n"
		"  \"Entities\": [\n"
		"    {\n"
		"      \"ID\": \"1\",\n"
		"      \"Name\": \"Enemy\",\n"
		"      \"Active\": true,\n"
		"      \"Transform\": {\n"
		"        \"Translation\": [1.0, 2.0, 0.0],\n"
		"        \"Rotation\": 0.0,\n"
		"        \"Scale\": [1.0, 1.0]\n"
		"      },\n"
		"      \"CircleRenderer\": {\n"
		"        \"Color\": [1.0, 0.0, 0.0, 1.0],\n"
		"        \"Thickness\": 1.0,\n"
		"        \"Fade\": 0.005,\n"
		"        \"Lit\": false,\n"
		"        \"Visible\": true,\n"
		"        \"SortingLayer\": 0,\n"
		"        \"OrderInLayer\": 0\n"
		"      }\n"
		"    },\n"
		"    {\n"
		"      \"ID\": \"2\",\n"
		"      \"Name\": \"Gun\",\n"
		"      \"Parent\": \"1\",\n"
		"      \"Active\": false,\n"
		"      \"Transform\": {\n"
		"        \"Translation\": [0.5, 0.0, 0.0],\n"
		"        \"Rotation\": 0.0,\n"
		"        \"Scale\": [1.0, 1.0]\n"
		"      }\n"
		"    }\n"
		"  ]\n"
		"}\n";

	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	const Ref<Prefab> prefab = ReadPrefab(text);
	REQUIRE(prefab);
	CHECK(prefab->GetName() == "Enemy");
	CHECK(prefab->GetEntityCount() == 2);
	CHECK(prefab->Serialize() == text);

	Scene scene;
	const Entity enemy = prefab->Instantiate(scene);
	REQUIRE(enemy.IsValid());
	CHECK(enemy.GetComponent<TransformComponent>().Translation == glm::vec3(1.0f, 2.0f, 0.0f));
	CHECK(enemy.GetComponent<CircleRendererComponent>().Color == glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
	REQUIRE(enemy.GetChildCount() == 1);
	CHECK(enemy.GetChild(0).GetName() == "Gun");
	CHECK_FALSE(enemy.GetChild(0).IsActive());

	// The identifiers of the file are those of the pattern, not of what is made after it.
	CHECK((uint64_t)enemy.GetUUID() != 1);
	CHECK((uint64_t)enemy.GetChild(0).GetUUID() != 2);

	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("Prefabs survive saving and loading", "[scene][prefab]")
{
	Scene source;
	const Entity enemy = CreateEnemy(source);
	const Ref<Prefab> prefab = Prefab::Create(enemy);
	REQUIRE(prefab);

	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	const std::string text = prefab->Serialize();
	const Ref<Prefab> loaded = ReadPrefab(text);

	REQUIRE(loaded);
	CHECK(loaded->GetName() == "Enemy");
	CHECK(loaded->GetEntityCount() == 4);
	CHECK(loaded->Serialize() == text);

	Scene scene;
	CheckSameEntities(GetHierarchy(loaded->Instantiate(scene)), GetHierarchy(enemy), false);

	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("Prefab files follow the folders and files that move", "[scene][prefab]")
{
	Scene source;
	const std::string text = Prefab::Create(CreateEnemy(source))->Serialize();

	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;
	const std::optional<std::string> followed = SceneSerializer::FollowAssetsInPrefab(text, "Scripts", "Code", c_FileName);
	REQUIRE(followed.has_value());

	// The text is that of the prefab, the identifiers of its entities included, with the
	// scripts of the enemy, the gun and the shadow in the folder where they are now. The
	// prefab has copies with identifiers of their own: the text is the one to compare with.
	const std::string file = "\"Scripts/Player.py\"";
	std::string expected = text;
	size_t scripts = 0;
	for (size_t at = expected.find(file); at != std::string::npos; at = expected.find(file, at))
	{
		expected.replace(at, file.size(), "\"Code/Player.py\"");
		scripts++;
	}
	REQUIRE(scripts == 3);
	CHECK(*followed == expected);
	CHECK(SceneSerializer::FollowAssetsInPrefab(text, "Sounds", "Audio", c_FileName) == text);

	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("A prefab file has one entity at its top", "[scene][prefab]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	// Further ones are taken to belong to the first, after the children it has.
	const Ref<Prefab> prefab = ReadPrefab(R"({
		"Entities": [
			{ "Name": "Child", "ID": "2", "Parent": "1" },
			{ "Name": "Top", "ID": "1" },
			{ "Name": "Second", "ID": "3" },
			{ "Name": "Third", "ID": "4" },
			{ "Name": "Grandchild", "ID": "5", "Parent": "3" }
		]
	})");
	REQUIRE(prefab);

	CHECK(prefab->GetName() == "Top");
	CHECK(prefab->GetEntityCount() == 5);
	CHECK(GetInstanceNames(*prefab) == Names{ "Top", "Child", "Second", "Grandchild", "Third" });

	Scene scene;
	const Entity top = prefab->Instantiate(scene);
	CHECK(GetNames(top.GetChildren()) == Names{ "Child", "Second", "Third" });
	CHECK(scene.GetRootEntities().size() == 1);

	CHECK(warnings.GetWarningCount() == 2);
	CHECK(warnings.GetLastWarning() == "Test.stprefab: a prefab has one entity at its top; 'Third' becomes a child of 'Top'");
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Prefab files are read as forgivingly as scene files", "[scene][prefab]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	SECTION("what is left out has its default")
	{
		const Ref<Prefab> prefab = ReadPrefab(R"({ "Entities": [{}] })");
		REQUIRE(prefab);
		CHECK(prefab->GetName() == "Entity");
		CHECK(prefab->GetEntityCount() == 1);
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("what belongs to a scene, or to another build, is skipped")
	{
		const Ref<Prefab> prefab = ReadPrefab(R"({
			"Version": 1,
			"Lighting": { "AmbientColor": [0, 0, 0] },
			"Thumbnail": "Enemy.png",
			"Entities": [{ "Name": "Enemy", "Health": 5 }]
		})");
		REQUIRE(prefab);
		CHECK(prefab->GetName() == "Enemy");
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("what cannot be used is said, with the name of the file")
	{
		const Ref<Prefab> prefab = ReadPrefab(R"({ "Entities": [{ "Name": "Enemy", "Transform": { "Rotation": "left" } }] })");
		REQUIRE(prefab);
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(warnings.GetLastWarning() == "Test.stprefab, entity 'Enemy', Transform: 'Rotation' is \"left\", not a number; the default is used");
	}

	SECTION("an entity at the top that names a parent has none")
	{
		const Ref<Prefab> prefab = ReadPrefab(R"({ "Entities": [{ "Name": "Enemy", "ID": "1", "Parent": "9" }, { "Name": "Gun", "ID": "2", "Parent": "1" }] })");
		REQUIRE(prefab);
		CHECK(GetInstanceNames(*prefab) == Names{ "Enemy", "Gun" });
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(warnings.GetLastWarning() == "Test.stprefab: 'Enemy' names the parent 9, which no entity of the file has; it is left without a parent");
	}

	SECTION("entities that name each other are taken apart")
	{
		const Ref<Prefab> prefab = ReadPrefab(R"({ "Entities": [{ "Name": "A", "ID": "1", "Parent": "2" }, { "Name": "B", "ID": "2", "Parent": "1" }] })");
		REQUIRE(prefab);
		CHECK(GetInstanceNames(*prefab) == Names{ "A", "B" });
		CHECK(warnings.GetWarningCount() == 1);
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Prefab files that cannot be used are refused", "[scene][prefab]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	SECTION("no text at all")
	{
		CHECK(ReadPrefab("") == nullptr);
	}

	SECTION("text that is not JSON")
	{
		CHECK(ReadPrefab("{ \"Entities\": [{ \"Name\": ") == nullptr);
	}

	SECTION("JSON that is not an object")
	{
		CHECK(ReadPrefab("[{ \"Name\": \"Enemy\" }]") == nullptr);
	}

	SECTION("a prefab of a newer version of the engine")
	{
		CHECK(ReadPrefab(R"({ "Version": 2, "Entities": [{}] })") == nullptr);
	}

	SECTION("a version that never existed")
	{
		CHECK(ReadPrefab(R"({ "Version": 0, "Entities": [{}] })") == nullptr);
	}

	SECTION("a file without entities")
	{
		CHECK(ReadPrefab("{}") == nullptr);
	}

	SECTION("a file with an empty list of entities")
	{
		CHECK(ReadPrefab(R"({ "Version": 1, "Entities": [] })") == nullptr);
	}

	CHECK(errors.GetErrorCount() == 1);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("A prefab file whose entities are all unusable holds no prefab", "[scene][prefab]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	CHECK(ReadPrefab(R"({ "Entities": [1, "two"] })") == nullptr);

	// A word about each entry, and one about the file.
	CHECK(warnings.GetWarningCount() == 2);
	CHECK(errors.GetErrorCount() == 1);
}

TEST_CASE("Prefabs are assets of a project", "[scene][prefab][asset]")
{
	const ScopedAssetDirectory assets("Prefab-Assets");

	Scene source;
	const Entity enemy = CreateEnemy(source);
	const Ref<Prefab> created = Prefab::Create(enemy);
	REQUIRE(created);

	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	// Not even the directory has to be there.
	const std::filesystem::path file = assets.GetDirectory() / "Prefabs" / "Enemy.stprefab";
	REQUIRE(created->Save(file));
	CHECK(FileSystem::ReadFileText(file) == created->Serialize());
	AssetManager::Refresh();

	SECTION("loaded by their asset path, once for everyone")
	{
		const Ref<Prefab> prefab = AssetManager::Get<Prefab>("Prefabs/Enemy.stprefab");
		REQUIRE(prefab);
		CHECK(prefab->GetName() == "Enemy");
		CHECK(prefab->Serialize() == created->Serialize());

		CHECK(AssetManager::Get<Prefab>("prefabs\\ENEMY.stprefab") == prefab);
		CHECK(AssetManager::GetLoadedCount() == 1);

		Scene scene;
		CheckSameEntities(GetHierarchy(prefab->Instantiate(scene)), GetHierarchy(enemy), false);

		CHECK(errors.GetErrorCount() == 0);
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("referred to by what is saved")
	{
		const AssetRef<Prefab> reference("Prefabs/Enemy.stprefab");
		CHECK(reference.IsSet());
		CHECK(reference.GetPath() == "Prefabs/Enemy.stprefab");

		const Ref<Prefab> prefab = reference.Get();
		REQUIRE(prefab);
		CHECK(prefab == AssetManager::Get<Prefab>("Prefabs/Enemy.stprefab"));

		// A prefab made in code is an asset as well, one without a file.
		const AssetRef<Prefab> unsaved(created);
		CHECK(unsaved.IsSet());
		CHECK(unsaved.GetPath().empty());
		CHECK(unsaved.Get() == created);

		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("read again when the file has changed")
	{
		const Ref<Prefab> before = AssetManager::Get<Prefab>("Prefabs/Enemy.stprefab");
		REQUIRE(before);

		assets.WriteFile("Prefabs/Enemy.stprefab", R"({ "Entities": [{ "Name": "Boss" }] })");

		const Ref<Prefab> after = AssetManager::Get<Prefab>("Prefabs/Enemy.stprefab");
		REQUIRE(after);
		CHECK(after != before);
		CHECK(after->GetName() == "Boss");

		// Whoever holds on to the old one still has what it was.
		CHECK(before->GetName() == "Enemy");
		CHECK(before->GetEntityCount() == 4);
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("a file with a byte order mark is a prefab file all the same")
	{
		assets.WriteFile("Prefabs/Marked.stprefab", "\xEF\xBB\xBF{ \"Entities\": [{ \"Name\": \"Marked\" }] }");

		const Ref<Prefab> prefab = AssetManager::Get<Prefab>("Prefabs/Marked.stprefab");
		REQUIRE(prefab);
		CHECK(prefab->GetName() == "Marked");
		CHECK(errors.GetErrorCount() == 0);
		CHECK(warnings.GetWarningCount() == 0);
	}

	SECTION("warnings name the file the way the project spells it")
	{
		assets.WriteFile("Prefabs/Odd.stprefab", R"({ "Entities": [{ "Name": "Odd", "Active": "no" }] })");

		CHECK(AssetManager::Get<Prefab>("prefabs/ODD.stprefab") != nullptr);
		CHECK(warnings.GetWarningCount() == 1);
		CHECK(warnings.GetLastWarning() == "Prefabs/Odd.stprefab, entity 'Odd': 'Active' is \"no\", not true or false; the default is used");
		CHECK(errors.GetErrorCount() == 0);
	}

	SECTION("a file that does not exist is reported once")
	{
		CHECK(AssetManager::Get<Prefab>("Prefabs/Missing.stprefab") == nullptr);
		CHECK(AssetManager::Get<Prefab>("Prefabs/Missing.stprefab") == nullptr);
		CHECK(AssetRef<Prefab>("Prefabs/Missing.stprefab").Get() == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("so is a file that is no prefab")
	{
		assets.WriteFile("Prefabs/Broken.stprefab", "This is not a prefab.");
		assets.WriteFile("Prefabs/Empty.stprefab", "{}");

		CHECK(AssetManager::Get<Prefab>("Prefabs/Broken.stprefab") == nullptr);
		CHECK(AssetManager::Get<Prefab>("Prefabs/Broken.stprefab") == nullptr);
		CHECK(errors.GetErrorCount() == 1);

		CHECK(AssetManager::Get<Prefab>("Prefabs/Empty.stprefab") == nullptr);
		CHECK(AssetManager::Get<Prefab>("Prefabs/Empty.stprefab") == nullptr);
		CHECK(errors.GetErrorCount() == 2);
	}

	SECTION("a prefab that cannot be written is reported")
	{
		// A file is in the way of the directory.
		CHECK_FALSE(created->Save(file / "Enemy.stprefab"));
		CHECK(errors.GetErrorCount() == 1);
		CHECK(FileSystem::ReadFileText(file) == created->Serialize());
	}
}

TEST_CASE("Prefabs can be deeper than the call stack", "[scene][prefab]")
{
	const ScopedErrorCounter errors;
	const ScopedWarningCounter warnings;

	// On a stack this small, nothing that calls itself once for every level of the
	// hierarchy gets to the bottom of it.
	RunWithSmallStack([]()
	{
		Scene source;
		const Entity top = source.CreateEntity("Top");

		Entity bottom = top;
		for (size_t i = 1; i < SmallStackDepth; i++)
		{
			const Entity link = source.CreateEntity("Link");
			link.SetParent(bottom, false);
			bottom = link;
		}

		const Ref<Prefab> prefab = Prefab::Create(top);
		REQUIRE(prefab);
		CHECK(prefab->GetEntityCount() == SmallStackDepth);

		const Ref<Prefab> loaded = ReadPrefab(prefab->Serialize());
		REQUIRE(loaded);
		CHECK(loaded->GetEntityCount() == SmallStackDepth);

		Scene scene;
		const Entity instance = loaded->Instantiate(scene);
		CHECK(instance.GetName() == "Top");
		CHECK(scene.GetEntityCount() == SmallStackDepth);
		CHECK(scene.GetRootEntities().size() == 1);
	});

	CHECK(errors.GetErrorCount() == 0);
	CHECK(warnings.GetWarningCount() == 0);
}

TEST_CASE("The scripts of instances of a prefab name the entities of their own instance", "[scene][prefab]")
{
	const Ref<Prefab> prefab = ReadPrefab(R"({
		"Entities": [
			{
				"ID": "1",
				"Name": "Turret",
				"Script": {
					"File": "Scripts/Turret.py",
					"Class": "Turret",
					"Fields": {
						"Barrel": { "Type": "Entity", "Value": "2" },
						"Target": { "Type": "Entity", "Value": "99" }
					}
				}
			},
			{ "ID": "2", "Name": "Barrel", "Parent": "1" }
		]
	})");
	REQUIRE(prefab);

	Scene scene;
	const Entity first = prefab->Instantiate(scene);
	const Entity second = prefab->Instantiate(scene);
	REQUIRE(first);
	REQUIRE(second);

	for (const Entity turret : { first, second })
	{
		const std::map<std::string, ScriptFieldValue>& fields = turret.GetComponent<ScriptComponent>().Fields;
		CHECK(fields.at("Barrel") == ScriptFieldValue(turret.GetChild(0).GetUUID()));
		CHECK(fields.at("Target") == ScriptFieldValue(UUID(99)));
	}
	CHECK(first.GetChild(0) != second.GetChild(0));
}
