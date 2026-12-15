#include "Editor/PropertiesPanel.h"

#include "Editor/AssetFiles.h"
#include "Editor/ComponentTitles.h"
#include "Editor/EditorScene.h"
#include "Editor/EntitySnapshot.h"
#include "Editor/UI.h"

#include <Strata/Asset/AssetPath.h>
#include <Strata/Audio/Sound.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Entity.h>
#include <Strata/Scene/Scene.h>

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <functional>
#include <span>
#include <string_view>
#include <type_traits>

namespace Strata {

	namespace {

		// Limits of what the fields take, where the components name none.
		constexpr float c_MaxDistance = 1.0e6f;

		template<typename T>
		bool PropertyAssetRef(const char* label, AssetRef<T>& reference, std::span<const std::string_view> extensions)
		{
			std::string path = reference.GetPath();
			if (!UI::PropertyAsset(label, path, extensions))
				return false;

			reference.SetPath(path);
			return true;
		}

		bool DrawFields(TransformComponent& transform)
		{
			bool changed = UI::Property("Translation", transform.Translation);
			changed |= UI::PropertyAngle("Rotation", transform.Rotation);
			changed |= UI::Property("Scale", transform.Scale);
			return changed;
		}

		bool DrawFields(SpriteRendererComponent& sprite)
		{
			bool changed = UI::PropertyColor("Color", sprite.Color);
			changed |= PropertyAssetRef("Texture", sprite.Texture, AssetFiles::TextureExtensions);
			changed |= PropertyAssetRef("Normal Map", sprite.NormalMap, AssetFiles::TextureExtensions);
			changed |= UI::Property("UV Min", sprite.UVMin, 0.01f);
			changed |= UI::Property("UV Max", sprite.UVMax, 0.01f);
			changed |= UI::Property("Tiling", sprite.Tiling);
			changed |= UI::Property("Pixels per Unit", sprite.PixelsPerUnit, 0.5f, 0.0f, c_MaxDistance);
			changed |= UI::Property("Flip X", sprite.FlipX);
			changed |= UI::Property("Flip Y", sprite.FlipY);
			changed |= UI::Property("Lit", sprite.Lit);
			changed |= UI::Property("Visible", sprite.Visible);
			changed |= UI::Property("Sorting Layer", sprite.SortingLayer);
			changed |= UI::Property("Order in Layer", sprite.OrderInLayer);
			return changed;
		}

		bool DrawFields(CircleRendererComponent& circle)
		{
			bool changed = UI::PropertyColor("Color", circle.Color);
			changed |= UI::Property("Thickness", circle.Thickness, 0.01f, 0.0f, 1.0f);
			changed |= UI::Property("Fade", circle.Fade, 0.001f, 0.0f, 1.0f);
			changed |= UI::Property("Lit", circle.Lit);
			changed |= UI::Property("Visible", circle.Visible);
			changed |= UI::Property("Sorting Layer", circle.SortingLayer);
			changed |= UI::Property("Order in Layer", circle.OrderInLayer);
			return changed;
		}

		bool DrawFields(TextComponent& text)
		{
			bool changed = UI::PropertyMultiline("Text", text.TextString);
			changed |= PropertyAssetRef("Font", text.FontAsset, AssetFiles::FontExtensions);
			changed |= UI::PropertyColor("Color", text.Color);
			changed |= UI::Property("Kerning", text.Kerning, 0.005f);
			changed |= UI::Property("Line Spacing", text.LineSpacing, 0.01f);
			changed |= UI::PropertyEnum("Alignment", text.Alignment, TextAlignmentNames);
			changed |= UI::PropertyEnum("Vertical Alignment", text.VerticalAlignment, TextVerticalAlignmentNames);
			changed |= UI::Property("Visible", text.Visible);
			changed |= UI::Property("Sorting Layer", text.SortingLayer);
			changed |= UI::Property("Order in Layer", text.OrderInLayer);
			return changed;
		}

