#include "stpch.h"
#include "Strata/Scripting/ScriptGlue.h"

#include "Strata/Asset/AssetPath.h"
#include "Strata/Audio/SceneAudio.h"
#include "Strata/Math/Math.h"
#include "Strata/Physics/PhysicsWorld2D.h"
#include "Strata/Renderer/PixelTexture.h"
#include "Strata/Scene/Components.h"

#include <pybind11/native_enum.h>

#include <cmath>
#include <limits>
#include <optional>
#include <type_traits>

namespace Strata {

	namespace {

		// A component of an entity as scripts hold it: every use looks for it anew, so that
		// what a script holds can neither outlive the component nor see another one.
		template<typename T>
		struct ComponentProxy
		{
			ScriptEntity Owner;

			Entity GetEntity() const
			{
				return ResolveEntity(Owner);
			}

			// The entity, which has to have the component still.
			Entity Require() const
			{
				const Entity entity = ResolveEntity(Owner);
				if (!entity.HasComponent<T>())
					throw std::runtime_error(fmt::format("the entity '{0}' no longer has a {1}", entity.GetName(), ComponentName<T>));

				return entity;
			}

			T& Get() const
			{
				return Require().template GetComponent<T>();
			}
		};

		template<typename T>
		using ComponentClass = py::class_<ComponentProxy<T>>;

		// The components scripts reach through classes of the module: all but the script.
		using ScriptedComponents = ComponentGroup<TransformComponent, SpriteRendererComponent, CircleRendererComponent, TextComponent,
			CameraComponent, Light2DComponent, Rigidbody2DComponent, BoxCollider2DComponent, CircleCollider2DComponent,
			CapsuleCollider2DComponent, AudioSourceComponent, AudioListenerComponent>;

		template<typename... Component>
		constexpr bool CoversOptionalComponents(ComponentGroup<Component...>)
		{
			return ((std::is_same_v<Component, ScriptComponent> || IsInComponentGroup<Component, ScriptedComponents>) && ...);
		}

		static_assert(CoversOptionalComponents(OptionalComponents()), "A new component needs a class in ComponentBindings.cpp");

		// Calls @p function with the type of the component that a class of the module stands
		// for. Returns false for anything else.
		template<typename Function, typename... Component>
		bool VisitComponentType(ComponentGroup<Component...>, const py::handle& type, Function&& function)
		{
			return ((type.is(py::type::of<ComponentProxy<Component>>()) ? (function(std::type_identity<Component>()), true) : false) || ...);
		}

		[[noreturn]] void ThrowNotAComponent(const py::handle& type)
		{
			throw py::type_error(fmt::format("{0} is not a component: components are classes of strata such as strata.SpriteRenderer",
				py::repr(type).cast<std::string>()));
		}

		template<typename Value>
		void CheckValue(const Value& value, const char* name)
		{
			if constexpr (std::is_same_v<Value, float> || std::is_same_v<Value, glm::vec2> || std::is_same_v<Value, glm::vec3> || std::is_same_v<Value, glm::vec4>)
				RequireFinite(value, name);
		}

		// A property for a member of a component. Numbers have to be finite.
		template<typename T, typename Value>
		void Property(ComponentClass<T>& type, const char* name, Value T::* member, const char* documentation)
		{
			type.def_property(name,
				[member](const ComponentProxy<T>& proxy) { return proxy.Get().*member; },
				[member, name](const ComponentProxy<T>& proxy, const Value& value)
				{
					CheckValue(value, name);
					proxy.Get().*member = value;
				},
				documentation);
		}

		// A property for a whole number of a component, checked against the range it has.
		template<typename T, typename Integer>
		void IntegerProperty(ComponentClass<T>& type, const char* name, Integer T::* member, const char* documentation)
		{
			type.def_property(name,
				[member](const ComponentProxy<T>& proxy) { return (int64_t)(proxy.Get().*member); },
				[member, name](const ComponentProxy<T>& proxy, int64_t value)
				{
					constexpr int64_t minimum = (int64_t)std::numeric_limits<Integer>::min();
					constexpr int64_t maximum = (int64_t)std::numeric_limits<Integer>::max();
					if (value < minimum || value > maximum)
						throw py::value_error(fmt::format("{0} has to be from {1} to {2}, not {3}", name, minimum, maximum, value));

					proxy.Get().*member = (Integer)value;
				},
				documentation);
		}

