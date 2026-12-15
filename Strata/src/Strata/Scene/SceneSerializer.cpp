#include "stpch.h"
#include "Strata/Scene/SceneSerializer.h"

#include "Strata/Asset/AssetManager.h"
#include "Strata/Core/FileSystem.h"
#include "Strata/Scene/AssetReferences.h"
#include "Strata/Scene/Components.h"
#include "Strata/Utils/Json.h"

namespace Strata {

	namespace {

		constexpr int c_FileVersion = 1;
		constexpr size_t c_NoRecord = std::numeric_limits<size_t>::max();

		// Reads the path of an asset reference. A reference whose member is missing, or names
		// the path it has, stays as it is, with the asset it holds.
		template<typename T>
		void ReadAssetRef(const Json& json, std::string_view key, AssetRef<T>& reference)
		{
			const std::string path = JsonUtils::GetString(json, key, reference.GetPath());
			if (path != reference.GetPath())
				reference = path;
		}

		Json ToJson(const TransformComponent& transform)
		{
			Json json;
			json["Translation"] = JsonUtils::FromVec3(transform.Translation);
			json["Rotation"] = JsonUtils::FromFloat(transform.Rotation);
			json["Scale"] = JsonUtils::FromVec2(transform.Scale);
			return json;
		}

		void FromJson(const Json& json, TransformComponent& transform)
		{
			transform.Translation = JsonUtils::GetVec3(json, "Translation", transform.Translation);
			transform.Rotation = JsonUtils::GetFloat(json, "Rotation", transform.Rotation);
			transform.Scale = JsonUtils::GetVec2(json, "Scale", transform.Scale);
		}

		Json ToJson(const SpriteRendererComponent& sprite)
		{
			Json json;
			json["Color"] = JsonUtils::FromVec4(sprite.Color);
			json["Texture"] = sprite.Texture.GetPath();
			json["NormalMap"] = sprite.NormalMap.GetPath();
			json["UVMin"] = JsonUtils::FromVec2(sprite.UVMin);
			json["UVMax"] = JsonUtils::FromVec2(sprite.UVMax);
			json["Tiling"] = JsonUtils::FromVec2(sprite.Tiling);
			json["PixelsPerUnit"] = JsonUtils::FromFloat(sprite.PixelsPerUnit);
			json["FlipX"] = sprite.FlipX;
			json["FlipY"] = sprite.FlipY;
			json["Lit"] = sprite.Lit;
			json["Visible"] = sprite.Visible;
			json["SortingLayer"] = sprite.SortingLayer;
			json["OrderInLayer"] = sprite.OrderInLayer;
			return json;
		}

		void FromJson(const Json& json, SpriteRendererComponent& sprite)
		{
			sprite.Color = JsonUtils::GetVec4(json, "Color", sprite.Color);
			ReadAssetRef(json, "Texture", sprite.Texture);
			ReadAssetRef(json, "NormalMap", sprite.NormalMap);
			sprite.UVMin = JsonUtils::GetVec2(json, "UVMin", sprite.UVMin);
			sprite.UVMax = JsonUtils::GetVec2(json, "UVMax", sprite.UVMax);
			sprite.Tiling = JsonUtils::GetVec2(json, "Tiling", sprite.Tiling);
			sprite.PixelsPerUnit = JsonUtils::GetFloat(json, "PixelsPerUnit", sprite.PixelsPerUnit);
			sprite.FlipX = JsonUtils::GetBool(json, "FlipX", sprite.FlipX);
			sprite.FlipY = JsonUtils::GetBool(json, "FlipY", sprite.FlipY);
			sprite.Lit = JsonUtils::GetBool(json, "Lit", sprite.Lit);
			sprite.Visible = JsonUtils::GetBool(json, "Visible", sprite.Visible);
			sprite.SortingLayer = JsonUtils::GetInt(json, "SortingLayer", sprite.SortingLayer);
			sprite.OrderInLayer = JsonUtils::GetInt(json, "OrderInLayer", sprite.OrderInLayer);
		}

		Json ToJson(const CircleRendererComponent& circle)
		{
			Json json;
			json["Color"] = JsonUtils::FromVec4(circle.Color);
			json["Thickness"] = JsonUtils::FromFloat(circle.Thickness);
			json["Fade"] = JsonUtils::FromFloat(circle.Fade);
			json["Lit"] = circle.Lit;
			json["Visible"] = circle.Visible;
			json["SortingLayer"] = circle.SortingLayer;
			json["OrderInLayer"] = circle.OrderInLayer;
			return json;
		}

		void FromJson(const Json& json, CircleRendererComponent& circle)
		{
			circle.Color = JsonUtils::GetVec4(json, "Color", circle.Color);
			circle.Thickness = JsonUtils::GetFloat(json, "Thickness", circle.Thickness);
			circle.Fade = JsonUtils::GetFloat(json, "Fade", circle.Fade);
			circle.Lit = JsonUtils::GetBool(json, "Lit", circle.Lit);
			circle.Visible = JsonUtils::GetBool(json, "Visible", circle.Visible);
			circle.SortingLayer = JsonUtils::GetInt(json, "SortingLayer", circle.SortingLayer);
			circle.OrderInLayer = JsonUtils::GetInt(json, "OrderInLayer", circle.OrderInLayer);
		}

