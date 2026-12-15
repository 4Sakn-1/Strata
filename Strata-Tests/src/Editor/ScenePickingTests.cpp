#include "TestUtils.h"

#include <Editor/ScenePicking.h>

#include <Strata/Renderer/Font.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>

#include <catch2/catch_test_macros.hpp>

#include <glm/gtc/constants.hpp>

#include <optional>
#include <string>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	Entity CreateAt(Scene& scene, const std::string& name, const glm::vec3& position, const glm::vec2& scale = { 1.0f, 1.0f }, float rotation = 0.0f)
	{
		const Entity entity = scene.CreateEntity(name);
		TransformComponent& transform = entity.GetComponent<TransformComponent>();
		transform.Translation = position;
		transform.Scale = scale;
		transform.Rotation = rotation;
		return entity;
	}

	Entity CreateSprite(Scene& scene, const std::string& name, const glm::vec3& position, const glm::vec2& scale = { 1.0f, 1.0f }, float rotation = 0.0f)
	{
		const Entity entity = CreateAt(scene, name, position, scale, rotation);
		entity.AddComponent<SpriteRendererComponent>();
		return entity;
	}

	std::string PickedName(Scene& scene, const glm::vec2& point)
	{
		const Entity picked = PickEntity(scene, point);
		return picked ? picked.GetName() : std::string("nothing");
	}

	// The rectangle of a text of the default font, as it is laid out around its origin: its
	// lines start there, are centered on it or end there, and the block of its lines hangs
	// from it, is centered on it or stands on it.
	EntityBounds GetExpectedTextBounds(const TextComponent& text)
	{
		TextLayoutParams params;
		params.Kerning = text.Kerning;
		params.LineSpacing = text.LineSpacing;
		params.Alignment = text.Alignment;
		params.VerticalAlignment = text.VerticalAlignment;
		const glm::vec2 size = Font::GetDefault()->MeasureString(text.TextString, params);
		const float left = text.Alignment == TextAlignment::Left ? 0.0f : (text.Alignment == TextAlignment::Center ? -size.x * 0.5f : -size.x);
		const float top = text.VerticalAlignment == TextVerticalAlignment::Top ? 0.0f : (text.VerticalAlignment == TextVerticalAlignment::Center ? size.y * 0.5f : size.y);
		return { { left, top - size.y }, { left + size.x, top } };
	}

}