		// A property for an asset of a component, which scripts see as its asset path: "" for
		// none. None does for "" as well. Textures may also be a PixelTexture, which scripts
		// get back as it is.
		template<typename T, typename Asset>
		void AssetProperty(ComponentClass<T>& type, const char* name, AssetRef<Asset> T::* member, const char* documentation)
		{
			constexpr bool texture = std::is_same_v<Asset, Texture2D>;
			type.def_property(name,
				[member](const ComponentProxy<T>& proxy) -> py::object
				{
					const AssetRef<Asset>& reference = proxy.Get().*member;
					if constexpr (texture)
					{
						if (reference.GetPath().empty())
						{
							if (Ref<PixelTexture> pixels = std::dynamic_pointer_cast<PixelTexture>(reference.Get()))
								return py::cast(pixels);
						}
					}

					return py::str(reference.GetPath());
				},
				[member, name](const ComponentProxy<T>& proxy, const py::object& value)
				{
					AssetRef<Asset> reference;
					if constexpr (texture)
					{
						if (py::isinstance<PixelTexture>(value))
						{
							reference.SetAsset(value.cast<Ref<PixelTexture>>());
							proxy.Get().*member = std::move(reference);
							return;
						}
					}

					if (!value.is_none())
					{
						if (!py::isinstance<py::str>(value))
						{
							throw py::type_error(fmt::format("{0} is an asset path{1}, not {2}", name, texture ? " or a PixelTexture" : "",
								py::repr(value).cast<std::string>()));
						}

						const std::string path = value.cast<std::string>();
						if (!path.empty())
						{
							std::string normalized = AssetPath::Normalize(path);
							if (normalized.empty())
								throw py::value_error(fmt::format("'{0}' is not an asset path", path));

							reference = AssetRef<Asset>(normalized);
						}
					}

					proxy.Get().*member = std::move(reference);
				},
				documentation);
		}

		// A vector, or a sequence that the vector type takes, as a vector; nothing for a sequence
		// it does not take. Not for None, which pybind11 casts to no vector at all.
		template<typename Vector>
		std::optional<Vector> ToVector(const py::object& value)
		{
			try
			{
				return value.cast<Vector>();
			}
			catch (const py::cast_error&)
			{
				return std::nullopt;
			}
		}

		// A position as Transform takes it: a Vec3, or a Vec2 that keeps @p z.
		glm::vec3 ToPosition(const py::object& value, float z, const char* name)
		{
			const bool sequence = py::isinstance<py::tuple>(value) || py::isinstance<py::list>(value);
			std::optional<glm::vec3> position;
			if (py::isinstance<glm::vec2>(value) || (sequence && py::len(value) == 2))
			{
				if (const std::optional<glm::vec2> xy = ToVector<glm::vec2>(value))
					position = glm::vec3(*xy, z);
			}
			else if (py::isinstance<glm::vec3>(value) || (sequence && py::len(value) == 3))
			{
				position = ToVector<glm::vec3>(value);
			}

			if (!position)
			{
				throw py::type_error(fmt::format("{0} has to be a Vec2 or a Vec3, not {1}", name,
					py::type::of(value).attr("__name__").cast<std::string>()));
			}

			RequireFinite(*position, name);
			return *position;
		}

		template<typename T>
		ComponentClass<T> BindComponent(py::module_& module, const char* documentation)
		{
			ComponentClass<T> type(module, ComponentName<T>.data(), documentation, py::is_final());
			type.def_property_readonly("entity", [](const ComponentProxy<T>& proxy)
			{
				return py::cast(ScriptEntity{ proxy.GetEntity(), proxy.Owner.RunID });
			}, "The entity of the component.");
			type.def("__eq__", [](const ComponentProxy<T>& proxy, const py::object& other) -> py::object
			{
				if (!py::isinstance<ComponentProxy<T>>(other))
					return py::reinterpret_borrow<py::object>(Py_NotImplemented);

				return py::bool_(proxy.Owner == other.cast<const ComponentProxy<T>&>().Owner);
			}, py::is_operator());
			type.def("__hash__", [](const ComponentProxy<T>& proxy)
			{
				return py::hash(py::make_tuple(ComponentName<T>.data(), (uint32_t)(EntityHandle)proxy.Owner.Handle, proxy.Owner.RunID));
			});
			type.def("__repr__", [](const ComponentProxy<T>& proxy)
			{
				const py::object entity = py::cast(proxy.Owner);
				return fmt::format("<{0} of {1}>", ComponentName<T>, py::repr(entity).cast<std::string>());
			});
			return type;
		}