		Json ToJson(const TextComponent& text)
		{
			Json json;
			json["Text"] = text.TextString;
			json["Font"] = text.FontAsset.GetPath();
			json["Color"] = JsonUtils::FromVec4(text.Color);
			json["Kerning"] = JsonUtils::FromFloat(text.Kerning);
			json["LineSpacing"] = JsonUtils::FromFloat(text.LineSpacing);
			json["Alignment"] = JsonUtils::FromEnum(text.Alignment, TextAlignmentNames);
			json["VerticalAlignment"] = JsonUtils::FromEnum(text.VerticalAlignment, TextVerticalAlignmentNames);
			json["Visible"] = text.Visible;
			json["SortingLayer"] = text.SortingLayer;
			json["OrderInLayer"] = text.OrderInLayer;
			return json;
		}

		void FromJson(const Json& json, TextComponent& text)
		{
			text.TextString = JsonUtils::GetString(json, "Text", text.TextString);
			ReadAssetRef(json, "Font", text.FontAsset);
			text.Color = JsonUtils::GetVec4(json, "Color", text.Color);
			text.Kerning = JsonUtils::GetFloat(json, "Kerning", text.Kerning);
			text.LineSpacing = JsonUtils::GetFloat(json, "LineSpacing", text.LineSpacing);
			text.Alignment = JsonUtils::GetEnum(json, "Alignment", TextAlignmentNames, text.Alignment);
			text.VerticalAlignment = JsonUtils::GetEnum(json, "VerticalAlignment", TextVerticalAlignmentNames, text.VerticalAlignment);
			text.Visible = JsonUtils::GetBool(json, "Visible", text.Visible);
			text.SortingLayer = JsonUtils::GetInt(json, "SortingLayer", text.SortingLayer);
			text.OrderInLayer = JsonUtils::GetInt(json, "OrderInLayer", text.OrderInLayer);
		}

		// The aspect ratio is not saved: a camera takes the shape of what it draws into.
		Json ToJson(const CameraComponent& camera)
		{
			Json json;
			json["Primary"] = camera.Primary;
			json["OrthographicSize"] = JsonUtils::FromFloat(camera.Camera.GetOrthographicSize());
			json["NearClip"] = JsonUtils::FromFloat(camera.Camera.GetNearClip());
			json["FarClip"] = JsonUtils::FromFloat(camera.Camera.GetFarClip());
			json["BackgroundColor"] = JsonUtils::FromVec4(camera.BackgroundColor);
			return json;
		}

		void FromJson(const Json& json, CameraComponent& camera)
		{
			camera.Primary = JsonUtils::GetBool(json, "Primary", camera.Primary);
			camera.BackgroundColor = JsonUtils::GetVec4(json, "BackgroundColor", camera.BackgroundColor);

			const float size = JsonUtils::GetFloat(json, "OrthographicSize", camera.Camera.GetOrthographicSize());
			if (size > 0.0f)
				camera.Camera.SetOrthographicSize(size);
			else
				JsonUtils::WarnUnusable(json, "OrthographicSize", "a number greater than 0");

			// The two only make sense in order. Where the file has them the other way round,
			// the near one gives way first, and the far one only if that was not enough. A
			// value that was not used, NaN here, is no part of that.
			const float unused = std::numeric_limits<float>::quiet_NaN();
			const float givenNear = JsonUtils::GetFloat(json, "NearClip", unused);
			const float givenFar = JsonUtils::GetFloat(json, "FarClip", unused);
			float nearClip = std::isnan(givenNear) ? camera.Camera.GetNearClip() : givenNear;
			float farClip = std::isnan(givenFar) ? camera.Camera.GetFarClip() : givenFar;
			if (nearClip >= farClip && !std::isnan(givenNear))
			{
				JsonUtils::WarnUnusable(json, "NearClip", "a number smaller than 'FarClip'");
				nearClip = camera.Camera.GetNearClip();
			}

			// The clips that the camera has are in order: only a far one that was given can be
			// out of order still.
			if (nearClip >= farClip)
			{
				JsonUtils::WarnUnusable(json, "FarClip", "a number greater than 'NearClip'");
				farClip = camera.Camera.GetFarClip();
			}

			camera.Camera.SetClip(nearClip, farClip);
		}