TEST_CASE("The editor picks entities by the shapes that they draw", "[editor][picking]")
{
	Scene scene;

	SECTION("sprites, over their rectangles")
	{
		CreateSprite(scene, "Wide", { 0.0f, 0.0f, 0.0f }, { 2.0f, 1.0f });
		CHECK(PickedName(scene, { 0.0f, 0.0f }) == "Wide");
		CHECK(PickedName(scene, { 0.99f, 0.49f }) == "Wide");
		CHECK(PickedName(scene, { -0.99f, -0.49f }) == "Wide");
		CHECK(PickedName(scene, { 1.01f, 0.0f }) == "nothing");
		CHECK(PickedName(scene, { 0.0f, 0.51f }) == "nothing");
	}

	SECTION("turned sprites, as they are turned")
	{
		// Along the diagonal the long side reaches 1 from the middle, across it 0.1.
		CreateSprite(scene, "Turned", { 0.0f, 0.0f, 0.0f }, { 2.0f, 0.2f }, glm::quarter_pi<float>());
		CHECK(PickedName(scene, { 0.6f, 0.6f }) == "Turned");
		CHECK(PickedName(scene, { -0.6f, -0.6f }) == "Turned");
		CHECK(PickedName(scene, { 0.6f, -0.6f }) == "nothing");
		CHECK(PickedName(scene, { 0.9f, 0.0f }) == "nothing");
	}

	SECTION("circles, where they are drawn")
	{
		const Entity disc = CreateAt(scene, "Disc", { 5.0f, 0.0f, 0.0f });
		disc.AddComponent<CircleRendererComponent>().Thickness = 1.0f;
		CHECK(PickedName(scene, { 5.0f, 0.0f }) == "Disc");
		CHECK(PickedName(scene, { 5.45f, 0.0f }) == "Disc");
		CHECK(PickedName(scene, { 5.4f, 0.4f }) == "nothing");

		// A ring is drawn from the edge in by its thickness.
		const Entity ring = CreateAt(scene, "Ring", { -5.0f, 0.0f, 0.0f });
		ring.AddComponent<CircleRendererComponent>().Thickness = 0.2f;
		CHECK(PickedName(scene, { -5.45f, 0.0f }) == "Ring");
		CHECK(PickedName(scene, { -5.0f, 0.41f }) == "Ring");
		CHECK(PickedName(scene, { -5.0f, 0.39f }) == "nothing");
		CHECK(PickedName(scene, { -5.0f, 0.0f }) == "nothing");

		// A circle without thickness draws nothing.
		const Entity none = CreateAt(scene, "None", { 0.0f, 5.0f, 0.0f });
		none.AddComponent<CircleRendererComponent>().Thickness = 0.0f;
		CHECK(PickedName(scene, { 0.45f, 5.0f }) == "nothing");
	}

	SECTION("texts, over the rectangles of their lines")
	{
		for (const auto& [alignment, name] : TextAlignmentNames)
		for (const auto& [verticalAlignment, verticalName] : TextVerticalAlignmentNames)
		{
			INFO("The text is aligned " << name << " and to the " << verticalName);
			Scene texts;
			const Entity entity = CreateAt(texts, "Text", { 0.0f, 0.0f, 0.0f });
			TextComponent& text = entity.AddComponent<TextComponent>();
			text.TextString = "Strata\nEditor";
			text.Alignment = alignment;
			text.VerticalAlignment = verticalAlignment;
			text.LineSpacing = 0.25f;

			const EntityBounds expected = GetExpectedTextBounds(text);
			const std::optional<EntityBounds> bounds = GetDrawBounds(entity);
			REQUIRE(bounds);
			CHECK(bounds->Min == expected.Min);
			CHECK(bounds->Max == expected.Max);

			const glm::vec2 inside = glm::mix(expected.Min, expected.Max, 0.9f);
			CHECK(PickedName(texts, inside) == "Text");
			CHECK(PickedName(texts, expected.Max + glm::vec2(0.01f)) == "nothing");
			CHECK(PickedName(texts, expected.Min - glm::vec2(0.01f)) == "nothing");
		}
	}

	SECTION("through the transforms of their parents")
	{
		const Entity parent = CreateAt(scene, "Parent", { 10.0f, 0.0f, 0.0f }, { 2.0f, 2.0f }, glm::half_pi<float>());
		const Entity child = CreateSprite(scene, "Child", { 1.0f, 0.0f, 0.0f });
		child.SetParent(parent, false);

		// Turned a quarter and twice as large, the child is 2 above the parent.
		CHECK(PickedName(scene, { 10.0f, 2.0f }) == "Child");
		CHECK(PickedName(scene, { 10.0f, 2.9f }) == "Child");
		CHECK(PickedName(scene, { 12.0f, 0.0f }) == "nothing");
	}
}

TEST_CASE("The editor picks what is drawn on top", "[editor][picking]")
{
	Scene scene;
	const Entity first = CreateSprite(scene, "First", { 0.0f, 0.0f, 0.0f });
	const Entity second = CreateSprite(scene, "Second", { 0.0f, 0.0f, 0.0f });
	SpriteRendererComponent& firstSprite = first.GetComponent<SpriteRendererComponent>();
	SpriteRendererComponent& secondSprite = second.GetComponent<SpriteRendererComponent>();

	SECTION("what is drawn later: later entities, and children after their parents")
	{
		CHECK(PickedName(scene, { 0.0f, 0.0f }) == "Second");
		first.SetParent(second, false);
		CHECK(PickedName(scene, { 0.0f, 0.0f }) == "First");
	}

	SECTION("nearer the camera, at a larger Z")
	{
		first.GetComponent<TransformComponent>().Translation.z = 1.0f;
		CHECK(PickedName(scene, { 0.0f, 0.0f }) == "First");
	}

	SECTION("a larger order in the layer, whatever the Z")
	{
		first.GetComponent<TransformComponent>().Translation.z = 1.0f;
		secondSprite.OrderInLayer = 1;
		CHECK(PickedName(scene, { 0.0f, 0.0f }) == "Second");
	}

	SECTION("a later sorting layer, whatever the order in the layer")
	{
		secondSprite.OrderInLayer = 1;
		firstSprite.SortingLayer = 1;
		CHECK(PickedName(scene, { 0.0f, 0.0f }) == "First");
	}

	SECTION("every drawing of an entity by its own place")
	{
		// The circle of the second is above the first, its sprite below.
		secondSprite.OrderInLayer = -1;
		second.AddComponent<CircleRendererComponent>().OrderInLayer = 1;
		CHECK(PickedName(scene, { 0.0f, 0.0f }) == "Second");
		CHECK(PickedName(scene, { 0.45f, 0.45f }) == "First");
	}
}