		PhysicsWorld2D& GetPhysics(Entity entity)
		{
			PhysicsWorld2D* physics = entity.GetScene()->GetPhysicsWorld();
			ST_CORE_ASSERT(physics, "A scene whose scripts run has physics");
			return *physics;
		}

		SceneAudio& GetAudio(Entity entity)
		{
			SceneAudio* audio = entity.GetScene()->GetAudio();
			ST_CORE_ASSERT(audio, "A scene whose scripts run has sounds");
			return *audio;
		}

		void BindTransform(py::module_& module)
		{
			using Proxy = ComponentProxy<TransformComponent>;
			auto type = BindComponent<TransformComponent>(module,
				"Where an entity is, relative to its parent: every entity has one. Rotations are in radians, counterclockwise.");
			type.def_property("position",
				[](const Proxy& proxy) { return proxy.Get().Translation; },
				[](const Proxy& proxy, const py::object& value)
				{
					const glm::vec3 position = ToPosition(value, proxy.Get().Translation.z, "position");
					proxy.Get().Translation = position;
				},
				"The position relative to the parent. A Vec2 sets x and y and keeps z.");
			Property(type, "rotation", &TransformComponent::Rotation, "The rotation relative to the parent, in radians.");
			Property(type, "scale", &TransformComponent::Scale, "The scale relative to the parent.");
			type.def_property("world_position",
				[](const Proxy& proxy) { return glm::vec3(proxy.GetEntity().GetWorldTransform()[3]); },
				[](const Proxy& proxy, const py::object& value)
				{
					const Entity entity = proxy.GetEntity();
					const glm::vec3 position = ToPosition(value, entity.GetWorldTransform()[3].z, "world_position");
					glm::vec3 local = position;
					if (const Entity parent = entity.GetParent())
					{
						glm::mat4 inverse(1.0f);
						if (!Math::InverseTransform(parent.GetWorldTransform(), inverse))
							throw py::value_error("the world position cannot be set: a parent is scaled to nothing");

						local = glm::vec3(inverse * glm::vec4(position, 1.0f));
					}

					RequireFinite(local, "world_position");
					proxy.Get().Translation = local;
				},
				"The position in the world. A Vec2 sets x and y and keeps z.");
			type.def_property_readonly("world_rotation", [](const Proxy& proxy)
			{
				glm::vec3 translation(0.0f);
				float rotation = 0.0f;
				glm::vec2 scale(1.0f);
				Math::DecomposeTransform(proxy.GetEntity().GetWorldTransform(), translation, rotation, scale);
				return rotation;
			}, "The rotation in the world, in radians.");
			type.def_property_readonly("world_scale", [](const Proxy& proxy)
			{
				glm::vec3 translation(0.0f);
				float rotation = 0.0f;
				glm::vec2 scale(1.0f);
				Math::DecomposeTransform(proxy.GetEntity().GetWorldTransform(), translation, rotation, scale);
				return scale;
			}, "The scale in the world.");
		}

