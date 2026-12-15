#include "Editor/Automation/ComponentSchemas.h"

#include "Editor/AssetFiles.h"

#include <Strata/Renderer/Font.h>
#include <Strata/Renderer/Renderer2D.h>
#include <Strata/Scene/Components.h>

#include <cstdint>
#include <initializer_list>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata {

	namespace {

		struct Member
		{
			std::string_view Name;
			Json Schema;
		};

		Json Component(std::string_view description, std::initializer_list<Member> members)
		{
			Json properties = Json::object();
			for (const Member& member : members)
				properties[std::string(member.Name)] = member.Schema;

			Json schema;
			schema["type"] = "object";
			schema["description"] = std::string(description);
			schema["properties"] = std::move(properties);
			schema["additionalProperties"] = false;
			return schema;
		}

		Json Typed(std::string_view type, std::string_view description)
		{
			Json schema;
			schema["type"] = std::string(type);
			schema["description"] = std::string(description);
			return schema;
		}

		Json Number(std::string_view description)
		{
			return Typed("number", description);
		}

		Json Boolean(std::string_view description)
		{
			return Typed("boolean", description);
		}

		Json Text(std::string_view description)
		{
			return Typed("string", description);
		}

		// A whole number that the member holds, as scene files are read.
		template<typename T>
		Json Integer(std::string_view description)
		{
			Json schema = Typed("integer", description);
			schema["minimum"] = std::numeric_limits<T>::min();
			schema["maximum"] = std::numeric_limits<T>::max();
			return schema;
		}

		Json Vector(size_t size, std::string_view description)
		{
			Json schema = Typed("array", description);
			schema["items"] = Json{ { "type", "number" } };
			schema["minItems"] = size;
			schema["maxItems"] = size;
			return schema;
		}

		template<typename T, size_t N>
		Json Enumeration(const std::pair<T, std::string_view> (&names)[N], std::string_view description)
		{
			Json choices = Json::array();
			for (const auto& [value, name] : names)
				choices.push_back(std::string(name));

			Json schema = Typed("string", description);
			schema["enum"] = std::move(choices);
			return schema;
		}

		// "an image file (.png, .jpg)", for the extensions of a kind of asset file.
		std::string FileKind(std::string_view kind, std::span<const std::string_view> extensions)
		{
			std::string text = std::string(kind) + " (";
			for (size_t i = 0; i < extensions.size(); i++)
				text += std::string(i == 0 ? "" : ", ") + std::string(extensions[i]);
			return text + ")";
		}

		// A color, with @p description in front of how it is written where there is one.
		Json Color(std::string_view description = {})
		{
			const std::string_view format = "[red, green, blue, alpha], each from 0 to 1; alpha is not premultiplied.";
			return Vector(4, description.empty() ? std::string(format) : std::string(description) + " " + std::string(format));
		}

		Json SortingLayer()
		{
			return Integer<int32_t>("What is drawn in higher layers is drawn on top of what is in lower ones.");
		}

		Json OrderInLayer()
		{
			return Integer<int32_t>("Within a layer, what has a higher order is drawn on top. Where both are equal, what is higher in Z in the world is, and then what comes later in the hierarchy.");
		}

		// A collider of the shape that @p shape describes, with the members that every kind
		// of collider has after them, as scene files hold them.
		Json Collider(std::string_view description, std::initializer_list<Member> shape)
		{
			Json schema = Component(description, shape);
			Json& properties = schema["properties"];
			properties["Density"] = Number("Mass per square unit. A body weighs what its colliders do.");
			properties["Friction"] = Number("How much the collider holds on to what slides along it: 0 is ice.");
			properties["Restitution"] = Number("How much it bounces: 0 not at all, 1 back as fast as it came.");
			properties["IsTrigger"] = Boolean("A trigger collides with nothing and weighs nothing: scripts hear what enters it and what leaves it.");
			properties["CollisionLayers"] = Integer<uint32_t>("The collision layers that the collider is in, one bit for each of the 32. A collider in no layer collides with nothing.");
			properties["CollisionMask"] = Integer<uint32_t>("The layers of the colliders that it collides with. Two colliders collide when each is in a layer that the other collides with.");
			return schema;
		}

		Json ScriptFields()
		{
			Json value;
			value["description"] =
				"Of the kind that 'Type' names: true or false, a whole number, a number, text, [x, y], [x, y, z], [x, y, z, w], "
				"or the id of an entity of the scene, or null for none.";

			Json field = Component("The value of a field.", {
				{ "Type", Enumeration(ScriptFieldTypeNames, "The kind of the field, after its annotation: Bool for bool, Int for int, Float for float, String for str, "
					"Vec2, Vec3 and Vec4 for strata.Vec2, strata.Vec3 and strata.Vec4, Entity for strata.Entity.") },
				{ "Value", std::move(value) }
			});
			field["required"] = Json::array({ "Type", "Value" });

			Json schema = Typed("object",
				"Values for fields of the class by their names, in place of those that the class gives them. A field is an attribute of "
				"the class annotated with one of the kinds of 'Type'. The values that are given are added to those the component has, "
				"and have to be of the kind of their field, except that an Int does for a Float.");
			schema["additionalProperties"] = std::move(field);
			return schema;
		}

		Json CreateSchema()
		{
			Json properties = Json::object();
			properties[std::string(ComponentName<TransformComponent>)] = Component(
				"Where the entity is, relative to its parent or, without one, to the world. Every entity has one.", {
				{ "Translation", Vector(3, "[x, y, z] in world units; y points up. Z moves nothing on screen: it decides what is in front where sorting layers and orders are equal, higher nearer.") },
				{ "Rotation", Number("In radians, counter-clockwise.") },
				{ "Scale", Vector(2, "[x, y]. What the entity draws and its colliders are measured in its units, and so are the entities below it: a sprite one unit across is as large as the scale says.") }
			});
			properties[std::string(ComponentName<SpriteRendererComponent>)] = Component(
				"Draws a texture, or a rectangle of one color. With PixelsPerUnit 0 it is one unit wide and high, so that the scale of "
				"the entity is its size.", {
				{ "Color", Color("Tint, and the color of a sprite without a texture:") },
				{ "Texture", Text("Asset path of " + FileKind("an image file", AssetFiles::TextureExtensions) + ", or empty for a plain rectangle.") },
				{ "NormalMap", Text("Asset path of an image file that is a normal map, which shapes how lights fall on the sprite, or empty.") },
				{ "UVMin", Vector(2, "[u, v] of the top-left corner of the part of the texture that is drawn, from 0 to 1: a cell of a sprite sheet, for example.") },
				{ "UVMax", Vector(2, "[u, v] of its bottom-right corner.") },
				{ "Tiling", Vector(2, "How many times the texture repeats across the sprite, [x, y]. The texture has to be imported with the wrap 'Repeat'.") },
				{ "PixelsPerUnit", Number("How many pixels of the texture make one unit of the entity, which gives the sprite the size and the shape of the part of the texture that it draws. 0 draws it one unit wide and high.") },
				{ "FlipX", Boolean("Mirrors the sprite from left to right.") },
				{ "FlipY", Boolean("Mirrors the sprite from top to bottom.") },
				{ "Lit", Boolean("Whether the lights and the ambient color of the scene apply.") },
				{ "Visible", Boolean("Whether it is drawn.") },
				{ "SortingLayer", SortingLayer() },
				{ "OrderInLayer", OrderInLayer() }
			});
			properties[std::string(ComponentName<CircleRendererComponent>)] = Component(
				"Draws a circle or a ring that touches the sides of the unit square of the entity.", {
				{ "Color", Color() },
				{ "Thickness", Number("Width of the ring as a fraction of the radius. 1 and more is a filled disc.") },
				{ "Fade", Number("Softens the edges. 0 is a hard edge.") },
				{ "Lit", Boolean("Whether the lights and the ambient color of the scene apply.") },
				{ "Visible", Boolean("Whether it is drawn.") },
				{ "SortingLayer", SortingLayer() },
				{ "OrderInLayer", OrderInLayer() }
			});
			properties[std::string(ComponentName<TextComponent>)] = Component(
				"Draws text. One unit of the entity is the size of the font, so that the scale of the entity is the size of the text.", {
				{ "Text", Text("The text, in UTF-8. A line feed starts a new line.") },
				{ "Font", Text("Asset path of " + FileKind("a font file", AssetFiles::FontExtensions) + ", or empty for the font built into the engine.") },
				{ "Color", Color() },
				{ "Kerning", Number("Extra space between characters, in em.") },
				{ "LineSpacing", Number("Extra space between lines, in em.") },
				{ "Alignment", Enumeration(TextAlignmentNames, "Where the lines start: the text begins at the entity, is centered on it, or ends there.") },
				{ "VerticalAlignment", Enumeration(TextVerticalAlignmentNames, "Where the block of lines is: its top is at the entity, it is centered on it, or its bottom is there.") },
				{ "Visible", Boolean("Whether it is drawn.") },
				{ "SortingLayer", SortingLayer() },
				{ "OrderInLayer", OrderInLayer() }
			});
			properties[std::string(ComponentName<CameraComponent>)] = Component(
				"A camera that the scene can be seen through, at the place of its entity and turned with it; the game shows the view of "
				"the first active camera of the hierarchy that is primary. The scale of the entity makes no difference.", {
				{ "Primary", Boolean("Whether the game can be seen through it.") },
				{ "OrthographicSize", Number("Height of the view in world units, greater than 0. The width follows from the shape of the window.") },
				{ "NearClip", Number("Entities are drawn whose distance from the camera, its Z minus theirs, is from NearClip to FarClip. NearClip has to be the smaller.") },
				{ "FarClip", Number("The largest distance at which entities are drawn.") },
				{ "BackgroundColor", Color("What the view shows where nothing is drawn:") }
			});
			properties[std::string(ComponentName<Light2DComponent>)] = Component(
				"A light that shines on lit sprites and circles from the place of its entity. Lights add to the ambient color of the scene, "
				"which is white unless it is changed and lights everything fully by itself: darken it for lights to stand out.", {
				{ "Type", Enumeration(LightTypeNames, "Point shines around it. Spot shines along the X axis of its entity. Directional travels along that axis, has no place and reaches everything.") },
				{ "Color", Vector(3, "[red, green, blue], each from 0 to 1.") },
				{ "Intensity", Number("How strong the light is.") },
				{ "Radius", Number("Point and spot: the distance at which the light has faded to nothing, in world units.") },
				{ "Falloff", Number("Point and spot: the shape of the fade. Higher values keep the light near its center.") },
				{ "Height", Number("Point and spot: how far above the sprites the light is. Low lights graze them, high lights fall evenly.") },
				{ "InnerAngle", Number("Spot: the angle from the middle of the cone within which the light has full strength, in radians from 0 to half a turn.") },
				{ "OuterAngle", Number("Spot: the angle at which it has faded to nothing, in radians from 0 to half a turn.") },
				{ "Elevation", Number("Directional: the angle between the light and the sprites, in radians. A quarter turn shines straight onto them.") },
				{ "Enabled", Boolean("Whether it shines.") }
			});
			properties[std::string(ComponentName<Rigidbody2DComponent>)] = Component(
				"Makes the entity a body that the physics moves while the game runs. Its shape is made of the colliders of the entity and of "
				"the entities below it. After every step of the physics, the transform says where the body went and this component how "
				"fast it moves.", {
				{ "Type", Enumeration(RigidbodyTypeNames, "Static stays where it is: walls, floors. Kinematic moves at its velocity and pushes dynamic bodies aside. Dynamic falls, is pushed and bounces.") },
				{ "LinearVelocity", Vector(2, "[x, y] in units per second.") },
				{ "AngularVelocity", Number("In radians per second, counter-clockwise.") },
				{ "GravityScale", Number("How strongly gravity pulls the body: 0 lets it float, below 0 it rises.") },
				{ "LinearDamping", Number("How quickly the body slows down by itself. 0 does not slow it down.") },
				{ "AngularDamping", Number("How quickly it stops turning by itself.") },
				{ "FixedRotation", Boolean("Keeps the body from turning.") },
				{ "Bullet", Boolean("Keeps a fast dynamic body from passing through other moving bodies. Meant for projectiles.") },
				{ "AllowSleep", Boolean("Whether the body may fall asleep when it comes to rest, which saves time.") }
			});
			properties[std::string(ComponentName<BoxCollider2DComponent>)] = Collider(
				"A box that collides with others while the game runs, measured in the units of its entity. It belongs to the body of the "
				"nearest entity at or above its own that has a Rigidbody2D; without one, it is a static body of its own.", {
				{ "Offset", Vector(2, "[x, y] of the middle of the collider.") },
				{ "Size", Vector(2, "Width and height. [1, 1] covers a sprite one unit wide and high, as one with PixelsPerUnit 0 is.") }
			});
			properties[std::string(ComponentName<CircleCollider2DComponent>)] = Collider(
				"A circle that collides with others while the game runs; see BoxCollider2D. A scale that is uneven makes it as large as "
				"the larger scale says.", {
				{ "Offset", Vector(2, "[x, y] of the middle of the collider.") },
				{ "Radius", Number("0.5 fits a sprite one unit wide and high, as one with PixelsPerUnit 0 is.") }
			});
			properties[std::string(ComponentName<CapsuleCollider2DComponent>)] = Collider(
				"A capsule that collides with others while the game runs; see BoxCollider2D. It fills a box of its size whose shorter "
				"sides are rounded off.", {
				{ "Offset", Vector(2, "[x, y] of the middle of the collider.") },
				{ "Size", Vector(2, "Width and height of the box it fills.") }
			});
			properties[std::string(ComponentName<AudioSourceComponent>)] = Component(
				"Plays a sound file while the game runs: as it is, or from the place of its entity when it is spatial. Scripts play, "
				"pause and stop it.", {
				{ "Clip", Text("Asset path of " + FileKind("a sound file", AssetFiles::AudioExtensions) + ", or empty for silence.") },
				{ "Volume", Number("0 is silent, 1 as loud as the clip.") },
				{ "Pitch", Number("How fast the clip plays: 2 is twice as fast and an octave higher.") },
				{ "Loop", Boolean("Whether the clip starts over when it ends.") },
				{ "PlayOnStart", Boolean("Whether it plays as soon as its entity takes part in the running game.") },
				{ "Spatial", Boolean("Whether it is heard from the place of its entity: quieter further from the listener, and from its side.") },
				{ "MinDistance", Number("Spatial: within this distance from the listener, in world units, it is heard at its full volume.") },
				{ "MaxDistance", Number("Spatial: from this distance on it is not heard.") }
			});
			properties[std::string(ComponentName<AudioListenerComponent>)] = Component(
				"Where spatial sounds are heard from: the first active entity of the hierarchy that has a listener, or else the primary camera.", {
				{ "PanDistance", Number("How far to one side of the listener, in world units, a source has to be to be heard from that side only.") }
			});
			properties[std::string(ComponentName<ScriptComponent>)] = Component(
				"Gives the entity a script: a Python class derived from strata.Script at the top level of a file among the assets. While "
				"the game runs, every active entity with a script has an instance of its class (see get_scripting_api).", {
				{ "File", Text("Asset path of the Python file, such as 'Scripts/Player.py', or empty for none.") },
				{ "Class", Text("The name of the class.") },
				{ "Fields", ScriptFields() }
			});

			Json schema;
			schema["type"] = "object";
			schema["description"] = "Components by their names, each an object of the members of the component.";
			schema["properties"] = std::move(properties);
			schema["additionalProperties"] = false;
			return schema;
		}

		template<typename... Component>
		std::vector<std::string> ListNames(ComponentGroup<Component...>)
		{
			return { std::string(ComponentName<Component>)... };
		}

	}

	const Json& ComponentSchemas::Get()
	{
		static const Json schema = CreateSchema();
		return schema;
	}

	const std::vector<std::string>& ComponentSchemas::GetOptionalNames()
	{
		static const std::vector<std::string> names = ListNames(OptionalComponents());
		return names;
	}

}
