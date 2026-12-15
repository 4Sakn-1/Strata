#pragma once

#include "Strata/Asset/AssetRef.h"
#include "Strata/Audio/AudioClip.h"
#include "Strata/Core/UUID.h"
#include "Strata/Renderer/Font.h"
#include "Strata/Renderer/Renderer2D.h"
#include "Strata/Renderer/Texture.h"
#include "Strata/Scene/Registry.h"
#include "Strata/Scene/SceneCamera.h"

#include <glm/glm.hpp>

#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace Strata {

	/// The identifier of an entity. It stays the same for as long as the entity exists, in
	/// scene files as well, and is what other data refers to the entity by. Kept by the
	/// scene: it is not for changing.
	struct IDComponent
	{
		UUID ID;
	};

	/// The name of an entity. Names are for people and do not have to be unique.
	struct TagComponent
	{
		std::string Tag;
	};

	/// Whether an entity takes part in its scene. An entity that is not active is not drawn,
	/// and neither is anything below it in the hierarchy, whatever it says itself; see
	/// Entity::IsActiveInHierarchy.
	struct ActiveComponent
	{
		bool Active = true;
	};

	/// Where an entity is, relative to its parent or, without one, to the world.
	struct TransformComponent
	{
		/// Z does not move anything on screen. It decides what is in front where sorting
		/// layers and orders are equal: higher is nearer to the viewer.
		glm::vec3 Translation = { 0.0f, 0.0f, 0.0f };
		/// In radians, counter-clockwise.
		float Rotation = 0.0f;
		glm::vec2 Scale = { 1.0f, 1.0f };

		/// The matrix that takes the entity's own space to that of its parent.
		glm::mat4 GetTransform() const
		{
			const float cosine = std::cos(Rotation);
			const float sine = std::sin(Rotation);

			glm::mat4 transform(1.0f);
			transform[0] = { cosine * Scale.x, sine * Scale.x, 0.0f, 0.0f };
			transform[1] = { -sine * Scale.y, cosine * Scale.y, 0.0f, 0.0f };
			transform[3] = { Translation, 1.0f };
			return transform;
		}

		bool operator==(const TransformComponent&) const = default;
	};

	/// The place of an entity in the hierarchy of its scene. Kept by the scene: change it
	/// with Entity::SetParent and Entity::SetSiblingIndex, not directly.
	struct RelationshipComponent
	{
		EntityHandle Parent = entt::null;
		/// In the order they are listed, drawn and saved in.
		std::vector<EntityHandle> Children;
	};

	/// Draws a sprite: a texture, or a plain rectangle of one color.
	struct SpriteRendererComponent
	{
		/// Tint, straight (non-premultiplied) alpha.
		glm::vec4 Color = { 1.0f, 1.0f, 1.0f, 1.0f };
		/// Without a texture, and with one that cannot be loaded, the sprite is a rectangle
		/// of its color.
		AssetRef<Texture2D> Texture;
		/// Tangent-space normal map that shapes how lights fall on the sprite.
		AssetRef<Texture2D> NormalMap;
		/// The part of the texture that is drawn, from its top-left to its bottom-right
		/// corner in 0-1 texture coordinates. One cell of a sprite sheet, for example.
		glm::vec2 UVMin = { 0.0f, 0.0f };
		glm::vec2 UVMax = { 1.0f, 1.0f };
		/// How many times the texture repeats across the sprite (needs TextureWrap::Repeat).
		glm::vec2 Tiling = { 1.0f, 1.0f };
		/// How many pixels of the texture make one world unit. Zero, the default, draws
		/// every sprite one unit wide and high; the scale of the entity applies either way.
		float PixelsPerUnit = 0.0f;
		bool FlipX = false;
		bool FlipY = false;
		/// Whether the lights of the scene apply.
		bool Lit = true;
		bool Visible = true;
		/// Sprites in higher layers are drawn on top; within a layer those of higher order.
		int32_t SortingLayer = 0;
		int32_t OrderInLayer = 0;

		/// Width and height of the sprite in the units of its entity: one by one, or the
		/// size of the drawn part of the texture when PixelsPerUnit is set and the texture
		/// can be loaded.
		glm::vec2 GetSize() const;

		bool operator==(const SpriteRendererComponent&) const = default;
	};

	/// Draws a circle or a ring that touches the sides of the unit square of its entity.
	struct CircleRendererComponent
	{
		/// Straight (non-premultiplied) alpha.
		glm::vec4 Color = { 1.0f, 1.0f, 1.0f, 1.0f };
		/// Width of the ring as a fraction of the radius. 1 and more is a filled disc, 0 and
		/// less draws nothing.
		float Thickness = 1.0f;
		/// Softens the edges. 0 and less is a hard edge.
		float Fade = 0.005f;
		/// Whether the lights of the scene apply.
		bool Lit = false;
		bool Visible = true;
		int32_t SortingLayer = 0;
		int32_t OrderInLayer = 0;

		bool operator==(const CircleRendererComponent&) const = default;
	};

	/// Draws text. One unit of the entity is the size of the font, so the scale of the
	/// entity is the size of the text.
	struct TextComponent
	{
		/// UTF-8. A line feed starts a new line.
		std::string TextString;
		/// The font file. Without one, and with one that cannot be loaded, the font built
		/// into the engine is used.
		AssetRef<Font> FontAsset;
		/// Straight (non-premultiplied) alpha.
		glm::vec4 Color = { 1.0f, 1.0f, 1.0f, 1.0f };
		/// Extra space between characters, in em.
		float Kerning = 0.0f;
		/// Extra space between lines, in em.
		float LineSpacing = 0.0f;
		/// Where the lines start: at the entity, centered on it or ending there.
		TextAlignment Alignment = TextAlignment::Left;
		/// Where the block of lines is: below the entity, centered on it or above it.
		TextVerticalAlignment VerticalAlignment = TextVerticalAlignment::Center;
		bool Visible = true;
		int32_t SortingLayer = 0;
		int32_t OrderInLayer = 0;

		bool operator==(const TextComponent&) const = default;
	};

	/// A camera the scene can be seen through. It looks at where its entity is and turns
	/// with it; the scale of the entity makes no difference.
	struct CameraComponent
	{
		SceneCamera Camera;
		/// The scene is drawn through the first active camera of the hierarchy that is
		/// primary.
		bool Primary = true;
		/// What the view shows where nothing is drawn. Straight (non-premultiplied) alpha.
		glm::vec4 BackgroundColor = { 0.1f, 0.1f, 0.1f, 1.0f };

		bool operator==(const CameraComponent&) const = default;
	};

	/// A light that shines on lit sprites from where its entity is.
	///
	/// Lights are added to the ambient color of the scene, which is white unless it is
	/// changed and lights everything fully by itself: darken it for lights to stand out
	/// (Scene::SetAmbientColor).
	struct Light2DComponent
	{
		/// A spot light shines along the X axis of its entity. A directional light travels
		/// along it and has no place: it reaches everything.
		LightType Type = LightType::Point;
		glm::vec3 Color = { 1.0f, 1.0f, 1.0f };
		float Intensity = 1.0f;
		/// Point and spot: distance at which the light has faded to nothing, in world units.
		/// The scale of the entity does not change it.
		float Radius = 5.0f;
		/// Point and spot: shape of the fade. Higher values keep the light near its center.
		float Falloff = 1.0f;
		/// Point and spot: how far above the sprites the light is. Low lights graze them and
		/// bring out normal maps, high lights fall evenly.
		float Height = 1.0f;
		/// Spot: angle from the middle of the cone within which the light has full strength,
		/// and angle at which it has faded to nothing. In radians, from zero to half a turn.
		/// An outer angle that is not the larger gives the cone a hard edge at the inner one.
		float InnerAngle = glm::radians(20.0f);
		float OuterAngle = glm::radians(30.0f);
		/// Directional: angle between the light and the sprites, in radians. A quarter turn
		/// shines straight onto them, which lights flat sprites fully and evenly.
		float Elevation = glm::radians(45.0f);
		bool Enabled = true;

		bool operator==(const Light2DComponent&) const = default;
	};

	/// Every collision layer, one bit for each of the 32 there are.
	inline constexpr uint32_t AllCollisionLayers = 0xFFFFFFFF;

	/// How a body takes part in the physics of its scene.
	enum class RigidbodyType
	{
		Static = 0, ///< Stays where it is put, whatever runs into it: walls and floors.
		Kinematic,  ///< Moves at the velocity it is given and pushes dynamic bodies aside; nothing pushes it.
		Dynamic     ///< Falls, is pushed and bounces off what it runs into.
	};

	/// What the kinds of body are called in scene files.
	inline constexpr std::pair<RigidbodyType, std::string_view> RigidbodyTypeNames[] = {
		{ RigidbodyType::Static, "Static" },
		{ RigidbodyType::Kinematic, "Kinematic" },
		{ RigidbodyType::Dynamic, "Dynamic" }
	};

	/// Makes an entity a body that the physics of its scene moves while the scene runs (see
	/// PhysicsWorld2D). The shape of the body is made of the colliders of the entity and of
	/// the entities below it; see BoxCollider2DComponent.
	///
	/// After every physics step the transform of the entity says where the body went, and
	/// this component how fast it moves. What is changed in either takes effect at the next
	/// step: a changed transform puts the body there, a changed velocity sets it going.
	/// Values that are not finite are not used, and an entity whose transform is not finite,
	/// or further than PhysicsWorld2D::WorldLimit from the origin, has no body.
	struct Rigidbody2DComponent
	{
		RigidbodyType Type = RigidbodyType::Dynamic;
		/// In units per second, along the axes of the world. Nothing moves faster than
		/// PhysicsWorld2D::MaxSpeed.
		glm::vec2 LinearVelocity = { 0.0f, 0.0f };
		/// In radians per second, counter-clockwise.
		float AngularVelocity = 0.0f;
		/// How strongly gravity pulls the body: 0 lets it float, values below 0 make it rise.
		/// Limited to PhysicsWorld2D::GravityLimit either way.
		float GravityScale = 1.0f;
		/// How quickly the body slows down by itself, as if it moved through water. 0 does
		/// not slow it down, and values below 0 count as 0.
		float LinearDamping = 0.0f;
		/// The same for turning.
		float AngularDamping = 0.0f;
		/// Keeps the body from turning. What runs into it still pushes it along.
		bool FixedRotation = false;
		/// Dynamic bodies only: keeps a fast body from passing through other moving bodies, as
		/// nothing passes through static ones. Takes time; meant for projectiles.
		bool Bullet = false;
		/// Whether the body may fall asleep when it comes to rest, which saves time until
		/// something wakes it.
		bool AllowSleep = true;

		bool operator==(const Rigidbody2DComponent&) const = default;
	};

	/// A box that collides with others while the scene runs.
	///
	/// Every collider belongs to the body of the nearest entity at or above its own that has
	/// a Rigidbody2DComponent: the colliders of the entities below a body make up its shape
	/// along with its own. A collider with no such entity is a static body of its own, which
	/// is all a wall needs. An entity can have one collider of each kind.
	///
	/// Colliders are measured in the units of their entity: its scale applies. One that is
	/// less than PhysicsWorld2D::MinimumColliderSize across, or not finite, collides with
	/// nothing, and so may a box that is turned in its body and more than 100,000 times as long
	/// as it is wide. These members are the same for every kind of collider:
	struct BoxCollider2DComponent
	{
		/// Where the middle of the collider is.
		glm::vec2 Offset = { 0.0f, 0.0f };
		/// Width and height. One by one covers the sprite of the entity.
		glm::vec2 Size = { 1.0f, 1.0f };
		/// Mass per square unit. A body weighs what its colliders do, and a dynamic body
		/// whose colliders weigh nothing weighs 1. Values below 0 count as 0, and the three
		/// values here count as PhysicsWorld2D::MaterialLimit when they are larger.
		float Density = 1.0f;
		/// How much the collider holds on to what slides along it: 0 is ice. Two colliders hold
		/// on to each other by the square root of the product of their frictions, so ice is
		/// slippery whatever slides on it. Values below 0 count as 0.
		float Friction = 0.6f;
		/// How much it bounces: 0 not at all, 1 back as fast as it came. Two colliders bounce
		/// as much as the bouncier one. Values below 0 count as 0.
		float Restitution = 0.0f;
		/// A trigger collides with nothing and weighs nothing: it tells what enters it and what
		/// leaves it, other triggers included.
		bool IsTrigger = false;
		/// The collision layers the collider is in, one bit for each. A collider in no layer
		/// collides with nothing, and no query finds it.
		uint32_t CollisionLayers = 1;
		/// The layers of the colliders it collides with. Two colliders collide when each is in
		/// a layer the other collides with. Queries look at the layers alone.
		uint32_t CollisionMask = AllCollisionLayers;

		bool operator==(const BoxCollider2DComponent&) const = default;
	};

	/// A circle that collides with others while the scene runs; see BoxCollider2DComponent.
	/// An entity that is scaled unevenly makes it as large as its larger scale says: circles
	/// cannot be stretched.
	struct CircleCollider2DComponent
	{
		glm::vec2 Offset = { 0.0f, 0.0f };
		/// A radius of 0.5 covers the sprite of the entity.
		float Radius = 0.5f;
		float Density = 1.0f;
		float Friction = 0.6f;
		float Restitution = 0.0f;
		bool IsTrigger = false;
		uint32_t CollisionLayers = 1;
		uint32_t CollisionMask = AllCollisionLayers;

		bool operator==(const CircleCollider2DComponent&) const = default;
	};

	/// A capsule that collides with others while the scene runs; see BoxCollider2DComponent.
	/// It fills a box of its size, with the shorter sides rounded off: the ends are half
	/// circles. One as wide as it is high is a circle.
	struct CapsuleCollider2DComponent
	{
		glm::vec2 Offset = { 0.0f, 0.0f };
		glm::vec2 Size = { 0.5f, 1.0f };
		float Density = 1.0f;
		float Friction = 0.6f;
		float Restitution = 0.0f;
		bool IsTrigger = false;
		uint32_t CollisionLayers = 1;
		uint32_t CollisionMask = AllCollisionLayers;

		bool operator==(const CapsuleCollider2DComponent&) const = default;
	};

	/// Plays an audio clip while the scene runs (see SceneAudio): as it is, or from where its
	/// entity is when it is spatial.
	///
	/// A source plays by itself when the scene starts, when its entity appears in the running
	/// scene and when the entity becomes active again, as far as PlayOnStart says so. Games
	/// play, pause and stop it through SceneAudio. The source of an entity that is destroyed
	/// or deactivated stops. Changes are taken on when the scene updates next, and a new clip
	/// stops the source.
	struct AudioSourceComponent
	{
		/// The sound file, which is loaded when the source first plays. Without one, and with
		/// one that cannot be loaded, the source is silent.
		AssetRef<AudioClip> Clip;
		/// How loud the source is: 0 is silent, 1 as loud as its clip. Values below 0, and
		/// values that are not numbers, count as 0, and values above Sound::MaxVolume as that.
		float Volume = 1.0f;
		/// How fast the clip plays, which raises or lowers its pitch along: 2 is twice as fast
		/// and an octave higher. Values that are not numbers count as 1, and values beyond
		/// Sound::MinPitch or Sound::MaxPitch as the nearer of the two.
		float Pitch = 1.0f;
		/// Whether the clip starts over, without a gap, when it ends.
		bool Loop = false;
		/// Whether the source plays as soon as it takes part in the running scene.
		bool PlayOnStart = true;
		/// Whether the source is heard from where its entity is: the further it is from the
		/// listener (see AudioListenerComponent), the quieter, and from the side it is on.
		/// Other sources are heard as they are, wherever they are.
		bool Spatial = false;
		/// Spatial sources: within this distance from the listener, in world units, the source
		/// is heard at its full volume.
		float MinDistance = 1.0f;
		/// Spatial sources: from this distance on the source is not heard, and in between its
		/// volume falls evenly. A maximum that is not greater than the minimum ends the sound
		/// there. Values of either distance below 0, and values that are not numbers, count
		/// as 0.
		float MaxDistance = 20.0f;

		bool operator==(const AudioSourceComponent&) const = default;
	};

	/// Where the spatial sources of the scene are heard from: the first active entity of the
	/// hierarchy that has a listener (see Scene::GetAudioListenerEntity). Without one the
	/// primary camera listens, and without that the origin of the world.
	struct AudioListenerComponent
	{
		/// How far to one side of the listener a source has to be to be heard from that side
		/// only, in world units along the X axis of the listener's entity, which points to its
		/// right. Nearer the middle, a source is heard from both sides, more from its own.
		/// Values below 0, and values that are not numbers, count as 0: every source is then
		/// heard from its side only.
		float PanDistance = 10.0f;

		bool operator==(const AudioListenerComponent&) const = default;
	};

	/// The kinds of value a field of a script holds; see ScriptComponent.
	enum class ScriptFieldType
	{
		Bool = 0, ///< bool
		Int,      ///< int, as far as 64 bits hold it
		Float,    ///< float
		String,   ///< str
		Vec2,     ///< strata.Vec2
		Vec3,     ///< strata.Vec3
		Vec4,     ///< strata.Vec4
		Entity    ///< strata.Entity: an entity of the same scene, or none
	};

	/// What the kinds of field are called in scene files.
	inline constexpr std::pair<ScriptFieldType, std::string_view> ScriptFieldTypeNames[] = {
		{ ScriptFieldType::Bool, "Bool" },
		{ ScriptFieldType::Int, "Int" },
		{ ScriptFieldType::Float, "Float" },
		{ ScriptFieldType::String, "String" },
		{ ScriptFieldType::Vec2, "Vec2" },
		{ ScriptFieldType::Vec3, "Vec3" },
		{ ScriptFieldType::Vec4, "Vec4" },
		{ ScriptFieldType::Entity, "Entity" }
	};

	/// The value of a field of a script. The alternatives are in the order of ScriptFieldType,
	/// so that the index of a value is its kind. An entity is named by its identifier, and the
	/// null identifier names none.
	using ScriptFieldValue = std::variant<bool, int64_t, double, std::string, glm::vec2, glm::vec3, glm::vec4, UUID>;

	/// The kind of a value of a field of a script.
	inline ScriptFieldType GetScriptFieldType(const ScriptFieldValue& value)
	{
		return (ScriptFieldType)value.index();
	}

	/// Gives an entity a script: a Python class derived from strata.Script, defined at the
	/// top of a file among the assets of the game. While the scene runs, every active entity
	/// with the component has an instance of its class, which hears of the updates of the
	/// scene, of its physics and of the end of the entity; see SceneScripts.
	struct ScriptComponent
	{
		/// The asset path of the Python file: "Scripts/Player.py", which is the module
		/// Scripts.Player. The path is found whatever its case, as asset paths are.
		std::string File;
		/// The name of the class.
		std::string ClassName;
		/// Values for fields of the class, by name, in place of the values the class gives
		/// them. A field is an attribute of the class whose type annotation is one of the
		/// kinds of ScriptFieldType, and a new instance starts out with these values. Values
		/// for fields the class does not have, and values of another kind than the field,
		/// are not used, except that an Int value does for a Float field.
		std::map<std::string, ScriptFieldValue> Fields;

		bool operator==(const ScriptComponent&) const = default;
	};

	/// A list of component types.
	template<typename... Component>
	struct ComponentGroup
	{
	};

	/// What every entity has from the moment it is created until it is destroyed.
	using RequiredComponents = ComponentGroup<IDComponent, TagComponent, ActiveComponent, TransformComponent, RelationshipComponent>;

	/// What can be added to an entity and removed from it.
	using OptionalComponents = ComponentGroup<SpriteRendererComponent, CircleRendererComponent, TextComponent, CameraComponent, Light2DComponent,
		Rigidbody2DComponent, BoxCollider2DComponent, CircleCollider2DComponent, CapsuleCollider2DComponent,
		AudioSourceComponent, AudioListenerComponent, ScriptComponent>;

	/// The name of a component type in scene files and in messages.
	template<typename T>
	inline constexpr std::string_view ComponentName = {};

	template<>
	inline constexpr std::string_view ComponentName<IDComponent> = "ID";
	template<>
	inline constexpr std::string_view ComponentName<TagComponent> = "Tag";
	template<>
	inline constexpr std::string_view ComponentName<ActiveComponent> = "Active";
	template<>
	inline constexpr std::string_view ComponentName<TransformComponent> = "Transform";
	template<>
	inline constexpr std::string_view ComponentName<RelationshipComponent> = "Relationship";
	template<>
	inline constexpr std::string_view ComponentName<SpriteRendererComponent> = "SpriteRenderer";
	template<>
	inline constexpr std::string_view ComponentName<CircleRendererComponent> = "CircleRenderer";
	template<>
	inline constexpr std::string_view ComponentName<TextComponent> = "Text";
	template<>
	inline constexpr std::string_view ComponentName<CameraComponent> = "Camera";
	template<>
	inline constexpr std::string_view ComponentName<Light2DComponent> = "Light2D";
	template<>
	inline constexpr std::string_view ComponentName<Rigidbody2DComponent> = "Rigidbody2D";
	template<>
	inline constexpr std::string_view ComponentName<BoxCollider2DComponent> = "BoxCollider2D";
	template<>
	inline constexpr std::string_view ComponentName<CircleCollider2DComponent> = "CircleCollider2D";
	template<>
	inline constexpr std::string_view ComponentName<CapsuleCollider2DComponent> = "CapsuleCollider2D";
	template<>
	inline constexpr std::string_view ComponentName<AudioSourceComponent> = "AudioSource";
	template<>
	inline constexpr std::string_view ComponentName<AudioListenerComponent> = "AudioListener";
	template<>
	inline constexpr std::string_view ComponentName<ScriptComponent> = "Script";

	/// Whether a type is on a list of component types.
	template<typename T, typename Group>
	inline constexpr bool IsInComponentGroup = false;

	template<typename T, typename... Component>
	inline constexpr bool IsInComponentGroup<T, ComponentGroup<Component...>> = (std::is_same_v<T, Component> || ...);

	/// A component that can be added to an entity and removed from it.
	template<typename T>
	concept OptionalComponent = IsInComponentGroup<T, OptionalComponents>;

	/// A component of the engine. Entities hold nothing else, so that everything an entity has
	/// is copied, saved and loaded with it.
	template<typename T>
	concept AnyComponent = OptionalComponent<T> || IsInComponentGroup<T, RequiredComponents>;

}