		void BindRenderers(py::module_& module)
		{
			auto sprite = BindComponent<SpriteRendererComponent>(module, "Draws a texture, or a rectangle of a color, where the entity is.");
			Property(sprite, "color", &SpriteRendererComponent::Color, "The color the texture is multiplied with: red, green, blue and alpha from 0 to 1.");
			AssetProperty(sprite, "texture", &SpriteRendererComponent::Texture, "The asset path of the texture, the PixelTexture to draw, or \"\" for a plain rectangle.");
			AssetProperty(sprite, "normal_map", &SpriteRendererComponent::NormalMap, "The asset path of the normal map that lights use, a PixelTexture that holds one, or \"\" for none.");
			Property(sprite, "uv_min", &SpriteRendererComponent::UVMin, "The top left of the part of the texture to draw, from 0 to 1.");
			Property(sprite, "uv_max", &SpriteRendererComponent::UVMax, "The bottom right of the part of the texture to draw, from 0 to 1.");
			Property(sprite, "tiling", &SpriteRendererComponent::Tiling, "How often the texture repeats across the sprite.");
			Property(sprite, "pixels_per_unit", &SpriteRendererComponent::PixelsPerUnit,
				"How many texels make one unit of the world, which sizes the sprite after its texture; 0 for a sprite of one unit.");
			Property(sprite, "flip_x", &SpriteRendererComponent::FlipX, "Whether the texture is mirrored left to right.");
			Property(sprite, "flip_y", &SpriteRendererComponent::FlipY, "Whether the texture is mirrored top to bottom.");
			Property(sprite, "lit", &SpriteRendererComponent::Lit, "Whether lights and the ambient color of the scene light the sprite.");
			Property(sprite, "visible", &SpriteRendererComponent::Visible, "Whether the sprite is drawn.");
			IntegerProperty(sprite, "sorting_layer", &SpriteRendererComponent::SortingLayer, "Layers with higher numbers are drawn over those with lower ones.");
			IntegerProperty(sprite, "order_in_layer", &SpriteRendererComponent::OrderInLayer, "Within a layer, higher numbers are drawn over lower ones.");
			sprite.def_property_readonly("size", [](const ComponentProxy<SpriteRendererComponent>& proxy) { return proxy.Get().GetSize(); },
				"The size of the sprite before the transform scales it.");

			auto circle = BindComponent<CircleRendererComponent>(module, "Draws a circle, or a ring, of a color where the entity is.");
			Property(circle, "color", &CircleRendererComponent::Color, "Red, green, blue and alpha from 0 to 1.");
			Property(circle, "thickness", &CircleRendererComponent::Thickness, "How much of the radius is filled, from the edge in: 1 for a disc.");
			Property(circle, "fade", &CircleRendererComponent::Fade, "How soft the edges are, as a part of the radius.");
			Property(circle, "lit", &CircleRendererComponent::Lit, "Whether lights and the ambient color of the scene light the circle.");
			Property(circle, "visible", &CircleRendererComponent::Visible, "Whether the circle is drawn.");
			IntegerProperty(circle, "sorting_layer", &CircleRendererComponent::SortingLayer, "Layers with higher numbers are drawn over those with lower ones.");
			IntegerProperty(circle, "order_in_layer", &CircleRendererComponent::OrderInLayer, "Within a layer, higher numbers are drawn over lower ones.");

			auto text = BindComponent<TextComponent>(module, "Draws text where the entity is.");
			Property(text, "text", &TextComponent::TextString, "The text to draw.");
			AssetProperty(text, "font", &TextComponent::FontAsset, "The asset path of the font, or \"\" for the font of the engine.");
			Property(text, "color", &TextComponent::Color, "Red, green, blue and alpha from 0 to 1.");
			Property(text, "kerning", &TextComponent::Kerning, "Extra space between characters, in units of the font size.");
			Property(text, "line_spacing", &TextComponent::LineSpacing, "Extra space between lines, in units of the font size.");
			Property(text, "alignment", &TextComponent::Alignment, "How lines line up with the position of the entity.");
			Property(text, "vertical_alignment", &TextComponent::VerticalAlignment, "Where the block of lines is: below the position of the entity, centered on it or above it.");
			Property(text, "visible", &TextComponent::Visible, "Whether the text is drawn.");
			IntegerProperty(text, "sorting_layer", &TextComponent::SortingLayer, "Layers with higher numbers are drawn over those with lower ones.");
			IntegerProperty(text, "order_in_layer", &TextComponent::OrderInLayer, "Within a layer, higher numbers are drawn over lower ones.");
		}