		Json ToJson(const Light2DComponent& light)
		{
			Json json;
			json["Type"] = JsonUtils::FromEnum(light.Type, LightTypeNames);
			json["Color"] = JsonUtils::FromVec3(light.Color);
			json["Intensity"] = JsonUtils::FromFloat(light.Intensity);
			json["Radius"] = JsonUtils::FromFloat(light.Radius);
			json["Falloff"] = JsonUtils::FromFloat(light.Falloff);
			json["Height"] = JsonUtils::FromFloat(light.Height);
			json["InnerAngle"] = JsonUtils::FromFloat(light.InnerAngle);
			json["OuterAngle"] = JsonUtils::FromFloat(light.OuterAngle);
			json["Elevation"] = JsonUtils::FromFloat(light.Elevation);
			json["Enabled"] = light.Enabled;
			return json;
		}

		void FromJson(const Json& json, Light2DComponent& light)
		{
			light.Type = JsonUtils::GetEnum(json, "Type", LightTypeNames, light.Type);
			light.Color = JsonUtils::GetVec3(json, "Color", light.Color);
			light.Intensity = JsonUtils::GetFloat(json, "Intensity", light.Intensity);
			light.Radius = JsonUtils::GetFloat(json, "Radius", light.Radius);
			light.Falloff = JsonUtils::GetFloat(json, "Falloff", light.Falloff);
			light.Height = JsonUtils::GetFloat(json, "Height", light.Height);
			light.InnerAngle = JsonUtils::GetFloat(json, "InnerAngle", light.InnerAngle);
			light.OuterAngle = JsonUtils::GetFloat(json, "OuterAngle", light.OuterAngle);
			light.Elevation = JsonUtils::GetFloat(json, "Elevation", light.Elevation);
			light.Enabled = JsonUtils::GetBool(json, "Enabled", light.Enabled);
		}

		Json ToJson(const Rigidbody2DComponent& body)
		{
			Json json;
			json["Type"] = JsonUtils::FromEnum(body.Type, RigidbodyTypeNames);
			json["LinearVelocity"] = JsonUtils::FromVec2(body.LinearVelocity);
			json["AngularVelocity"] = JsonUtils::FromFloat(body.AngularVelocity);
			json["GravityScale"] = JsonUtils::FromFloat(body.GravityScale);
			json["LinearDamping"] = JsonUtils::FromFloat(body.LinearDamping);
			json["AngularDamping"] = JsonUtils::FromFloat(body.AngularDamping);
			json["FixedRotation"] = body.FixedRotation;
			json["Bullet"] = body.Bullet;
			json["AllowSleep"] = body.AllowSleep;
			return json;
		}

		void FromJson(const Json& json, Rigidbody2DComponent& body)
		{
			body.Type = JsonUtils::GetEnum(json, "Type", RigidbodyTypeNames, body.Type);
			body.LinearVelocity = JsonUtils::GetVec2(json, "LinearVelocity", body.LinearVelocity);
			body.AngularVelocity = JsonUtils::GetFloat(json, "AngularVelocity", body.AngularVelocity);
			body.GravityScale = JsonUtils::GetFloat(json, "GravityScale", body.GravityScale);
			body.LinearDamping = JsonUtils::GetFloat(json, "LinearDamping", body.LinearDamping);
			body.AngularDamping = JsonUtils::GetFloat(json, "AngularDamping", body.AngularDamping);
			body.FixedRotation = JsonUtils::GetBool(json, "FixedRotation", body.FixedRotation);
			body.Bullet = JsonUtils::GetBool(json, "Bullet", body.Bullet);
			body.AllowSleep = JsonUtils::GetBool(json, "AllowSleep", body.AllowSleep);
		}

		// The members every kind of collider has, after the ones that give it its shape.
		template<typename Collider>
		void WriteColliderMembers(const Collider& collider, Json& json)
		{
			json["Density"] = JsonUtils::FromFloat(collider.Density);
			json["Friction"] = JsonUtils::FromFloat(collider.Friction);
			json["Restitution"] = JsonUtils::FromFloat(collider.Restitution);
			json["IsTrigger"] = collider.IsTrigger;
			json["CollisionLayers"] = collider.CollisionLayers;
			json["CollisionMask"] = collider.CollisionMask;
		}

		template<typename Collider>
		void ReadColliderMembers(const Json& json, Collider& collider)
		{
			collider.Density = JsonUtils::GetFloat(json, "Density", collider.Density);
			collider.Friction = JsonUtils::GetFloat(json, "Friction", collider.Friction);
			collider.Restitution = JsonUtils::GetFloat(json, "Restitution", collider.Restitution);
			collider.IsTrigger = JsonUtils::GetBool(json, "IsTrigger", collider.IsTrigger);
			collider.CollisionLayers = JsonUtils::GetUInt32(json, "CollisionLayers", collider.CollisionLayers);
			collider.CollisionMask = JsonUtils::GetUInt32(json, "CollisionMask", collider.CollisionMask);
		}

		Json ToJson(const BoxCollider2DComponent& box)
		{
			Json json;
			json["Offset"] = JsonUtils::FromVec2(box.Offset);
			json["Size"] = JsonUtils::FromVec2(box.Size);
			WriteColliderMembers(box, json);
			return json;
		}

