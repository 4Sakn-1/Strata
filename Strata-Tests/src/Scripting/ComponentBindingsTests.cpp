#include "ScriptTestUtils.h"
#include "Audio/AudioTestUtils.h"

#include <Strata/Audio/SceneAudio.h>
#include <Strata/Physics/PhysicsSettings.h>
#include <Strata/Physics/PhysicsWorld2D.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	constexpr float c_Step = 1.0f / 64.0f;

	PhysicsSettings GetExactSettings()
	{
		PhysicsSettings settings;
		settings.StepsPerSecond = 64;
		return settings;
	}

}

TEST_CASE("Scripts add, find and remove the components of entities", "[scripting][bindings][components]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene scene;
	scene.CreateEntity("Thing");
	scene.CreateEntity("Other");
	REQUIRE(scene.OnRuntimeStart());

	CHECK(RunPython(R"py(
		import strata
		from strata import (AudioListener, AudioSource, BoxCollider2D, Camera, CapsuleCollider2D, CircleCollider2D,
			CircleRenderer, Entity, Light2D, Rigidbody2D, SpriteRenderer, Text, Transform)
		from strata_tests import check_raises

		scene, = strata.scenes()
		thing = scene.find_entity_by_name("Thing")
		other = scene.find_entity_by_name("Other")
		kinds = [SpriteRenderer, CircleRenderer, Text, Camera, Light2D, Rigidbody2D, BoxCollider2D, CircleCollider2D,
			CapsuleCollider2D, AudioSource, AudioListener]

		for kind in kinds:
			assert not thing.has_component(kind) and thing.get_component(kind) is None, kind
			component = thing.add_component(kind)
			assert type(component) is kind and component.entity == thing
			assert thing.has_component(kind) and thing.get_component(kind) == component
			assert hash(thing.get_component(kind)) == hash(component)
			assert component != other.add_component(kind) and component != thing.transform
			assert repr(component) == f"<{kind.__name__} of {thing!r}>", repr(component)
			check_raises(ValueError, f"the entity 'Thing' has a {kind.__name__} already", thing.add_component, kind)
			check_raises(TypeError, None, kind)

		for kind in kinds:
			thing.remove_component(kind)
			assert not thing.has_component(kind) and other.has_component(kind)
			check_raises(ValueError, f"the entity 'Thing' has no {kind.__name__}", thing.remove_component, kind)

		# Every entity has a transform, for good.
		assert thing.has_component(Transform) and thing.get_component(Transform) == thing.transform
		check_raises(ValueError, "every entity has a Transform: it cannot be added", thing.add_component, Transform)
		check_raises(ValueError, "every entity has a Transform: it cannot be removed", thing.remove_component, Transform)

		for not_a_component in (int, "SpriteRenderer", Entity, None, SpriteRenderer.__mro__[1]):
			message = f"{not_a_component!r} is not a component: components are classes of strata such as strata.SpriteRenderer"
			for function in (thing.has_component, thing.get_component, thing.add_component, thing.remove_component):
				check_raises(TypeError, message, function, not_a_component)
	)py"));

	const Entity thing = scene.FindEntityByName("Thing");
	const Entity other = scene.FindEntityByName("Other");
	CHECK_FALSE(thing.HasComponent<SpriteRendererComponent>());
	CHECK(other.HasComponent<SpriteRendererComponent>());
	CHECK(other.HasComponent<AudioListenerComponent>());
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts move entities through their transforms", "[scripting][bindings][components]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene scene;
	const Entity parent = scene.CreateEntity("Parent");
	TransformComponent& parentTransform = parent.GetComponent<TransformComponent>();
	parentTransform.Translation = { 10.0f, 20.0f, 0.0f };
	parentTransform.Scale = { 2.0f, 2.0f };
	const Entity child = scene.CreateEntity("Child");
	child.SetParent(parent, false);
	child.GetComponent<TransformComponent>().Translation = { 1.0f, 2.0f, 3.0f };
	REQUIRE(scene.OnRuntimeStart());

	CHECK(RunPython(R"py(
		import math
		import strata
		from strata import Transform, Vec2, Vec3, Vec4
		from strata_tests import check_raises

		scene, = strata.scenes()
		parent = scene.find_entity_by_name("Parent")
		child = scene.find_entity_by_name("Child")
		transform = child.transform
		assert isinstance(transform, Transform) and transform.entity == child

		assert transform.position == Vec3(1, 2, 3) and transform.world_position == Vec3(12, 24, 3)
		assert transform.world_scale == Vec2(2, 2) and transform.world_rotation == 0

		# Two numbers set x and y and keep z.
		transform.position = Vec2(3, 4)
		assert transform.position == Vec3(3, 4, 3)
		transform.position = (5, 6)
		assert transform.position == Vec3(5, 6, 3)
		transform.position = [1, 2, -1]
		assert transform.position == Vec3(1, 2, -1)

		transform.world_position = (0, 0)
		assert transform.position == Vec3(-5, -10, -1) and transform.world_position == Vec3(0, 0, -1)
		transform.world_position = Vec3(14, 22, 1)
		assert transform.position == Vec3(2, 1, 1)

		check_raises(TypeError, "position has to be a Vec2 or a Vec3, not Vec4", setattr, transform, "position", Vec4.ONE)
		check_raises(TypeError, "position has to be a Vec2 or a Vec3, not str", setattr, transform, "position", "up")
		check_raises(TypeError, "position has to be a Vec2 or a Vec3, not tuple", setattr, transform, "position", (1, 2, 3, 4))
		check_raises(TypeError, "world_position has to be a Vec2 or a Vec3, not NoneType", setattr, transform, "world_position", None)
		check_raises(ValueError, "position has to be made of finite numbers, not Vec3(nan, 0, 0)", setattr, transform, "position", (float("nan"), 0, 0))
		check_raises(ValueError, "world_position has to be made of finite numbers, not Vec3(inf, 0, 1)", setattr, transform, "world_position", (float("inf"), 0))

		transform.rotation = 0.5
		transform.scale = (1.5, 3)
		assert transform.rotation == 0.5 and transform.scale == Vec2(1.5, 3)
		check_raises(ValueError, "rotation has to be a finite number, not nan", setattr, transform, "rotation", float("nan"))
		check_raises(ValueError, "scale has to be made of finite numbers, not Vec2(inf, 1)", setattr, transform, "scale", (float("inf"), 1))

		# The world values come from the matrix of the transform: an arctangent and square
		# roots of floats.
		parent.transform.rotation = 0.25
		assert math.isclose(transform.world_rotation, 0.75, rel_tol=1e-6), transform.world_rotation
		assert all(math.isclose(a, b, rel_tol=1e-6) for a, b in zip(transform.world_scale, (3, 6))), transform.world_scale
		check_raises(AttributeError, None, setattr, transform, "world_rotation", 0)
		check_raises(AttributeError, None, setattr, transform, "world_scale", Vec2.ONE)

		# A parent of no size has no inverse to place a child in the world with.
		parent.transform.rotation = 0
		parent.transform.scale = (0, 1)
		assert transform.world_position == Vec3(10, 21, 1)
		check_raises(ValueError, "the world position cannot be set: a parent is scaled to nothing", setattr, transform, "world_position", (1, 1))
	)py"));

	const TransformComponent& transform = child.GetComponent<TransformComponent>();
	CHECK(transform.Translation == glm::vec3(2.0f, 1.0f, 1.0f));
	CHECK(transform.Rotation == 0.5f);
	CHECK(transform.Scale == glm::vec2(1.5f, 3.0f));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts change how sprites, circles and texts are drawn", "[scripting][bindings][components]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene scene;
	const Entity entity = scene.CreateEntity("Drawn");
	entity.AddComponent<SpriteRendererComponent>();
	entity.AddComponent<CircleRendererComponent>();
	entity.AddComponent<TextComponent>();
	REQUIRE(scene.OnRuntimeStart());

	CHECK(RunPython(R"py(
		import strata
		from strata import CircleRenderer, SpriteRenderer, Text, TextAlignment, TextVerticalAlignment, Vec2, Vec4
		from strata_tests import check_raises

		scene, = strata.scenes()
		entity = scene.find_entity_by_name("Drawn")

		sprite = entity.get_component(SpriteRenderer)
		assert sprite.color == Vec4.ONE and sprite.texture == "" and sprite.normal_map == "" and sprite.size == Vec2(1, 1)
		sprite.color = (1, 0.5, 0.25, 0.75)
		sprite.texture = "Textures/./Player.png"
		sprite.normal_map = "Textures\\Player_n.png"
		sprite.uv_min = (0.25, 0.5)
		sprite.uv_max = Vec2(0.75, 1)
		sprite.tiling = (2, 3)
		sprite.pixels_per_unit = 32
		sprite.flip_x = True
		sprite.flip_y = True
		sprite.lit = False
		sprite.visible = False
		sprite.sorting_layer = -3
		sprite.order_in_layer = 2 ** 31 - 1
		assert sprite.texture == "Textures/Player.png" and sprite.normal_map == "Textures/Player_n.png"
		assert (sprite.color, sprite.uv_min, sprite.uv_max, sprite.tiling) == (Vec4(1, 0.5, 0.25, 0.75), Vec2(0.25, 0.5), Vec2(0.75, 1), Vec2(2, 3))
		assert (sprite.pixels_per_unit, sprite.flip_x, sprite.flip_y, sprite.lit, sprite.visible) == (32, True, True, False, False)
		assert (sprite.sorting_layer, sprite.order_in_layer) == (-3, 2 ** 31 - 1)

		check_raises(ValueError, "sorting_layer has to be from -2147483648 to 2147483647, not 2147483648", setattr, sprite, "sorting_layer", 2 ** 31)
		check_raises(ValueError, "order_in_layer has to be from -2147483648 to 2147483647, not -2147483649", setattr, sprite, "order_in_layer", -2 ** 31 - 1)
		check_raises(TypeError, None, setattr, sprite, "sorting_layer", 1.5)
		check_raises(TypeError, "texture is an asset path or a PixelTexture, not 5", setattr, sprite, "texture", 5)
		check_raises(ValueError, "'../Player.png' is not an asset path", setattr, sprite, "texture", "../Player.png")
		check_raises(ValueError, "color has to be made of finite numbers, not Vec4(1, 1, nan, 1)", setattr, sprite, "color", (1, 1, float("nan"), 1))
		check_raises(ValueError, "pixels_per_unit has to be a finite number, not inf", setattr, sprite, "pixels_per_unit", float("inf"))
		check_raises(TypeError, None, setattr, sprite, "uv_min", (1, 2, 3))
		check_raises(AttributeError, None, setattr, sprite, "size", Vec2.ONE)
		assert sprite.texture == "Textures/Player.png"

		# None, or nothing, for no asset at all.
		sprite.normal_map = None
		assert sprite.normal_map == ""

		circle = entity.get_component(CircleRenderer)
		circle.color = Vec4(0, 1, 0, 0.5)
		circle.thickness = 0.25
		circle.fade = 0.125
		circle.lit = True
		circle.visible = False
		circle.sorting_layer = 4
		circle.order_in_layer = -4
		assert (circle.color, circle.thickness, circle.fade, circle.lit, circle.visible) == (Vec4(0, 1, 0, 0.5), 0.25, 0.125, True, False)
		assert (circle.sorting_layer, circle.order_in_layer) == (4, -4)
		check_raises(ValueError, "fade has to be a finite number, not nan", setattr, circle, "fade", float("nan"))

		text = entity.get_component(Text)
		assert text.text == "" and text.font == "" and text.alignment == TextAlignment.LEFT
		assert text.vertical_alignment == TextVerticalAlignment.CENTER
		text.text = "Score: 10 ✓\nLives: 3"
		text.font = "Fonts/Title.ttf"
		text.color = (1, 1, 0, 1)
		text.kerning = 0.5
		text.line_spacing = -0.25
		text.alignment = TextAlignment.CENTER
		text.vertical_alignment = TextVerticalAlignment.TOP
		text.visible = False
		text.sorting_layer = 1
		text.order_in_layer = 2
		assert (text.text, text.font, text.color) == ("Score: 10 ✓\nLives: 3", "Fonts/Title.ttf", Vec4(1, 1, 0, 1))
		assert (text.kerning, text.line_spacing, text.alignment, text.visible) == (0.5, -0.25, TextAlignment.CENTER, False)
		assert (text.sorting_layer, text.order_in_layer) == (1, 2)
		check_raises(TypeError, None, setattr, text, "alignment", 1)
		check_raises(TypeError, None, setattr, text, "alignment", "CENTER")
		check_raises(TypeError, None, setattr, text, "vertical_alignment", 0)
		check_raises(TypeError, None, setattr, text, "vertical_alignment", TextAlignment.CENTER)
		assert text.vertical_alignment == TextVerticalAlignment.TOP
		check_raises(TypeError, None, setattr, text, "text", 5)
		assert [member.name for member in TextAlignment] == ["LEFT", "CENTER", "RIGHT"]
		assert [member.name for member in TextVerticalAlignment] == ["TOP", "CENTER", "BOTTOM"]
	)py"));

	const SpriteRendererComponent& sprite = entity.GetComponent<SpriteRendererComponent>();
	CHECK(sprite.Color == glm::vec4(1.0f, 0.5f, 0.25f, 0.75f));
	CHECK(sprite.Texture.GetPath() == "Textures/Player.png");
	CHECK(sprite.NormalMap.GetPath().empty());
	CHECK(sprite.UVMin == glm::vec2(0.25f, 0.5f));
	CHECK(sprite.UVMax == glm::vec2(0.75f, 1.0f));
	CHECK(sprite.Tiling == glm::vec2(2.0f, 3.0f));
	CHECK(sprite.PixelsPerUnit == 32.0f);
	CHECK(sprite.FlipX);
	CHECK(sprite.FlipY);
	CHECK_FALSE(sprite.Lit);
	CHECK_FALSE(sprite.Visible);
	CHECK(sprite.SortingLayer == -3);
	CHECK(sprite.OrderInLayer == 2147483647);

	const CircleRendererComponent& circle = entity.GetComponent<CircleRendererComponent>();
	CHECK(circle.Color == glm::vec4(0.0f, 1.0f, 0.0f, 0.5f));
	CHECK(circle.Thickness == 0.25f);
	CHECK(circle.Fade == 0.125f);
	CHECK(circle.Lit);
	CHECK_FALSE(circle.Visible);
	CHECK(circle.SortingLayer == 4);
	CHECK(circle.OrderInLayer == -4);

	const TextComponent& text = entity.GetComponent<TextComponent>();
	CHECK(text.TextString == "Score: 10 ✓\nLives: 3");
	CHECK(text.FontAsset.GetPath() == "Fonts/Title.ttf");
	CHECK(text.Color == glm::vec4(1.0f, 1.0f, 0.0f, 1.0f));
	CHECK(text.Kerning == 0.5f);
	CHECK(text.LineSpacing == -0.25f);
	CHECK(text.Alignment == TextAlignment::Center);
	CHECK(text.VerticalAlignment == TextVerticalAlignment::Top);
	CHECK_FALSE(text.Visible);
	CHECK(text.SortingLayer == 1);
	CHECK(text.OrderInLayer == 2);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts change cameras and lights", "[scripting][bindings][components]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene scene;
	const Entity entity = scene.CreateEntity("Viewer");
	entity.AddComponent<CameraComponent>();
	entity.AddComponent<Light2DComponent>();
	REQUIRE(scene.OnRuntimeStart());

	CHECK(RunPython(R"py(
		import math
		import strata
		from strata import Camera, Light2D, LightType, Vec2, Vec3, Vec4
		from strata_tests import check_raises

		scene, = strata.scenes()
		entity = scene.find_entity_by_name("Viewer")

		camera = entity.get_component(Camera)
		assert camera.primary and camera.orthographic_size == 10 and (camera.near_clip, camera.far_clip) == (-1000, 1000)
		assert math.isclose(camera.aspect_ratio, 16 / 9, rel_tol=1e-7)

		# Nothing has been drawn through the camera: its view is 1280 by 720 pixels, of which 72
		# make a unit of the ten it shows. It sees from where its entity is in the world, below
		# a rig, turned a quarter to the left: the right of its view is up the world.
		def is_at(point, expected):
			return abs(point.x - expected[0]) < 1e-4 and abs(point.y - expected[1]) < 1e-4

		assert camera.viewport_size == Vec2(1280, 720)
		check_raises(AttributeError, None, setattr, camera, "viewport_size", (640, 360))
		rig = scene.create_entity("Rig")
		rig.transform.position = (10, 0, 0)
		entity.set_parent(rig, keep_world_transform=False)
		entity.transform.position = (3, -2, 0)
		entity.transform.rotation = math.pi / 2
		assert is_at(camera.viewport_to_world((640, 360)), (13, -2))
		assert is_at(camera.viewport_to_world(Vec2(712, 360)), (13, -1))
		assert is_at(camera.viewport_to_world([0, 0]), (8, -2 - 640 / 72))
		assert is_at(camera.world_to_viewport((13, -1)), (712, 360))
		assert is_at(camera.world_to_viewport((13 + 5, -2)), (640, 360 + 5 * 72))
		check_raises(TypeError, None, camera.viewport_to_world, "middle")
		check_raises(TypeError, None, camera.world_to_viewport, (1, 2, 3))
		check_raises(ValueError, "point has to be made of finite numbers, not Vec2(nan, 0)", camera.viewport_to_world, (float("nan"), 0))
		check_raises(ValueError, "point has to be made of finite numbers, not Vec2(0, inf)", camera.world_to_viewport, (0, float("inf")))
		other = scene.create_entity("Other")
		lens = other.add_component(Camera)
		other.remove_component(Camera)
		check_raises(RuntimeError, "the entity 'Other' no longer has a Camera", lens.viewport_to_world, (0, 0))
		check_raises(RuntimeError, "the entity 'Other' no longer has a Camera", lens.world_to_viewport, (0, 0))
		check_raises(RuntimeError, "the entity 'Other' no longer has a Camera", getattr, lens, "viewport_size")

		camera.primary = False
		camera.background_color = Vec4(0, 0, 0.5, 1)
		camera.orthographic_size = 7.5
		camera.set_clip(-10, 20)
		assert (camera.primary, camera.background_color, camera.orthographic_size) == (False, Vec4(0, 0, 0.5, 1), 7.5)
		assert (camera.near_clip, camera.far_clip) == (-10, 20)
		check_raises(ValueError, "orthographic_size has to be a finite number above 0, not 0", setattr, camera, "orthographic_size", 0)
		check_raises(ValueError, "orthographic_size has to be a finite number above 0, not -1", setattr, camera, "orthographic_size", -1)
		check_raises(ValueError, "orthographic_size has to be a finite number above 0, not inf", setattr, camera, "orthographic_size", float("inf"))
		check_raises(ValueError, "the clip depths have to be finite, near below far, not 5 and 5", camera.set_clip, 5, 5)
		check_raises(ValueError, "the clip depths have to be finite, near below far, not 0 and nan", camera.set_clip, 0, float("nan"))
		check_raises(AttributeError, None, setattr, camera, "near_clip", 0)
		check_raises(AttributeError, None, setattr, camera, "aspect_ratio", 1)
		assert scene.primary_camera is None

		light = entity.get_component(Light2D)
		assert light.type == LightType.POINT and light.color == Vec3.ONE and light.enabled
		light.type = LightType.SPOT
		light.color = (1, 0.5, 0)
		light.intensity = 2.5
		light.radius = 12
		light.falloff = 0.5
		light.height = 3
		light.inner_angle = 0.25
		light.outer_angle = 0.75
		light.elevation = 1.5
		light.enabled = False
		assert (light.type, light.color, light.intensity, light.radius, light.falloff) == (LightType.SPOT, Vec3(1, 0.5, 0), 2.5, 12, 0.5)
		assert (light.height, light.inner_angle, light.outer_angle, light.elevation, light.enabled) == (3, 0.25, 0.75, 1.5, False)
		check_raises(TypeError, None, setattr, light, "type", 1)
		check_raises(TypeError, None, setattr, light, "color", (1, 0.5, 0, 1))
		check_raises(ValueError, "radius has to be a finite number, not -inf", setattr, light, "radius", float("-inf"))
		assert [member.name for member in LightType] == ["POINT", "SPOT", "DIRECTIONAL"]
	)py"));

	const CameraComponent& camera = entity.GetComponent<CameraComponent>();
	CHECK_FALSE(camera.Primary);
	CHECK(camera.BackgroundColor == glm::vec4(0.0f, 0.0f, 0.5f, 1.0f));
	CHECK(camera.Camera.GetOrthographicSize() == 7.5f);
	CHECK(camera.Camera.GetNearClip() == -10.0f);
	CHECK(camera.Camera.GetFarClip() == 20.0f);

	const Light2DComponent& light = entity.GetComponent<Light2DComponent>();
	CHECK(light.Type == LightType::Spot);
	CHECK(light.Color == glm::vec3(1.0f, 0.5f, 0.0f));
	CHECK(light.Intensity == 2.5f);
	CHECK(light.Radius == 12.0f);
	CHECK(light.Falloff == 0.5f);
	CHECK(light.Height == 3.0f);
	CHECK(light.InnerAngle == 0.25f);
	CHECK(light.OuterAngle == 0.75f);
	CHECK(light.Elevation == 1.5f);
	CHECK_FALSE(light.Enabled);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts change bodies and colliders", "[scripting][bindings][components][physics]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene scene;
	const Entity entity = scene.CreateEntity("Body");
	entity.AddComponent<Rigidbody2DComponent>();
	entity.AddComponent<BoxCollider2DComponent>();
	entity.AddComponent<CircleCollider2DComponent>();
	entity.AddComponent<CapsuleCollider2DComponent>();
	REQUIRE(scene.OnRuntimeStart());

	CHECK(RunPython(R"py(
		import strata
		from strata import BoxCollider2D, CapsuleCollider2D, CircleCollider2D, Rigidbody2D, RigidbodyType, Vec2
		from strata_tests import check_raises

		scene, = strata.scenes()
		entity = scene.find_entity_by_name("Body")

		body = entity.get_component(Rigidbody2D)
		assert body.type == RigidbodyType.DYNAMIC and body.gravity_scale == 1 and body.allow_sleep
		body.type = RigidbodyType.KINEMATIC
		body.linear_velocity = (3, -4)
		body.angular_velocity = 1.5
		body.gravity_scale = 0.5
		body.linear_damping = 0.25
		body.angular_damping = 0.125
		body.fixed_rotation = True
		body.bullet = True
		body.allow_sleep = False
		assert (body.type, body.linear_velocity, body.angular_velocity, body.gravity_scale) == (RigidbodyType.KINEMATIC, Vec2(3, -4), 1.5, 0.5)
		assert (body.linear_damping, body.angular_damping, body.fixed_rotation, body.bullet, body.allow_sleep) == (0.25, 0.125, True, True, False)
		check_raises(TypeError, None, setattr, body, "type", 2)
		check_raises(ValueError, "linear_velocity has to be made of finite numbers, not Vec2(nan, 0)", setattr, body, "linear_velocity", (float("nan"), 0))
		check_raises(AttributeError, None, setattr, body, "mass", 1)
		assert [member.name for member in RigidbodyType] == ["STATIC", "KINEMATIC", "DYNAMIC"]

		box = entity.get_component(BoxCollider2D)
		box.offset = (0.5, -0.5)
		box.size = (2, 3)
		box.density = 4
		box.friction = 0.25
		box.restitution = 0.75
		box.is_trigger = True
		box.collision_layers = 0b101
		box.collision_mask = 0xFFFFFFFE
		assert (box.offset, box.size, box.density, box.friction, box.restitution) == (Vec2(0.5, -0.5), Vec2(2, 3), 4, 0.25, 0.75)
		assert (box.is_trigger, box.collision_layers, box.collision_mask) == (True, 0b101, 0xFFFFFFFE)

		circle = entity.get_component(CircleCollider2D)
		circle.offset = (1, 1)
		circle.radius = 0.75
		circle.density = 2
		circle.friction = 0
		circle.restitution = 1
		circle.is_trigger = True
		circle.collision_layers = 0
		circle.collision_mask = 0b10
		assert (circle.offset, circle.radius, circle.density, circle.friction, circle.restitution) == (Vec2(1, 1), 0.75, 2, 0, 1)
		assert (circle.is_trigger, circle.collision_layers, circle.collision_mask) == (True, 0, 0b10)

		capsule = entity.get_component(CapsuleCollider2D)
		capsule.offset = (0, 2)
		capsule.size = (1, 4)
		capsule.density = 0.5
		capsule.friction = 0.5
		capsule.restitution = 0.5
		capsule.is_trigger = False
		capsule.collision_layers = 2 ** 32 - 1
		capsule.collision_mask = 1
		assert (capsule.offset, capsule.size, capsule.density, capsule.friction, capsule.restitution) == (Vec2(0, 2), Vec2(1, 4), 0.5, 0.5, 0.5)
		assert (capsule.is_trigger, capsule.collision_layers, capsule.collision_mask) == (False, 2 ** 32 - 1, 1)

		for collider in (box, circle, capsule):
			check_raises(ValueError, "collision_layers has to be from 0 to 4294967295, not -1", setattr, collider, "collision_layers", -1)
			check_raises(ValueError, "collision_mask has to be from 0 to 4294967295, not 4294967296", setattr, collider, "collision_mask", 2 ** 32)
			check_raises(ValueError, "density has to be a finite number, not inf", setattr, collider, "density", float("inf"))
	)py"));

	const Rigidbody2DComponent& body = entity.GetComponent<Rigidbody2DComponent>();
	CHECK(body.Type == RigidbodyType::Kinematic);
	CHECK(body.LinearVelocity == glm::vec2(3.0f, -4.0f));
	CHECK(body.AngularVelocity == 1.5f);
	CHECK(body.GravityScale == 0.5f);
	CHECK(body.LinearDamping == 0.25f);
	CHECK(body.AngularDamping == 0.125f);
	CHECK(body.FixedRotation);
	CHECK(body.Bullet);
	CHECK_FALSE(body.AllowSleep);

	const BoxCollider2DComponent& box = entity.GetComponent<BoxCollider2DComponent>();
	CHECK(box.Offset == glm::vec2(0.5f, -0.5f));
	CHECK(box.Size == glm::vec2(2.0f, 3.0f));
	CHECK(box.Density == 4.0f);
	CHECK(box.Friction == 0.25f);
	CHECK(box.Restitution == 0.75f);
	CHECK(box.IsTrigger);
	CHECK(box.CollisionLayers == 0b101u);
	CHECK(box.CollisionMask == 0xFFFFFFFEu);

	const CircleCollider2DComponent& circle = entity.GetComponent<CircleCollider2DComponent>();
	CHECK(circle.Offset == glm::vec2(1.0f, 1.0f));
	CHECK(circle.Radius == 0.75f);
	CHECK(circle.Density == 2.0f);
	CHECK(circle.Friction == 0.0f);
	CHECK(circle.Restitution == 1.0f);
	CHECK(circle.IsTrigger);
	CHECK(circle.CollisionLayers == 0u);
	CHECK(circle.CollisionMask == 0b10u);

	const CapsuleCollider2DComponent& capsule = entity.GetComponent<CapsuleCollider2DComponent>();
	CHECK(capsule.Offset == glm::vec2(0.0f, 2.0f));
	CHECK(capsule.Size == glm::vec2(1.0f, 4.0f));
	CHECK(capsule.Density == 0.5f);
	CHECK(capsule.Friction == 0.5f);
	CHECK(capsule.Restitution == 0.5f);
	CHECK_FALSE(capsule.IsTrigger);
	CHECK(capsule.CollisionLayers == 0xFFFFFFFFu);
	CHECK(capsule.CollisionMask == 1u);
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts push bodies as the physics does", "[scripting][bindings][components][physics]")
{
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	// Twins far enough apart not to touch: scripts push the one, the physics the other, in
	// the same way. A box of 2 by 1 with a density of 1 weighs 2 kilograms.
	Scene scene;
	const auto addBody = [&scene](const char* name, float x)
	{
		const Entity entity = scene.CreateEntity(name);
		entity.GetComponent<TransformComponent>().Translation = { x, 0.0f, 0.0f };
		entity.AddComponent<Rigidbody2DComponent>().GravityScale = 0.0f;
		entity.AddComponent<BoxCollider2DComponent>().Size = { 2.0f, 1.0f };
		return entity;
	};
	const Entity scripted = addBody("Scripted", 0.0f);
	const Entity twin = addBody("Twin", 10.0f);
	const Entity wall = scene.CreateEntity("Wall");
	wall.AddComponent<Rigidbody2DComponent>().Type = RigidbodyType::Static;
	REQUIRE(scene.OnRuntimeStart(GetExactSettings()));
	PhysicsWorld2D& physics = *scene.GetPhysicsWorld();

	const auto checkTwins = [&]()
	{
		const Rigidbody2DComponent& a = scripted.GetComponent<Rigidbody2DComponent>();
		const Rigidbody2DComponent& b = twin.GetComponent<Rigidbody2DComponent>();
		CHECK(a.LinearVelocity == b.LinearVelocity);
		CHECK(a.AngularVelocity == b.AngularVelocity);
		CHECK(a.LinearVelocity != glm::vec2(0.0f));
	};

	CHECK(RunPython(R"py(
		import strata
		from strata import Rigidbody2D
		from strata_tests import check_raises

		scene, = strata.scenes()
		body = scene.find_entity_by_name("Scripted").get_component(Rigidbody2D)
		assert body.mass == 2 and scene.find_entity_by_name("Wall").get_component(Rigidbody2D).mass == 0
		body.apply_force((64, 32))
		body.apply_torque(3)
	)py"));
	physics.ApplyForce(twin, { 64.0f, 32.0f });
	physics.ApplyTorque(twin, 3.0f);
	scene.OnUpdateRuntime(c_Step);
	checkTwins();

	CHECK(RunPython(R"py(
		import strata
		from strata import Rigidbody2D

		body = strata.scenes()[0].find_entity_by_name("Scripted").get_component(Rigidbody2D)
		body.apply_force((0, 10), point=(0.5, 0.25))
		body.apply_impulse((1, 0), (-1, 0.5))
	)py"));
	physics.ApplyForceAtPoint(twin, { 0.0f, 10.0f }, { 10.5f, 0.25f });
	physics.ApplyImpulseAtPoint(twin, { 1.0f, 0.0f }, { 9.0f, 0.5f });
	scene.OnUpdateRuntime(c_Step);
	checkTwins();

	CHECK(RunPython(R"py(
		import strata
		from strata import Rigidbody2D

		body = strata.scenes()[0].find_entity_by_name("Scripted").get_component(Rigidbody2D)
		body.apply_impulse((2, -2))
		body.apply_angular_impulse(-0.5)
	)py"));
	physics.ApplyImpulse(twin, { 2.0f, -2.0f });
	physics.ApplyAngularImpulse(twin, -0.5f);
	scene.OnUpdateRuntime(c_Step);
	checkTwins();

	CHECK(RunPython(R"py(
		import strata
		from strata import Rigidbody2D
		from strata_tests import check_raises

		scene, = strata.scenes()
		entity = scene.find_entity_by_name("Scripted")
		body = entity.get_component(Rigidbody2D)
		check_raises(ValueError, "force has to be made of finite numbers, not Vec2(nan, 0)", body.apply_force, (float("nan"), 0))
		check_raises(ValueError, "point has to be within 1000000 of the origin on each axis", body.apply_force, (1, 0), (2e6, 0))
		check_raises(ValueError, "impulse has to be made of finite numbers, not Vec2(0, inf)", body.apply_impulse, (0, float("inf")))
		check_raises(ValueError, "point has to be made of finite numbers, not Vec2(nan, 0)", body.apply_impulse, (1, 0), (float("nan"), 0))
		check_raises(ValueError, "torque has to be a finite number, not nan", body.apply_torque, float("nan"))
		check_raises(ValueError, "impulse has to be a finite number, not -inf", body.apply_angular_impulse, float("-inf"))

		# Bodies that do not move are not pushed.
		wall = scene.find_entity_by_name("Wall").get_component(Rigidbody2D)
		wall.apply_force((100, 0))
		wall.apply_impulse((100, 0), (0, 1))
		wall.apply_torque(100)
		wall.apply_angular_impulse(100)

		entity.remove_component(Rigidbody2D)
		check_raises(RuntimeError, "the entity 'Scripted' no longer has a Rigidbody2D", body.apply_force, (1, 0))
		check_raises(RuntimeError, "the entity 'Scripted' no longer has a Rigidbody2D", getattr, body, "mass")
	)py"));
	scene.OnUpdateRuntime(c_Step);
	CHECK(wall.GetComponent<Rigidbody2DComponent>().LinearVelocity == glm::vec2(0.0f));
	CHECK(wall.GetComponent<TransformComponent>().Translation == glm::vec3(0.0f));
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Scripts play the sounds of audio sources", "[scripting][bindings][components][audio]")
{
	const ScopedAssetDirectory assets("ComponentBindings-Audio");
	assets.WriteFile("Audio/Hum.wav", CreateFloatWav(std::vector<float>(4800, 0.25f)));
	const ScopedAudioEngine audio;
	const ScopedScriptEngine engine;
	const ScopedErrorCounter errors;

	Scene scene;
	const Entity entity = scene.CreateEntity("Speaker");
	entity.AddComponent<AudioSourceComponent>();
	entity.AddComponent<AudioListenerComponent>();
	REQUIRE(scene.OnRuntimeStart());

	CHECK(RunPython(R"py(
		import strata
		from strata import AudioListener, AudioSource
		from strata_tests import check_raises

		scene, = strata.scenes()
		entity = scene.find_entity_by_name("Speaker")

		source = entity.get_component(AudioSource)
		assert source.clip == "" and source.play_on_start and not source.is_playing and not source.is_paused
		source.clip = "audio\\Hum.wav"
		source.volume = 0.5
		source.pitch = 1.5
		source.loop = True
		source.play_on_start = False
		source.spatial = True
		source.min_distance = 2
		source.max_distance = 30
		assert (source.clip, source.volume, source.pitch, source.loop) == ("audio/Hum.wav", 0.5, 1.5, True)
		assert (source.play_on_start, source.spatial, source.min_distance, source.max_distance) == (False, True, 2, 30)
		check_raises(ValueError, "volume has to be a finite number, not nan", setattr, source, "volume", float("nan"))
		check_raises(TypeError, "clip is an asset path, not ['Audio/Hum.wav']", setattr, source, "clip", ["Audio/Hum.wav"])

		source.play()
		assert source.is_playing and not source.is_paused
		source.pause()
		assert source.is_paused and not source.is_playing
		source.resume()
		assert source.is_playing and not source.is_paused
		source.stop()
		assert not source.is_playing and not source.is_paused
		source.play()

		listener = entity.get_component(AudioListener)
		assert listener.pan_distance == 10
		listener.pan_distance = 4
		assert listener.pan_distance == 4
		check_raises(ValueError, "pan_distance has to be a finite number, not inf", setattr, listener, "pan_distance", float("inf"))
	)py"));

	const AudioSourceComponent& source = entity.GetComponent<AudioSourceComponent>();
	CHECK(source.Clip.GetPath() == "audio/Hum.wav");
	CHECK(source.Volume == 0.5f);
	CHECK(source.Pitch == 1.5f);
	CHECK(source.Loop);
	CHECK_FALSE(source.PlayOnStart);
	CHECK(source.Spatial);
	CHECK(source.MinDistance == 2.0f);
	CHECK(source.MaxDistance == 30.0f);
	CHECK(entity.GetComponent<AudioListenerComponent>().PanDistance == 4.0f);
	CHECK(scene.GetAudio()->IsPlaying(entity));
	CHECK(errors.GetErrorCount() == 0);
}