		void BindCameraAndLight(py::module_& module)
		{
			using CameraProxy = ComponentProxy<CameraComponent>;
			auto camera = BindComponent<CameraComponent>(module, "Shows the scene: the primary camera of the scene is what the game shows.");
			Property(camera, "primary", &CameraComponent::Primary, "Whether the scene may be seen through this camera.");
			Property(camera, "background_color", &CameraComponent::BackgroundColor, "The color behind everything: red, green, blue and alpha from 0 to 1.");
			camera.def_property("orthographic_size",
				[](const CameraProxy& proxy) { return proxy.Get().Camera.GetOrthographicSize(); },
				[](const CameraProxy& proxy, float size)
				{
					if (!std::isfinite(size) || size <= 0.0f)
						throw py::value_error(fmt::format("orthographic_size has to be a finite number above 0, not {0}", size));

					proxy.Get().Camera.SetOrthographicSize(size);
				},
				"How much of the world the camera shows from top to bottom, in units.");
			camera.def_property_readonly("near_clip", [](const CameraProxy& proxy) { return proxy.Get().Camera.GetNearClip(); },
				"The depth below which nothing is shown; set_clip changes it.");
			camera.def_property_readonly("far_clip", [](const CameraProxy& proxy) { return proxy.Get().Camera.GetFarClip(); },
				"The depth above which nothing is shown; set_clip changes it.");
			camera.def_property_readonly("aspect_ratio", [](const CameraProxy& proxy) { return proxy.Get().Camera.GetAspectRatio(); },
				"The width of what the camera shows divided by its height, which the viewport sets.");
			camera.def_property_readonly("viewport_size", [](const CameraProxy& proxy) { return glm::vec2(proxy.Get().Camera.GetViewportSize()); },
				"The size of the view of the game in pixels, as of the last time it was drawn through the camera: 1280 by 720 before then.");
			camera.def("set_clip", [](const CameraProxy& proxy, float nearClip, float farClip)
			{
				if (!std::isfinite(nearClip) || !std::isfinite(farClip) || !(nearClip < farClip))
					throw py::value_error(fmt::format("the clip depths have to be finite, near below far, not {0} and {1}", nearClip, farClip));

				proxy.Get().Camera.SetClip(nearClip, farClip);
			}, py::arg("near"), py::arg("far"), "Sets the depths between which the camera shows things.");
			camera.def("viewport_to_world", [](const CameraProxy& proxy, const glm::vec2& point)
			{
				RequireFinite(point, "point");
				const Entity entity = proxy.Require();
				return entity.GetComponent<CameraComponent>().Camera.ViewportToWorld(entity.GetWorldTransform(), point);
			}, py::arg("point"),
				"The point of the world that the camera shows at a point of the view of the game, given in pixels from its top left corner as Input.mouse_position gives them, in a view of viewport_size.");
			camera.def("world_to_viewport", [](const CameraProxy& proxy, const glm::vec2& point)
			{
				RequireFinite(point, "point");
				const Entity entity = proxy.Require();
				return entity.GetComponent<CameraComponent>().Camera.WorldToViewport(entity.GetWorldTransform(), point);
			}, py::arg("point"),
				"The point of the view of the game, in pixels from its top left corner, at which the camera shows a point of the world, in a view of viewport_size.");

			auto light = BindComponent<Light2DComponent>(module, "Lights the lit sprites and circles around the entity.");
			Property(light, "type", &Light2DComponent::Type, "Whether the light is a point, a spot or a directional light.");
			Property(light, "color", &Light2DComponent::Color, "Red, green and blue from 0 to 1.");
			Property(light, "intensity", &Light2DComponent::Intensity, "How bright the light is.");
			Property(light, "radius", &Light2DComponent::Radius, "How far a point or spot light reaches, in units.");
			Property(light, "falloff", &Light2DComponent::Falloff, "How quickly the light fades towards its radius.");
			Property(light, "height", &Light2DComponent::Height, "How far above the sprites the light is, for normal maps.");
			Property(light, "inner_angle", &Light2DComponent::InnerAngle, "Half the angle of the full light of a spot, in radians.");
			Property(light, "outer_angle", &Light2DComponent::OuterAngle, "Half the angle a spot reaches, in radians.");
			Property(light, "elevation", &Light2DComponent::Elevation, "The angle of a directional light above the sprites, in radians.");
			Property(light, "enabled", &Light2DComponent::Enabled, "Whether the light shines.");
		}