		void FromJson(const Json& json, BoxCollider2DComponent& box)
		{
			box.Offset = JsonUtils::GetVec2(json, "Offset", box.Offset);
			box.Size = JsonUtils::GetVec2(json, "Size", box.Size);
			ReadColliderMembers(json, box);
		}

		Json ToJson(const CircleCollider2DComponent& circle)
		{
			Json json;
			json["Offset"] = JsonUtils::FromVec2(circle.Offset);
			json["Radius"] = JsonUtils::FromFloat(circle.Radius);
			WriteColliderMembers(circle, json);
			return json;
		}

		void FromJson(const Json& json, CircleCollider2DComponent& circle)
		{
			circle.Offset = JsonUtils::GetVec2(json, "Offset", circle.Offset);
			circle.Radius = JsonUtils::GetFloat(json, "Radius", circle.Radius);
			ReadColliderMembers(json, circle);
		}

		Json ToJson(const CapsuleCollider2DComponent& capsule)
		{
			Json json;
			json["Offset"] = JsonUtils::FromVec2(capsule.Offset);
			json["Size"] = JsonUtils::FromVec2(capsule.Size);
			WriteColliderMembers(capsule, json);
			return json;
		}

		void FromJson(const Json& json, CapsuleCollider2DComponent& capsule)
		{
			capsule.Offset = JsonUtils::GetVec2(json, "Offset", capsule.Offset);
			capsule.Size = JsonUtils::GetVec2(json, "Size", capsule.Size);
			ReadColliderMembers(json, capsule);
		}

		Json ToJson(const AudioSourceComponent& source)
		{
			Json json;
			json["Clip"] = source.Clip.GetPath();
			json["Volume"] = JsonUtils::FromFloat(source.Volume);
			json["Pitch"] = JsonUtils::FromFloat(source.Pitch);
			json["Loop"] = source.Loop;
			json["PlayOnStart"] = source.PlayOnStart;
			json["Spatial"] = source.Spatial;
			json["MinDistance"] = JsonUtils::FromFloat(source.MinDistance);
			json["MaxDistance"] = JsonUtils::FromFloat(source.MaxDistance);
			return json;
		}

		void FromJson(const Json& json, AudioSourceComponent& source)
		{
			ReadAssetRef(json, "Clip", source.Clip);
			source.Volume = JsonUtils::GetFloat(json, "Volume", source.Volume);
			source.Pitch = JsonUtils::GetFloat(json, "Pitch", source.Pitch);
			source.Loop = JsonUtils::GetBool(json, "Loop", source.Loop);
			source.PlayOnStart = JsonUtils::GetBool(json, "PlayOnStart", source.PlayOnStart);
			source.Spatial = JsonUtils::GetBool(json, "Spatial", source.Spatial);
			source.MinDistance = JsonUtils::GetFloat(json, "MinDistance", source.MinDistance);
			source.MaxDistance = JsonUtils::GetFloat(json, "MaxDistance", source.MaxDistance);
		}

		Json ToJson(const AudioListenerComponent& listener)
		{
			Json json;
			json["PanDistance"] = JsonUtils::FromFloat(listener.PanDistance);
			return json;
		}

		void FromJson(const Json& json, AudioListenerComponent& listener)
		{
			listener.PanDistance = JsonUtils::GetFloat(json, "PanDistance", listener.PanDistance);
		}

		// The value of a field of a script, as an object that names its kind: "Type", and
		// holds the value: "Value". Numbers JSON cannot hold, and the null identifier, are
		// written as null.
		Json ToJson(const ScriptFieldValue& value)
		{
			Json json;
			json["Type"] = JsonUtils::FromEnum(GetScriptFieldType(value), ScriptFieldTypeNames);

			Json& member = json["Value"];
			switch (GetScriptFieldType(value))
			{
				case ScriptFieldType::Bool:
					member = std::get<bool>(value);
					break;
				case ScriptFieldType::Int:
					member = std::get<int64_t>(value);
					break;
				case ScriptFieldType::Float:
					if (const double number = std::get<double>(value); std::isfinite(number))
						member = number;
					break;
				case ScriptFieldType::String:
					member = std::get<std::string>(value);
					break;
				case ScriptFieldType::Vec2:
					member = JsonUtils::FromVec2(std::get<glm::vec2>(value));
					break;
				case ScriptFieldType::Vec3:
					member = JsonUtils::FromVec3(std::get<glm::vec3>(value));
					break;
				case ScriptFieldType::Vec4:
					member = JsonUtils::FromVec4(std::get<glm::vec4>(value));
					break;
				case ScriptFieldType::Entity:
					if (const UUID entity = std::get<UUID>(value); entity.IsValid())
						member = JsonUtils::FromUUID(entity);
					break;
			}

			return json;
		}