		bool DrawFields(CameraComponent& component)
		{
			SceneCamera& camera = component.Camera;
			bool changed = UI::Property("Primary", component.Primary);

			float size = camera.GetOrthographicSize();
			if (UI::Property("Size", size, 0.05f, 0.001f, c_MaxDistance))
			{
				camera.SetOrthographicSize(size);
				changed = true;
			}

			// The near clip distance has to stay the smaller.
			float nearClip = camera.GetNearClip();
			float farClip = camera.GetFarClip();
			bool clipChanged = UI::Property("Near Clip", nearClip, 0.1f);
			clipChanged |= UI::Property("Far Clip", farClip, 0.1f);
			if (clipChanged && nearClip < farClip)
			{
				camera.SetClip(nearClip, farClip);
				changed = true;
			}

			changed |= UI::PropertyColor("Background", component.BackgroundColor);
			return changed;
		}

		bool DrawFields(Light2DComponent& light)
		{
			bool changed = UI::PropertyEnum("Type", light.Type, LightTypeNames);
			changed |= UI::PropertyColor("Color", light.Color);
			changed |= UI::Property("Intensity", light.Intensity, 0.01f, 0.0f, c_MaxDistance);
			if (light.Type == LightType::Directional)
			{
				changed |= UI::PropertyAngle("Elevation", light.Elevation, 0.0f, 90.0f);
			}
			else
			{
				changed |= UI::Property("Radius", light.Radius, 0.05f, 0.0f, c_MaxDistance);
				changed |= UI::Property("Falloff", light.Falloff, 0.01f, 0.0f, 100.0f);
				changed |= UI::Property("Height", light.Height, 0.05f, 0.0f, c_MaxDistance);
				if (light.Type == LightType::Spot)
				{
					changed |= UI::PropertyAngle("Inner Angle", light.InnerAngle, 0.0f, 180.0f);
					changed |= UI::PropertyAngle("Outer Angle", light.OuterAngle, 0.0f, 180.0f);
				}
			}
			changed |= UI::Property("Enabled", light.Enabled);
			return changed;
		}

		bool DrawFields(Rigidbody2DComponent& body)
		{
			bool changed = UI::PropertyEnum("Type", body.Type, RigidbodyTypeNames);
			changed |= UI::Property("Linear Velocity", body.LinearVelocity);
			changed |= UI::PropertyAngle("Angular Velocity", body.AngularVelocity);
			changed |= UI::Property("Gravity Scale", body.GravityScale, 0.01f);
			changed |= UI::Property("Linear Damping", body.LinearDamping, 0.01f, 0.0f, c_MaxDistance);
			changed |= UI::Property("Angular Damping", body.AngularDamping, 0.01f, 0.0f, c_MaxDistance);
			changed |= UI::Property("Fixed Rotation", body.FixedRotation);
			changed |= UI::Property("Bullet", body.Bullet);
			changed |= UI::Property("Allow Sleep", body.AllowSleep);
			return changed;
		}

		// What the kinds of collider have in common, after what they do not.
		template<typename T>
		bool DrawColliderFields(T& collider)
		{
			bool changed = UI::Property("Density", collider.Density, 0.01f, 0.0f, c_MaxDistance);
			changed |= UI::Property("Friction", collider.Friction, 0.01f, 0.0f, c_MaxDistance);
			changed |= UI::Property("Restitution", collider.Restitution, 0.01f, 0.0f, c_MaxDistance);
			changed |= UI::Property("Is Trigger", collider.IsTrigger);
			changed |= UI::PropertyLayers("Collision Layers", collider.CollisionLayers);
			changed |= UI::PropertyLayers("Collision Mask", collider.CollisionMask);
			return changed;
		}

		bool DrawFields(BoxCollider2DComponent& box)
		{
			bool changed = UI::Property("Offset", box.Offset);
			changed |= UI::Property("Size", box.Size);
			changed |= DrawColliderFields(box);
			return changed;
		}

		bool DrawFields(CircleCollider2DComponent& circle)
		{
			bool changed = UI::Property("Offset", circle.Offset);
			changed |= UI::Property("Radius", circle.Radius, 0.01f, 0.0f, c_MaxDistance);
			changed |= DrawColliderFields(circle);
			return changed;
		}

		bool DrawFields(CapsuleCollider2DComponent& capsule)
		{
			bool changed = UI::Property("Offset", capsule.Offset);
			changed |= UI::Property("Size", capsule.Size);
			changed |= DrawColliderFields(capsule);
			return changed;
		}