		void BindPhysics(py::module_& module)
		{
			using BodyProxy = ComponentProxy<Rigidbody2DComponent>;
			auto body = BindComponent<Rigidbody2DComponent>(module,
				"Lets the physics move the entity, which its colliders and those of the entities below it shape.");
			Property(body, "type", &Rigidbody2DComponent::Type, "Whether the body is static, kinematic or dynamic.");
			Property(body, "linear_velocity", &Rigidbody2DComponent::LinearVelocity, "The velocity in units per second.");
			Property(body, "angular_velocity", &Rigidbody2DComponent::AngularVelocity, "The angular velocity in radians per second, counterclockwise.");
			Property(body, "gravity_scale", &Rigidbody2DComponent::GravityScale, "How strongly gravity pulls the body: 0 for not at all.");
			Property(body, "linear_damping", &Rigidbody2DComponent::LinearDamping, "How quickly the body slows down by itself.");
			Property(body, "angular_damping", &Rigidbody2DComponent::AngularDamping, "How quickly the body stops turning by itself.");
			Property(body, "fixed_rotation", &Rigidbody2DComponent::FixedRotation, "Whether the body keeps from turning.");
			Property(body, "bullet", &Rigidbody2DComponent::Bullet, "Whether the body is kept from passing through others at high speed.");
			Property(body, "allow_sleep", &Rigidbody2DComponent::AllowSleep, "Whether the physics may stop simulating the body while it rests.");
			body.def_property_readonly("mass", [](const BodyProxy& proxy)
			{
				const Entity entity = proxy.Require();
				return GetPhysics(entity).GetMass(entity);
			}, "The mass of a dynamic body in kilograms, from the density and size of its colliders; 0 for other bodies.");
			body.def("apply_force", [](const BodyProxy& proxy, const glm::vec2& force, const std::optional<glm::vec2>& point)
			{
				RequireFinite(force, "force");
				const Entity entity = proxy.Require();
				if (point)
				{
					RequireWithinReach(*point, "point");
					GetPhysics(entity).ApplyForceAtPoint(entity, force, *point);
				}
				else
				{
					GetPhysics(entity).ApplyForce(entity, force);
				}
			}, py::arg("force"), py::arg("point") = py::none(),
				"Pushes a dynamic body during the next step, in newtons: at its center of mass, or at a point of the world, which turns it as well.");
			body.def("apply_impulse", [](const BodyProxy& proxy, const glm::vec2& impulse, const std::optional<glm::vec2>& point)
			{
				RequireFinite(impulse, "impulse");
				const Entity entity = proxy.Require();
				if (point)
				{
					RequireWithinReach(*point, "point");
					GetPhysics(entity).ApplyImpulseAtPoint(entity, impulse, *point);
				}
				else
				{
					GetPhysics(entity).ApplyImpulse(entity, impulse);
				}
			}, py::arg("impulse"), py::arg("point") = py::none(),
				"Changes the velocity of a dynamic body at once, in newton seconds: at its center of mass, or at a point of the world.");
			body.def("apply_torque", [](const BodyProxy& proxy, float torque)
			{
				RequireFinite(torque, "torque");
				const Entity entity = proxy.Require();
				GetPhysics(entity).ApplyTorque(entity, torque);
			}, py::arg("torque"), "Turns a dynamic body during the next step, in newton meters, counterclockwise.");
			body.def("apply_angular_impulse", [](const BodyProxy& proxy, float impulse)
			{
				RequireFinite(impulse, "impulse");
				const Entity entity = proxy.Require();
				GetPhysics(entity).ApplyAngularImpulse(entity, impulse);
			}, py::arg("impulse"), "Changes the angular velocity of a dynamic body at once, counterclockwise.");

			auto box = BindComponent<BoxCollider2DComponent>(module, "A rectangle that collides, for the body of the entity or of one above it.");
			Property(box, "offset", &BoxCollider2DComponent::Offset, "Where the center is, relative to the entity.");
			Property(box, "size", &BoxCollider2DComponent::Size, "The width and height before the transform scales them.");
			Property(box, "density", &BoxCollider2DComponent::Density, "The mass of a square unit, in kilograms.");
			Property(box, "friction", &BoxCollider2DComponent::Friction, "How much the collider resists sliding along others: 0 for ice.");
			Property(box, "restitution", &BoxCollider2DComponent::Restitution, "How much of its speed a collision gives back: 0 for none, 1 for all.");
			Property(box, "is_trigger", &BoxCollider2DComponent::IsTrigger, "Whether the collider only notices what enters it instead of colliding.");
			IntegerProperty(box, "collision_layers", &BoxCollider2DComponent::CollisionLayers, "The layers the collider is on, one bit each.");
			IntegerProperty(box, "collision_mask", &BoxCollider2DComponent::CollisionMask, "The layers the collider collides with, one bit each.");

			auto circle = BindComponent<CircleCollider2DComponent>(module, "A circle that collides, for the body of the entity or of one above it.");
			Property(circle, "offset", &CircleCollider2DComponent::Offset, "Where the center is, relative to the entity.");
			Property(circle, "radius", &CircleCollider2DComponent::Radius, "The radius before the transform scales it.");
			Property(circle, "density", &CircleCollider2DComponent::Density, "The mass of a square unit, in kilograms.");
			Property(circle, "friction", &CircleCollider2DComponent::Friction, "How much the collider resists sliding along others: 0 for ice.");
			Property(circle, "restitution", &CircleCollider2DComponent::Restitution, "How much of its speed a collision gives back: 0 for none, 1 for all.");
			Property(circle, "is_trigger", &CircleCollider2DComponent::IsTrigger, "Whether the collider only notices what enters it instead of colliding.");
			IntegerProperty(circle, "collision_layers", &CircleCollider2DComponent::CollisionLayers, "The layers the collider is on, one bit each.");
			IntegerProperty(circle, "collision_mask", &CircleCollider2DComponent::CollisionMask, "The layers the collider collides with, one bit each.");

			auto capsule = BindComponent<CapsuleCollider2DComponent>(module,
				"An upright capsule that collides, for the body of the entity or of one above it.");
			Property(capsule, "offset", &CapsuleCollider2DComponent::Offset, "Where the center is, relative to the entity.");
			Property(capsule, "size", &CapsuleCollider2DComponent::Size, "The width and the height, caps included, before the transform scales them.");
			Property(capsule, "density", &CapsuleCollider2DComponent::Density, "The mass of a square unit, in kilograms.");
			Property(capsule, "friction", &CapsuleCollider2DComponent::Friction, "How much the collider resists sliding along others: 0 for ice.");
			Property(capsule, "restitution", &CapsuleCollider2DComponent::Restitution, "How much of its speed a collision gives back: 0 for none, 1 for all.");
			Property(capsule, "is_trigger", &CapsuleCollider2DComponent::IsTrigger, "Whether the collider only notices what enters it instead of colliding.");
			IntegerProperty(capsule, "collision_layers", &CapsuleCollider2DComponent::CollisionLayers, "The layers the collider is on, one bit each.");
			IntegerProperty(capsule, "collision_mask", &CapsuleCollider2DComponent::CollisionMask, "The layers the collider collides with, one bit each.");
		}