		// Reads what ToJson writes for the value of a field. No value when it cannot be used.
		std::optional<ScriptFieldValue> ReadScriptFieldValue(const Json& json)
		{
			const Json* type = JsonUtils::Find(json, "Type");
			const Json* value = JsonUtils::Find(json, "Value");
			const std::optional<ScriptFieldType> kind = type ? JsonUtils::ToEnum(*type, ScriptFieldTypeNames) : std::nullopt;
			if (!kind || !value)
				return std::nullopt;

			switch (*kind)
			{
				case ScriptFieldType::Bool:
					if (value->is_boolean())
						return value->get<bool>();
					break;
				case ScriptFieldType::Int:
					// Unsigned numbers are those too large to be signed ones.
					if (value->is_number_integer() && !value->is_number_unsigned())
						return value->get<int64_t>();
					if (value->is_number_unsigned() && value->get<uint64_t>() <= (uint64_t)std::numeric_limits<int64_t>::max())
						return (int64_t)value->get<uint64_t>();
					break;
				case ScriptFieldType::Float:
					if (value->is_number() && std::isfinite(value->get<double>()))
						return value->get<double>();
					break;
				case ScriptFieldType::String:
					if (value->is_string())
						return value->get<std::string>();
					break;
				case ScriptFieldType::Vec2:
					if (const std::optional<glm::vec2> vector = JsonUtils::ToVec2(*value))
						return *vector;
					break;
				case ScriptFieldType::Vec3:
					if (const std::optional<glm::vec3> vector = JsonUtils::ToVec3(*value))
						return *vector;
					break;
				case ScriptFieldType::Vec4:
					if (const std::optional<glm::vec4> vector = JsonUtils::ToVec4(*value))
						return *vector;
					break;
				case ScriptFieldType::Entity:
					if (value->is_null())
						return UUID::Null();
					if (const UUID entity = JsonUtils::ToUUID(*value); entity.IsValid())
						return entity;
					break;
			}

			return std::nullopt;
		}

		Json ToJson(const ScriptComponent& script)
		{
			Json fields = Json::object();
			for (const auto& [name, value] : script.Fields)
				fields[name] = ToJson(value);

			Json json;
			json["File"] = script.File;
			json["Class"] = script.ClassName;
			json["Fields"] = std::move(fields);
			return json;
		}

		void FromJson(const Json& json, ScriptComponent& script)
		{
			script.File = JsonUtils::GetString(json, "File", script.File);
			script.ClassName = JsonUtils::GetString(json, "Class", script.ClassName);

			const Json* fields = JsonUtils::FindObject(json, "Fields");
			if (!fields)
				return;

			for (auto it = fields->begin(); it != fields->end(); ++it)
			{
				if (std::optional<ScriptFieldValue> value = ReadScriptFieldValue(it.value()))
					script.Fields[it.key()] = std::move(*value);
				else
					JsonUtils::WarnUnusable(*fields, it.key(), "an object with a 'Type' of Bool, Int, Float, String, Vec2, Vec3, Vec4 or Entity, and a 'Value' of that type");
			}
		}

		template<typename... Component>
		void WriteOptionalComponents(ComponentGroup<Component...>, const Registry& registry, EntityHandle entity, Json& json)
		{
			([&]()
			{
				if (const Component* component = registry.try_get<Component>(entity))
					json[std::string(ComponentName<Component>)] = ToJson(*component);
			}(), ...);
		}

		// The transform of an entity and its optional components, as members of @p json.
		void WriteComponents(const Registry& registry, EntityHandle entity, Json& json)
		{
			json[std::string(ComponentName<TransformComponent>)] = ToJson(registry.get<TransformComponent>(entity));
			WriteOptionalComponents(OptionalComponents(), registry, entity, json);
		}

		// @p where says which entity of which file is being read: warnings start with it.
		template<typename... Component>
		void ReadOptionalComponents(ComponentGroup<Component...>, const Json& json, std::string_view where, Registry& registry, EntityHandle entity)
		{
			([&]()
			{
				if (const Json* member = JsonUtils::FindObject(json, ComponentName<Component>))
				{
					const JsonContext context(fmt::format("{0}, {1}", where, ComponentName<Component>));
					FromJson(*member, registry.get_or_emplace<Component>(entity));
				}
			}(), ...);
		}

		// Reads the transform and the optional components that @p json names into an entity.
		// Components that it lacks are added first, and members that are missing keep their
		// values: those of a new component are its defaults.
		void ReadComponents(const Json& json, std::string_view where, Registry& registry, EntityHandle entity)
		{
			if (const Json* transform = JsonUtils::FindObject(json, ComponentName<TransformComponent>))
			{
				const JsonContext context(fmt::format("{0}, {1}", where, ComponentName<TransformComponent>));
				FromJson(*transform, registry.get<TransformComponent>(entity));
			}

			ReadOptionalComponents(OptionalComponents(), json, where, registry, entity);
		}