		bool DrawFields(AudioSourceComponent& source)
		{
			bool changed = PropertyAssetRef("Clip", source.Clip, AssetFiles::AudioExtensions);
			changed |= UI::Property("Volume", source.Volume, 0.01f, 0.0f, Sound::MaxVolume);
			changed |= UI::Property("Pitch", source.Pitch, 0.01f, Sound::MinPitch, Sound::MaxPitch);
			changed |= UI::Property("Loop", source.Loop);
			changed |= UI::Property("Play on Start", source.PlayOnStart);
			changed |= UI::Property("Spatial", source.Spatial);
			if (source.Spatial)
			{
				changed |= UI::Property("Min Distance", source.MinDistance, 0.05f, 0.0f, c_MaxDistance);
				changed |= UI::Property("Max Distance", source.MaxDistance, 0.05f, 0.0f, c_MaxDistance);
			}
			return changed;
		}

		bool DrawFields(AudioListenerComponent& listener)
		{
			return UI::Property("Pan Distance", listener.PanDistance, 0.05f, 0.0f, c_MaxDistance);
		}

		// Starts the section of a component: a header that opens and closes it, with a menu
		// that removes the component when @p removable. Returns whether the section is open;
		// it ends with EndSection either way.
		bool BeginSection(const char* title, bool removable, bool& remove)
		{
			ImGui::PushID(title);
			const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
			const bool open = ImGui::CollapsingHeader(title, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
			if (!removable)
				return open;

			ImGui::OpenPopupOnItemClick("##Component", ImGuiPopupFlags_MouseButtonRight);
			const float buttonWidth = ImGui::GetFrameHeight();
			ImGui::SameLine(right - buttonWidth);
			if (ImGui::Button("...", ImVec2(buttonWidth, 0.0f)))
				ImGui::OpenPopup("##Component");

			if (ImGui::BeginPopup("##Component"))
			{
				if (ImGui::MenuItem("Remove Component"))
					remove = true;
				ImGui::EndPopup();
			}
			return open;
		}

		void EndSection()
		{
			ImGui::PopID();
		}

	}

	void PropertiesPanel::OnImGuiRender(EditorScene& scene, bool& open)
	{
		if (open)
		{
			if (ImGui::Begin(Title, &open))
			{
				if (const Entity entity = scene.GetSelectedEntity())
					DrawEntity(scene, entity);
				else
					DrawSceneSettings(scene);
			}
			ImGui::End();
		}

		FinishEditing(scene);
	}

	void PropertiesPanel::DrawReadOnly(Entity entity)
	{
		ImGui::BeginDisabled();
		if (UI::BeginProperties())
		{
			std::string name = entity.GetName();
			UI::PropertyOnEnd("Name", name);
			bool active = entity.IsActive();
			UI::Property("Active", active);
			UI::EndProperties();
		}
		ImGui::TextDisabled("ID %llu", (unsigned long long)(uint64_t)entity.GetUUID());

		const auto drawSection = [&]<typename T>(bool removable)
		{
			const T* component = entity.TryGetComponent<T>();
			if (!component)
				return;

			bool remove = false;
			if (BeginSection(ComponentTitle<T>, removable, remove) && UI::BeginProperties())
			{
				T copy = *component;
				if constexpr (std::is_same_v<T, ScriptComponent>)
				{
					UI::PropertyAsset("File", copy.File, AssetFiles::ScriptExtensions);
					UI::PropertyOnEnd("Class", copy.ClassName);
				}
				else
					DrawFields(copy);
				UI::EndProperties();
			}
			EndSection();
		};
		drawSection.template operator()<TransformComponent>(false);
		[&]<typename... C>(ComponentGroup<C...>)
		{
			(drawSection.template operator()<C>(false), ...);
		}(OptionalComponents());
		ImGui::EndDisabled();
	}