		void BindAudio(py::module_& module)
		{
			using SourceProxy = ComponentProxy<AudioSourceComponent>;
			auto source = BindComponent<AudioSourceComponent>(module, "Plays a sound where the entity is.");
			AssetProperty(source, "clip", &AudioSourceComponent::Clip, "The asset path of the sound file, or \"\" for none.");
			Property(source, "volume", &AudioSourceComponent::Volume, "How loud the sound is: 0 is silent, 1 as loud as its file.");
			Property(source, "pitch", &AudioSourceComponent::Pitch, "How fast the sound plays: 2 is twice as fast and an octave higher.");
			Property(source, "loop", &AudioSourceComponent::Loop, "Whether the sound starts over when it ends.");
			Property(source, "play_on_start", &AudioSourceComponent::PlayOnStart, "Whether the sound plays when the scene starts.");
			Property(source, "spatial", &AudioSourceComponent::Spatial, "Whether the sound comes from where the entity is, heard from the listener.");
			Property(source, "min_distance", &AudioSourceComponent::MinDistance, "Up to this distance a spatial sound is heard at full volume.");
			Property(source, "max_distance", &AudioSourceComponent::MaxDistance, "From this distance on a spatial sound is not heard at all.");
			source.def("play", [](const SourceProxy& proxy)
			{
				const Entity entity = proxy.Require();
				GetAudio(entity).Play(entity);
			}, "Plays the sound from its start.");
			source.def("pause", [](const SourceProxy& proxy)
			{
				const Entity entity = proxy.Require();
				GetAudio(entity).Pause(entity);
			}, "Pauses the sound where it is.");
			source.def("resume", [](const SourceProxy& proxy)
			{
				const Entity entity = proxy.Require();
				GetAudio(entity).Resume(entity);
			}, "Plays a paused sound on from where it was paused.");
			source.def("stop", [](const SourceProxy& proxy)
			{
				const Entity entity = proxy.Require();
				GetAudio(entity).Stop(entity);
			}, "Stops the sound.");
			source.def_property_readonly("is_playing", [](const SourceProxy& proxy)
			{
				const Entity entity = proxy.Require();
				return GetAudio(entity).IsPlaying(entity);
			}, "Whether the sound plays.");
			source.def_property_readonly("is_paused", [](const SourceProxy& proxy)
			{
				const Entity entity = proxy.Require();
				return GetAudio(entity).IsPaused(entity);
			}, "Whether the sound is paused.");

			auto listener = BindComponent<AudioListenerComponent>(module, "Where the scene is heard from, in place of its primary camera.");
			Property(listener, "pan_distance", &AudioListenerComponent::PanDistance,
				"How far to the side a spatial sound has to be to come from one side alone.");
		}

	}