		// Has a component in a file refer to the folder or file at @p to where it referred to
		// the one at @p from: it is read as files are, its references follow, and the members
		// that it is written with differently then take their new values. The others stay as
		// the file has them. Returns whether any changed.
		template<typename Component>
		bool FollowAssetsOfComponent(Json& json, std::string_view from, std::string_view to)
		{
			Component component;
			FromJson(json, component);
			const Json before = ToJson(component);
			if (!AssetReferences::Follow(component, from, to))
				return false;

			const Json after = ToJson(component);
			for (auto member = after.begin(); member != after.end(); ++member)
			{
				const auto old = before.find(member.key());
				if (old == before.end() || *old != member.value())
					json[member.key()] = member.value();
			}
			return true;
		}

		template<typename... Component>
		bool FollowAssetsOfEntity(ComponentGroup<Component...>, Json& entity, std::string_view from, std::string_view to)
		{
			bool changed = false;
			([&]()
			{
				if constexpr (RefersToAssets<Component>)
				{
					const auto member = entity.find(std::string(ComponentName<Component>));
					if (member != entity.end() && member->is_object() && FollowAssetsOfComponent<Component>(*member, from, to))
						changed = true;
				}
			}(), ...);
			return changed;
		}

		// FollowAssets for the text of a scene or prefab file, which @p kind says.
		std::optional<std::string> FollowAssetsInFile(std::string_view text, std::string_view kind, std::string_view from, std::string_view to, std::string_view name)
		{
			Json root;
			if (!JsonUtils::ParseFile(text, kind, name, c_FileVersion, root))
				return std::nullopt;

			// What cannot be used is said when the file is read.
			const JsonContext context(name, JsonContext::Problems::Collect);
			bool changed = false;
			const auto entities = root.find("Entities");
			if (entities != root.end() && entities->is_array())
			{
				for (Json& entity : *entities)
				{
					if (entity.is_object() && FollowAssetsOfEntity(OptionalComponents(), entity, from, to))
						changed = true;
				}
			}

			return changed ? JsonUtils::ToString(root) : std::string(text);
		}

		Json WriteEntity(const Registry& registry, EntityHandle entity)
		{
			Json json;
			json["ID"] = JsonUtils::FromUUID(registry.get<IDComponent>(entity).ID);
			json["Name"] = registry.get<TagComponent>(entity).Tag;

			const EntityHandle parent = registry.get<RelationshipComponent>(entity).Parent;
			if (parent != entt::null)
				json["Parent"] = JsonUtils::FromUUID(registry.get<IDComponent>(parent).ID);

			json["Active"] = registry.get<ActiveComponent>(entity).Active;
			WriteComponents(registry, entity, json);
			return json;
		}

		void ReadEntity(const Json& json, std::string_view where, Registry& registry, EntityHandle entity)
		{
			const JsonContext context(where);

			registry.get<ActiveComponent>(entity).Active = JsonUtils::GetBool(json, "Active", true);
			ReadComponents(json, where, registry, entity);
		}

		Json WriteEntities(const Registry& registry, const std::vector<EntityHandle>& entities)
		{
			Json list = Json::array();
			for (const EntityHandle entity : entities)
				list.push_back(WriteEntity(registry, entity));

			return list;
		}

		// Reads an identifier. Null when the member is missing, and also, after a warning,
		// when it is not an identifier: zero is none.
		UUID ReadIdentifier(const Json& json, std::string_view key)
		{
			const Json* member = JsonUtils::Find(json, key);
			if (!member)
				return UUID::Null();

			const UUID uuid = JsonUtils::ToUUID(*member);
			if (!uuid.IsValid())
				JsonUtils::WarnUnusable(json, key, "an identifier");

			return uuid;
		}

		// What a file says about one entity, and where the entity belongs in the hierarchy
		// the file describes.
		struct EntityRecord
		{
			const Json* Data = nullptr;
			std::string Name;
			// File and entity, for the warnings about what the file says.
			std::string Where;
			UUID ID = UUID::Null();
			UUID ParentID = UUID::Null();
			size_t Parent = c_NoRecord;
			// In the order of the file.
			std::vector<size_t> Children;
			bool Reached = false;
			// The record a search for a loop of parents last started from.
			size_t Search = c_NoRecord;
			EntityHandle Handle = entt::null;
		};

		// Goes through records and everything below them: every record before its children,
		// children in their order. Works without recursion, as hierarchies can be deeper
		// than the call stack.
		template<typename Visitor>
		void VisitRecords(std::vector<EntityRecord>& records, const std::vector<size_t>& roots, Visitor&& visit)
		{
			std::vector<size_t> pending(roots.rbegin(), roots.rend());
			while (!pending.empty())
			{
				const size_t index = pending.back();
				pending.pop_back();

				visit(records[index]);

				const std::vector<size_t>& children = records[index].Children;
				pending.insert(pending.end(), children.rbegin(), children.rend());
			}
		}

