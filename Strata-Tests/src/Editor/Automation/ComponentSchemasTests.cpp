#include "Scene/SceneTestUtils.h"
#include "TestUtils.h"

#include <Editor/Automation/ComponentSchemas.h>
#include <Editor/Automation/JsonSchema.h>

#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>
#include <Strata/Scene/SceneSerializer.h>
#include <Strata/Utils/Json.h>

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	using Names = std::vector<std::string>;

	Names GetMemberNames(const Json& object)
	{
		Names names;
		for (auto it = object.begin(); it != object.end(); ++it)
			names.push_back(it.key());
		return names;
	}

	template<typename... Component>
	void AddEveryComponent(ComponentGroup<Component...>, Entity entity)
	{
		(entity.AddComponent<Component>(), ...);
	}

	// Checks @p components against the schemas, and shows why they do not fit when they do not.
	void CheckFits(const Json& components)
	{
		const std::optional<std::string> problem = JsonSchema::Check(ComponentSchemas::Get(), components);
		INFO("The components are " << components.dump() << ", which do not fit: " << problem.value_or(""));
		CHECK_FALSE(problem);
	}

	// Checks that the schema has a description that reads as text: no spaces at its ends,
	// and never two in a row.
	void CheckDescription(const Json& schema)
	{
		const std::string& description = schema.at("description").get_ref<const std::string&>();
		INFO("The description is '" << description << "'");
		REQUIRE_FALSE(description.empty());
		CHECK(description.front() != ' ');
		CHECK(description.back() != ' ');
		CHECK(description.find("  ") == std::string::npos);
	}

}

TEST_CASE("The schemas of components describe what scene files hold", "[editor][automation][components]")
{
	const Json& schema = ComponentSchemas::Get();
	CHECK_FALSE(JsonSchema::FindProblem(schema));

	Scene scene;
	const Json everything = SceneSerializer::SerializeComponents(CreateEntityWithEverything(scene, "Everything"));
	CheckFits(everything);

	// Every component and every one of its members, in the order of the files, with what it
	// is for.
	const Json& properties = schema.at("properties");
	CHECK(GetMemberNames(properties) == GetMemberNames(everything));
	for (auto component = properties.begin(); component != properties.end(); ++component)
	{
		INFO("The component is " << component.key());
		CHECK(component.value().at("type") == "object");
		CHECK(component.value().at("additionalProperties") == false);
		CheckDescription(component.value());

		const Json& members = component.value().at("properties");
		CHECK(GetMemberNames(members) == GetMemberNames(everything.at(component.key())));
		for (auto member = members.begin(); member != members.end(); ++member)
		{
			INFO("The member is " << member.key());
			CheckDescription(member.value());
		}
	}

	// Components with their defaults fit as well, and entities with nothing but a transform.
	const Entity defaults = scene.CreateEntity("Defaults");
	CheckFits(SceneSerializer::SerializeComponents(defaults));
	AddEveryComponent(OptionalComponents(), defaults);
	CheckFits(SceneSerializer::SerializeComponents(defaults));

	Names optional = GetMemberNames(properties);
	optional.erase(optional.begin());
	CHECK(ComponentSchemas::GetOptionalNames() == optional);
	CHECK(ComponentSchemas::GetOptionalNames().front() == ComponentName<SpriteRendererComponent>);
}

TEST_CASE("The schemas of components refuse what scene files cannot hold", "[editor][automation][components]")
{
	const auto check = [](const char* text)
	{
		Json components;
		std::string error;
		REQUIRE(JsonUtils::Parse(text, components, error));
		return JsonSchema::Check(ComponentSchemas::Get(), components).value_or("");
	};

	CHECK(check(R"json({ "Nothing": {} })json") == "'Nothing' is unknown: the value takes Transform, SpriteRenderer, CircleRenderer, Text, Camera, Light2D, Rigidbody2D, BoxCollider2D, CircleCollider2D, CapsuleCollider2D, AudioSource, AudioListener, Script");
	CHECK(check(R"json({ "SpriteRenderer": { "Colour": [1, 0, 0, 1] } })json").starts_with("'SpriteRenderer.Colour' is unknown: 'SpriteRenderer' takes Color, Texture, NormalMap,"));
	CHECK(check(R"json({ "SpriteRenderer": { "Color": [1, 0, 0] } })json") == "'SpriteRenderer.Color' has to hold at least 4 items");
	CHECK(check(R"json({ "SpriteRenderer": { "Color": "red" } })json") == "'SpriteRenderer.Color' has to be an array, not a string");
	CHECK(check(R"json({ "SpriteRenderer": { "OrderInLayer": 2147483648 } })json") == "'SpriteRenderer.OrderInLayer' can be at most 2147483647");
	CHECK(check(R"json({ "SpriteRenderer": { "OrderInLayer": 1.5 } })json") == "'SpriteRenderer.OrderInLayer' has to be a whole number, not a number");
	CHECK(check(R"json({ "Transform": { "Translation": [0, 0, "1"] } })json") == "'Transform.Translation[2]' has to be a number, not a string");
	CHECK(check(R"json({ "Rigidbody2D": { "Type": "Floating" } })json") == "'Rigidbody2D.Type' has to be one of Static, Kinematic, Dynamic");
	CHECK(check(R"json({ "BoxCollider2D": { "CollisionMask": -1 } })json") == "'BoxCollider2D.CollisionMask' has to be at least 0");
	CHECK(check(R"json({ "Script": { "Fields": { "speed": { "Type": "Float" } } } })json") == "'Script.Fields.speed.Value' is missing");
	CHECK(check(R"json({ "Script": { "Fields": { "speed": 2 } } })json") == "'Script.Fields.speed' has to be an object, not a number");
	CHECK(check(R"json({ "Camera": { "Primary": 1 } })json") == "'Camera.Primary' has to be true or false, not a number");
	CHECK(check(R"json({ "Camera": [] })json") == "'Camera' has to be an object, not an array");
}