	void BindComponents(py::module_& module)
	{
		py::native_enum<RigidbodyType>(module, "RigidbodyType", "enum.Enum", "How the physics moves a body.")
			.value("STATIC", RigidbodyType::Static, "Stays where it is put, whatever runs into it: walls and floors.")
			.value("KINEMATIC", RigidbodyType::Kinematic, "Moves at the velocity it is given and pushes dynamic bodies aside; nothing pushes it.")
			.value("DYNAMIC", RigidbodyType::Dynamic, "Falls, is pushed and bounces off what it runs into.")
			.finalize();
		py::native_enum<LightType>(module, "LightType", "enum.Enum", "The kinds of light.")
			.value("POINT", LightType::Point, "Shines in all directions from a position.")
			.value("SPOT", LightType::Spot, "A point light restricted to a cone.")
			.value("DIRECTIONAL", LightType::Directional, "Parallel rays that reach everything, like sunlight.")
			.finalize();
		py::native_enum<TextAlignment>(module, "TextAlignment", "enum.Enum", "How the lines of a text line up with its position.")
			.value("LEFT", TextAlignment::Left, "Lines start at the position.")
			.value("CENTER", TextAlignment::Center, "Lines are centered on the position.")
			.value("RIGHT", TextAlignment::Right, "Lines end at the position.")
			.finalize();
		py::native_enum<TextVerticalAlignment>(module, "TextVerticalAlignment", "enum.Enum", "Where the block of lines of a text is, from its position.")
			.value("TOP", TextVerticalAlignment::Top, "The top of the first line is at the position, and the lines go down from it.")
			.value("CENTER", TextVerticalAlignment::Center, "The block of lines is centered on the position.")
			.value("BOTTOM", TextVerticalAlignment::Bottom, "The bottom of the last line is at the position, and the lines go up from it.")
			.finalize();

		BindTransform(module);
		BindRenderers(module);
		BindCameraAndLight(module);
		BindPhysics(module);
		BindAudio(module);
	}

	void RequireComponentType(const py::handle& type)
	{
		if (!VisitComponentType(ScriptedComponents(), type, [](auto) {}))
			ThrowNotAComponent(type);
	}

	bool HasComponent(Entity entity, const py::handle& type)
	{
		bool result = false;
		if (!VisitComponentType(ScriptedComponents(), type, [&](auto component)
		{
			result = entity.HasComponent<typename decltype(component)::type>();
		}))
			ThrowNotAComponent(type);

		return result;
	}

	py::object GetComponent(const ScriptEntity& entity, const py::handle& type)
	{
		const Entity resolved = ResolveEntity(entity);
		py::object result;
		if (!VisitComponentType(ScriptedComponents(), type, [&](auto component)
		{
			using T = typename decltype(component)::type;
			result = resolved.HasComponent<T>() ? py::cast(ComponentProxy<T>{ entity }) : py::none();
		}))
			ThrowNotAComponent(type);

		return result;
	}

	py::object AddComponent(const ScriptEntity& entity, const py::handle& type)
	{
		const Entity resolved = ResolveEntity(entity);
		py::object result;
		if (!VisitComponentType(ScriptedComponents(), type, [&](auto component)
		{
			using T = typename decltype(component)::type;
			if constexpr (std::is_same_v<T, TransformComponent>)
			{
				throw py::value_error("every entity has a Transform: it cannot be added");
			}
			else
			{
				if (resolved.HasComponent<T>())
					throw py::value_error(fmt::format("the entity '{0}' has a {1} already", resolved.GetName(), ComponentName<T>));

				resolved.AddComponent<T>();
				result = py::cast(ComponentProxy<T>{ entity });
			}
		}))
			ThrowNotAComponent(type);

		return result;
	}

	void RemoveComponent(const ScriptEntity& entity, const py::handle& type)
	{
		const Entity resolved = ResolveEntity(entity);
		if (!VisitComponentType(ScriptedComponents(), type, [&](auto component)
		{
			using T = typename decltype(component)::type;
			if constexpr (std::is_same_v<T, TransformComponent>)
			{
				throw py::value_error("every entity has a Transform: it cannot be removed");
			}
			else
			{
				if (!resolved.HasComponent<T>())
					throw py::value_error(fmt::format("the entity '{0}' has no {1}", resolved.GetName(), ComponentName<T>));

				resolved.RemoveComponent<T>();
			}
		}))
			ThrowNotAComponent(type);
	}

	py::object GetTransform(const ScriptEntity& entity)
	{
		ResolveEntity(entity);
		return py::cast(ComponentProxy<TransformComponent>{ entity });
	}

}