		// Lists the entities of a file and sees to it that each has an identifier of its own.
		std::vector<EntityRecord> ReadRecords(const Json& root, std::string_view name, std::unordered_map<UUID, size_t>& recordsByID)
		{
			std::vector<EntityRecord> records;

			const Json* list = JsonUtils::FindArray(root, "Entities");
			if (!list)
				return records;

			records.reserve(list->size());

			size_t entry = 0;
			for (const Json& data : *list)
			{
				entry++;
				if (!data.is_object())
				{
					ST_CORE_WARN("{0}: entry {1} of 'Entities' is not an object and is ignored", name, entry);
					continue;
				}

				EntityRecord& record = records.emplace_back();
				record.Data = &data;

				if (const Json* nameMember = JsonUtils::Find(data, "Name"); nameMember && nameMember->is_string())
				{
					record.Name = nameMember->get<std::string>();
				}
				else
				{
					// An entity without a usable name goes by its place in the list.
					const JsonContext context(fmt::format("{0}, entry {1} of 'Entities'", name, entry));
					record.Name = JsonUtils::GetString(data, "Name", "Entity");
				}

				record.Where = fmt::format("{0}, entity '{1}'", name, record.Name);

				const JsonContext context(record.Where);
				record.ID = ReadIdentifier(data, "ID");
				record.ParentID = ReadIdentifier(data, "Parent");

				if (record.ID.IsValid() && !recordsByID.emplace(record.ID, records.size() - 1).second)
				{
					ST_CORE_WARN("{0}: the identifier {1} belongs to more than one entity; '{2}' gets a new one", name, record.ID.ToString(), record.Name);
					record.ID = UUID::Null();
				}
			}

			// New identifiers only now that those of the file are known, to stay clear of them.
			for (size_t i = 0; i < records.size(); i++)
			{
				while (!records[i].ID.IsValid())
				{
					const UUID candidate;
					if (recordsByID.emplace(candidate, i).second)
						records[i].ID = candidate;
				}
			}

			return records;
		}

		// Arranges the records in the hierarchy their parents describe. Returns the roots in
		// the order of the file.
		std::vector<size_t> LinkRecords(std::vector<EntityRecord>& records, std::string_view name, const std::unordered_map<UUID, size_t>& recordsByID)
		{
			std::vector<size_t> roots;
			for (size_t i = 0; i < records.size(); i++)
			{
				EntityRecord& record = records[i];
				if (!record.ParentID.IsValid())
				{
					roots.push_back(i);
					continue;
				}

				const auto parent = recordsByID.find(record.ParentID);
				if (parent == recordsByID.end())
				{
					ST_CORE_WARN("{0}: '{1}' names the parent {2}, which no entity of the file has; it is left without a parent", name, record.Name, record.ParentID.ToString());
					roots.push_back(i);
					continue;
				}

				record.Parent = parent->second;
				records[record.Parent].Children.push_back(i);
			}

			const auto markReached = [&](const std::vector<size_t>& from)
			{
				VisitRecords(records, from, [](EntityRecord& record) { record.Reached = true; });
			};
			markReached(roots);

			// What cannot be reached from a root is part of a loop of parents or hangs below
			// one. Every loop is opened at the entity that comes first in the file.
			const size_t rootCount = roots.size();
			for (size_t i = 0; i < records.size(); i++)
			{
				if (records[i].Reached)
					continue;

				// Upwards until an entity comes round again: that one is part of the loop.
				size_t member = i;
				while (records[member].Search != i)
				{
					records[member].Search = i;
					member = records[member].Parent;
				}

				size_t first = member;
				for (size_t other = records[member].Parent; other != member; other = records[other].Parent)
					first = std::min(first, other);

				EntityRecord& record = records[first];
				ST_CORE_WARN("{0}: '{1}' is its own parent, directly or through others; it is left without a parent", name, record.Name);
				std::erase(records[record.Parent].Children, first);
				record.Parent = c_NoRecord;
				roots.push_back(first);
				markReached({ first });
			}

			if (roots.size() > rootCount)
				std::sort(roots.begin(), roots.end());

			return roots;
		}

		// Creates the entities of a file, each through @p createEntity, which is given the
		// identifier, the name and the parent. Returns the handles of the roots. With
		// @p singleRoot, as in a prefab, the first root takes the others as children.
		template<typename CreateEntity>
		std::vector<EntityHandle> ReadEntities(const Json& root, std::string_view name, bool singleRoot, Registry& registry, CreateEntity&& createEntity)
		{
			std::unordered_map<UUID, size_t> recordsByID;
			std::vector<EntityRecord> records = ReadRecords(root, name, recordsByID);
			std::vector<size_t> roots = LinkRecords(records, name, recordsByID);

			if (singleRoot && roots.size() > 1)
			{
				for (size_t i = 1; i < roots.size(); i++)
				{
					EntityRecord& record = records[roots[i]];
					ST_CORE_WARN("{0}: a prefab has one entity at its top; '{1}' becomes a child of '{2}'", name, record.Name, records[roots[0]].Name);
					record.Parent = roots[0];
					records[roots[0]].Children.push_back(roots[i]);
				}

				roots.resize(1);
			}

			VisitRecords(records, roots, [&](EntityRecord& record)
			{
				const EntityHandle parent = record.Parent != c_NoRecord ? records[record.Parent].Handle : EntityHandle(entt::null);
				record.Handle = createEntity(record.ID, record.Name, parent);
				ReadEntity(*record.Data, record.Where, registry, record.Handle);
			});

			std::vector<EntityHandle> rootHandles;
			rootHandles.reserve(roots.size());
			for (const size_t index : roots)
				rootHandles.push_back(records[index].Handle);

			return rootHandles;
		}

	}