	void PropertiesPanel::DrawEntity(EditorScene& scene, Entity entity)
	{
		// The state before the user changes anything in this frame: the state before the
		// change, if one starts now.
		const EntitySnapshot before = EntitySnapshot::Capture(entity);
		// What the user asks for that is a step of its own, done once the fields are drawn.
		std::function<void()> operation;
		const char* changedTitle = nullptr;

		if (UI::BeginProperties())
		{
			std::string name = entity.GetName();
			if (UI::PropertyOnEnd("Name", name))
			{
				operation = [&scene, entity, name]
				{
					scene.RenameEntity(entity, name);
				};
			}

			bool active = entity.IsActive();
			if (UI::Property("Active", active))
			{
				operation = [&scene, entity, active]
				{
					scene.SetEntityActive(entity, active);
				};
			}
			UI::EndProperties();
		}
		ImGui::TextDisabled("ID %llu", (unsigned long long)(uint64_t)entity.GetUUID());

		bool remove = false;
		if (BeginSection(ComponentTitle<TransformComponent>, false, remove) && UI::BeginProperties())
		{
			if (DrawFields(entity.GetComponent<TransformComponent>()))
				changedTitle = ComponentTitle<TransformComponent>;
			UI::EndProperties();
		}
		EndSection();

		const auto drawSection = [&]<typename T>()
		{
			T* component = entity.TryGetComponent<T>();
			if (!component)
				return;

			bool removeComponent = false;
			if (BeginSection(ComponentTitle<T>, true, removeComponent) && !removeComponent)
			{
				bool changed = false;
				if constexpr (std::is_same_v<T, ScriptComponent>)
				{
					if (UI::BeginProperties())
					{
						changed = UI::PropertyAsset("File", component->File, AssetFiles::ScriptExtensions);
						changed |= UI::PropertyOnEnd("Class", component->ClassName);
						UI::EndProperties();
					}
					changed |= DrawScriptFields(scene, entity);
				}
				else if (UI::BeginProperties())
				{
					changed = DrawFields(*component);
					UI::EndProperties();
				}

				if (changed)
					changedTitle = ComponentTitle<T>;
			}
			EndSection();

			if (removeComponent)
			{
				operation = [&scene, entity]
				{
					scene.RemoveComponent<T>(entity);
				};
			}
		};
		[&]<typename... C>(ComponentGroup<C...>)
		{
			(drawSection.template operator()<C>(), ...);
		}(OptionalComponents());

		ImGui::Spacing();
		if (ImGui::Button("Add Component", ImVec2(-FLT_MIN, 0.0f)))
			ImGui::OpenPopup("##AddComponent");
		if (ImGui::BeginPopup("##AddComponent"))
		{
			[&]<typename... C>(ComponentGroup<C...>)
			{
				([&]
				{
					if (entity.HasComponent<C>() || !ImGui::MenuItem(ComponentTitle<C>))
						return;

					operation = [&scene, entity]
					{
						scene.AddComponent<C>(entity);
					};
				}(), ...);
			}(OptionalComponents());
			ImGui::EndPopup();
		}

		if (changedTitle)
		{
			if (!scene.IsChanging())
			{
				scene.BeginChange(std::string("Change ") + changedTitle);
				m_Editing = true;
			}
			scene.Record(before);
		}

		if (operation)
			operation();
	}