TEST_CASE("The editor does not pick what is not drawn", "[editor][picking]")
{
	Scene scene;
	CHECK_FALSE(PickEntity(scene, { 0.0f, 0.0f }));

	const Entity hidden = CreateSprite(scene, "Hidden", { 0.0f, 0.0f, 0.0f });
	hidden.GetComponent<SpriteRendererComponent>().Visible = false;
	const Entity bare = CreateAt(scene, "Bare", { 0.0f, 0.0f, 0.0f });
	const Entity empty = CreateAt(scene, "Empty", { 0.0f, 0.0f, 0.0f });
	empty.AddComponent<TextComponent>();
	CHECK_FALSE(PickEntity(scene, { 0.0f, 0.0f }));

	// Nothing of an inactive entity is drawn, nor anything below it.
	const Entity inactive = CreateSprite(scene, "Inactive", { 0.0f, 0.0f, 0.0f });
	const Entity below = CreateSprite(scene, "Below", { 0.0f, 0.0f, 0.0f });
	below.SetParent(inactive, false);
	inactive.SetActive(false);
	CHECK_FALSE(PickEntity(scene, { 0.0f, 0.0f }));
	inactive.SetActive(true);
	CHECK(PickedName(scene, { 0.0f, 0.0f }) == "Below");

	// A transform that squashes everything onto a line leaves nothing to click on.
	inactive.GetComponent<TransformComponent>().Scale = { 0.0f, 1.0f };
	CHECK_FALSE(PickEntity(scene, { 0.0f, 0.0f }));
	CHECK_FALSE(GetDrawBounds(bare));
	CHECK_FALSE(GetDrawBounds(empty));
}

TEST_CASE("The editor knows the rectangles that entities draw in their own space", "[editor][picking]")
{
	Scene scene;
	const Entity entity = CreateAt(scene, "Entity", { 3.0f, 4.0f, 0.0f }, { 5.0f, 5.0f });
	CHECK_FALSE(GetDrawBounds(entity));

	// Whether they are visible or not.
	SpriteRendererComponent& sprite = entity.AddComponent<SpriteRendererComponent>();
	sprite.Visible = false;
	std::optional<EntityBounds> bounds = GetDrawBounds(entity);
	REQUIRE(bounds);
	CHECK(bounds->Min == glm::vec2(-0.5f, -0.5f));
	CHECK(bounds->Max == glm::vec2(0.5f, 0.5f));

	entity.AddComponent<CircleRendererComponent>();
	bounds = GetDrawBounds(entity);
	REQUIRE(bounds);
	CHECK(bounds->Min == glm::vec2(-0.5f, -0.5f));
	CHECK(bounds->Max == glm::vec2(0.5f, 0.5f));

	// Together, they cover what each covers.
	TextComponent& text = entity.AddComponent<TextComponent>();
	text.TextString = "A wide text";
	const EntityBounds textBounds = GetExpectedTextBounds(text);
	bounds = GetDrawBounds(entity);
	REQUIRE(bounds);
	CHECK(bounds->Min == glm::min(textBounds.Min, glm::vec2(-0.5f)));
	CHECK(bounds->Max == glm::max(textBounds.Max, glm::vec2(0.5f)));
}

TEST_CASE("The editor picks entities in hierarchies of any depth", "[editor][picking]")
{
	// On a stack this small, nothing that calls itself once for every level of the
	// hierarchy gets to the bottom of it.
	RunWithSmallStack([]()
	{
		Scene scene;
		Entity bottom = CreateSprite(scene, "Top", { 0.0f, 0.0f, 0.0f });
		for (size_t i = 1; i < SmallStackDepth; i++)
		{
			const Entity link = CreateSprite(scene, i + 1 == SmallStackDepth ? "Bottom" : "Link", { 0.0f, 0.0f, 0.0f });
			link.SetParent(bottom, false);
			bottom = link;
		}

		CHECK(PickedName(scene, { 0.0f, 0.0f }) == "Bottom");
	});
}