	std::string SceneSerializer::Serialize(const Scene& scene)
	{
		Json lighting;
		lighting["AmbientColor"] = JsonUtils::FromVec3(scene.m_AmbientColor);

		Json root;
		root["Version"] = c_FileVersion;
		root["Lighting"] = std::move(lighting);
		root["Entities"] = WriteEntities(scene.m_Registry, scene.GetHierarchy());
		return JsonUtils::ToString(root);
	}

	Ref<Scene> SceneSerializer::Deserialize(std::string_view text, std::string_view name)
	{
		Json root;
		if (!JsonUtils::ParseFile(text, "scene", name, c_FileVersion, root))
			return nullptr;

		const JsonContext context(name);

		Ref<Scene> scene = CreateRef<Scene>();
		if (const Json* lighting = JsonUtils::FindObject(root, "Lighting"))
			scene->m_AmbientColor = JsonUtils::GetVec3(*lighting, "AmbientColor", scene->m_AmbientColor);

		ReadEntities(root, name, false, scene->m_Registry, [&](UUID uuid, std::string_view entityName, EntityHandle parent)
		{
			return scene->CreateHandle(uuid, entityName, parent);
		});

		return scene;
	}

	bool SceneSerializer::Save(const Scene& scene, const std::filesystem::path& file)
	{
		return FileSystem::WriteFileText(file, Serialize(scene));
	}

	Ref<Scene> SceneSerializer::Load(std::string_view path)
	{
		const Ref<AssetSource>& source = AssetManager::GetSource();
		if (!source)
		{
			ST_CORE_ERROR("Cannot load the scene '{0}': no project is open", path);
			return nullptr;
		}

		const std::optional<std::string> text = source->ReadText(path);
		if (!text)
			return nullptr;

		return Deserialize(*text, source->GetCanonicalPath(path));
	}

	Json SceneSerializer::SerializeComponents(Entity entity)
	{
		ST_CORE_VERIFY(entity.IsValid(), "SceneSerializer::SerializeComponents needs an entity that exists");
		Json json = Json::object();
		WriteComponents(entity.GetScene()->m_Registry, entity, json);
		return json;
	}

	std::vector<std::string> SceneSerializer::DeserializeComponents(Entity entity, const Json& components, std::string_view name)
	{
		ST_CORE_VERIFY(entity.IsValid(), "SceneSerializer::DeserializeComponents needs an entity that exists");
		const JsonContext context(name, JsonContext::Problems::Collect);
		ReadComponents(components, name, entity.GetScene()->m_Registry, entity);
		return context.GetProblems();
	}

	std::string SceneSerializer::SerializePrefab(const Scene& scene, EntityHandle root)
	{
		std::vector<EntityHandle> entities;
		Scene::AppendHierarchy(scene.m_Registry, root, entities);

		Json json;
		json["Version"] = c_FileVersion;
		json["Entities"] = WriteEntities(scene.m_Registry, entities);
		return JsonUtils::ToString(json);
	}

	EntityHandle SceneSerializer::DeserializePrefab(Scene& scene, std::string_view text, std::string_view name)
	{
		ST_CORE_ASSERT(scene.m_EntityMap.empty(), "A prefab is read into a scene of its own");

		Json root;
		if (!JsonUtils::ParseFile(text, "prefab", name, c_FileVersion, root))
			return entt::null;

		const JsonContext context(name);

		const std::vector<EntityHandle> roots = ReadEntities(root, name, true, scene.m_Registry, [&](UUID uuid, std::string_view entityName, EntityHandle parent)
		{
			return scene.CreateHandle(uuid, entityName, parent);
		});

		if (roots.empty())
		{
			ST_CORE_ERROR("The prefab file '{0}' does not hold an entity", name);
			return entt::null;
		}

		return roots[0];
	}

	std::optional<std::string> SceneSerializer::FollowAssets(std::string_view text, std::string_view from, std::string_view to, std::string_view name)
	{
		return FollowAssetsInFile(text, "scene", from, to, name);
	}

	std::optional<std::string> SceneSerializer::FollowAssetsInPrefab(std::string_view text, std::string_view from, std::string_view to, std::string_view name)
	{
		return FollowAssetsInFile(text, "prefab", from, to, name);
	}

}