	bool PropertiesPanel::DrawScriptFields(EditorScene& scene, Entity entity)
	{
		ScriptComponent& script = entity.GetComponent<ScriptComponent>();
		if (!ScriptEngine::IsInitialized())
		{
			ImGui::TextDisabled("Scripting is off.");
			return false;
		}
		if (script.File.empty() || script.ClassName.empty())
			return false;

		const std::optional<std::vector<ScriptField>>& fields = GetScriptFields(script.File, script.ClassName);
		if (!fields)
		{
			ImGui::TextWrapped("The class cannot be read; the log says why.");
			if (ImGui::Button("Read Again"))
				m_ScriptFields.erase({ AssetPath::ToKey(script.File), script.ClassName });
			return false;
		}

		bool changed = false;
		if (!fields->empty() && UI::BeginProperties())
		{
			for (const ScriptField& field : *fields)
			{
				// The value of the component, or the class's when it has none of the kind of
				// the field. A whole number does for a Float field.
				ScriptFieldValue value = field.Default;
				bool given = false;
				if (const auto found = script.Fields.find(field.Name); found != script.Fields.end())
				{
					if (GetScriptFieldType(found->second) == field.Type)
					{
						value = found->second;
						given = true;
					}
					else if (field.Type == ScriptFieldType::Float && GetScriptFieldType(found->second) == ScriptFieldType::Int)
					{
						value = (double)std::get<int64_t>(found->second);
						given = true;
					}
				}

				ImGui::PushID(field.Name.c_str());
				const char* label = field.Name.c_str();
				bool fieldChanged = false;
				switch (field.Type)
				{
					case ScriptFieldType::Bool:   fieldChanged = UI::Property(label, std::get<bool>(value)); break;
					case ScriptFieldType::Int:    fieldChanged = UI::Property(label, std::get<int64_t>(value)); break;
					case ScriptFieldType::Float:  fieldChanged = UI::Property(label, std::get<double>(value)); break;
					case ScriptFieldType::String: fieldChanged = UI::Property(label, std::get<std::string>(value)); break;
					case ScriptFieldType::Vec2:   fieldChanged = UI::Property(label, std::get<glm::vec2>(value)); break;
					case ScriptFieldType::Vec3:   fieldChanged = UI::Property(label, std::get<glm::vec3>(value)); break;
					case ScriptFieldType::Vec4:   fieldChanged = UI::Property(label, std::get<glm::vec4>(value)); break;
					case ScriptFieldType::Entity: fieldChanged = UI::PropertyEntity(label, std::get<UUID>(value), *scene.GetScene()); break;
				}

				if (fieldChanged)
				{
					script.Fields[field.Name] = value;
					changed = true;
				}

				// The value of the class comes back when the component's goes.
				if (given && ImGui::BeginPopupContextItem("##Field"))
				{
					if (ImGui::MenuItem("Use the Value of the Class"))
					{
						script.Fields.erase(field.Name);
						changed = true;
					}
					ImGui::EndPopup();
				}
				ImGui::PopID();
			}
			UI::EndProperties();
		}

		// Values for fields that the class does not have are not used; they can go.
		size_t unused = 0;
		for (const auto& [name, value] : script.Fields)
		{
			const bool used = std::any_of(fields->begin(), fields->end(), [&](const ScriptField& field)
			{
				return field.Name == name;
			});
			if (!used)
				unused++;
		}
		if (unused > 0)
		{
			if (unused == 1)
				ImGui::TextWrapped("A value is for a field that the class does not have.");
			else
				ImGui::TextWrapped("%zu values are for fields that the class does not have.", unused);
			if (ImGui::Button("Remove Unused Values"))
			{
				std::erase_if(script.Fields, [&](const auto& entry)
				{
					return std::none_of(fields->begin(), fields->end(), [&](const ScriptField& field)
					{
						return field.Name == entry.first;
					});
				});
				changed = true;
			}
		}

		return changed;
	}

	void PropertiesPanel::DrawSceneSettings(EditorScene& scene)
	{
		ImGui::TextDisabled("No entity is selected.");
		if (!ImGui::CollapsingHeader("Scene", ImGuiTreeNodeFlags_DefaultOpen) || !UI::BeginProperties())
			return;

		glm::vec3 color = scene.GetScene()->GetAmbientColor();
		if (UI::PropertyColor("Ambient Color", color))
		{
			if (!scene.IsChanging())
			{
				scene.BeginChange("Change Ambient Color");
				m_Editing = true;
			}
			scene.RecordAmbientColor();
			scene.GetScene()->SetAmbientColor(color);
		}
		UI::EndProperties();
	}

	void PropertiesPanel::FinishEditing(EditorScene& scene)
	{
		if (!m_Editing)
			return;

		// An operation of the scene ends the change itself.
		if (!scene.IsChanging())
		{
			m_Editing = false;
			return;
		}

		if (ImGui::IsAnyItemActive())
			return;

		scene.EndChange();
		m_Editing = false;
	}

	const std::optional<std::vector<ScriptField>>& PropertiesPanel::GetScriptFields(const std::string& file, const std::string& className)
	{
		const auto key = std::make_pair(AssetPath::ToKey(file), className);
		if (const auto found = m_ScriptFields.find(key); found != m_ScriptFields.end())
			return found->second;

		return m_ScriptFields.emplace(key, ScriptEngine::GetFields(file, className)).first->second;
	}

}
