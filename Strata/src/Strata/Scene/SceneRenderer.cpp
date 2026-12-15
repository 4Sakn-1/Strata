#include "stpch.h"
#include "Strata/Scene/SceneRenderer.h"

#include "Strata/Math/Math.h"
#include "Strata/Renderer/Renderer2D.h"
#include "Strata/Scene/Components.h"
#include "Strata/Scene/Entity.h"

#include <glm/gtc/matrix_transform.hpp>

#include <limits>

namespace Strata {

	namespace {

		bool CanDrawInto(const Ref<Framebuffer>& target)
		{
			if (target && target->GetHandle())
				return true;

			ST_CORE_ERROR("A scene cannot be drawn without a framebuffer to draw it into");
			return false;
		}

		// A light as the renderer wants it, for a light component at a place in the world.
		Light ToLight(const Light2DComponent& component, const glm::mat4& transform)
		{
			// Lights point where the X axis of their entity points. An entity scaled to
			// nothing has no such direction; its lights point along the X axis of the world.
			const glm::vec2 xAxis(transform[0]);
			const float length = glm::length(xAxis);
			const glm::vec2 forward = length > 0.0f ? xAxis / length : glm::vec2(1.0f, 0.0f);

			Light light;
			light.Type = component.Type;
			light.Position = { transform[3].x, transform[3].y, component.Height };
			light.Color = component.Color;
			light.Intensity = component.Intensity;
			light.Radius = component.Radius;
			light.Falloff = component.Falloff;
			light.InnerAngle = component.InnerAngle;
			light.OuterAngle = component.OuterAngle;

			// A directional light comes down on the sprites at its elevation.
			if (component.Type == LightType::Directional)
				light.Direction = { forward * std::cos(component.Elevation), -std::sin(component.Elevation) };
			else
				light.Direction = { forward, 0.0f };

			return light;
		}

	}

	bool SceneRenderer::Render(Scene& scene, const Ref<Framebuffer>& target)
	{
		if (!CanDrawInto(target))
			return false;

		const Entity cameraEntity = scene.GetPrimaryCameraEntity();
		if (!cameraEntity)
			return false;

		CameraComponent& camera = cameraEntity.GetComponent<CameraComponent>();
		camera.Camera.SetViewportSize(target->GetWidth(), target->GetHeight());

		// The camera looks down the Z axis. Renderer2D leaves depth to the order it draws in
		// and clips nothing for it, so what is too near or too far is left out here.
		const glm::mat4 cameraTransform = cameraEntity.GetWorldTransform();
		const float cameraZ = cameraTransform[3].z;

		target->Clear(camera.BackgroundColor);
		DrawScene(scene, target, camera.Camera.GetProjection() * GetViewMatrix(cameraTransform), cameraZ - camera.Camera.GetFarClip(), cameraZ - camera.Camera.GetNearClip());
		return true;
	}

	bool SceneRenderer::Render(const Scene& scene, const Ref<Framebuffer>& target, const glm::mat4& viewProjection)
	{
		if (!CanDrawInto(target))
			return false;

		constexpr float c_Infinity = std::numeric_limits<float>::infinity();
		DrawScene(scene, target, viewProjection, -c_Infinity, c_Infinity);
		return true;
	}

	glm::mat4 SceneRenderer::GetViewMatrix(const glm::mat4& cameraTransform)
	{
		glm::vec3 translation = { 0.0f, 0.0f, 0.0f };
		float rotation = 0.0f;
		glm::vec2 scale = { 1.0f, 1.0f };
		Math::DecomposeTransform(cameraTransform, translation, rotation, scale);

		return glm::rotate(glm::mat4(1.0f), -rotation, { 0.0f, 0.0f, 1.0f }) * glm::translate(glm::mat4(1.0f), -translation);
	}

	void SceneRenderer::DrawScene(const Scene& scene, const Ref<Framebuffer>& target, const glm::mat4& viewProjection, float minZ, float maxZ)
	{
		ST_PROFILE_FUNCTION();

		struct Visit
		{
			EntityHandle Handle = entt::null;
			glm::mat4 ParentTransform = glm::mat4(1.0f);
		};

		struct DrawItem
		{
			EntityHandle Handle = entt::null;
			glm::mat4 Transform = glm::mat4(1.0f);
		};

		const Registry& registry = scene.m_Registry;

		SceneLighting lighting;
		lighting.AmbientColor = scene.m_AmbientColor;

		// One pass through the hierarchy finds the lights, which the renderer wants before
		// anything is drawn, and what there is to draw, in the order it is to be drawn in.
		// Without recursion: hierarchies can be deeper than the call stack.
		std::vector<DrawItem> items;
		std::vector<Visit> pending;
		for (const EntityHandle root : scene.m_Roots)
		{
			pending.push_back({ root, glm::mat4(1.0f) });
			while (!pending.empty())
			{
				const Visit visit = pending.back();
				pending.pop_back();

				// Nothing below an entity that is not active is active.
				if (!registry.get<ActiveComponent>(visit.Handle).Active)
					continue;

				const glm::mat4 transform = visit.ParentTransform * registry.get<TransformComponent>(visit.Handle).GetTransform();

				if (const Light2DComponent* light = registry.try_get<Light2DComponent>(visit.Handle); light && light->Enabled)
					lighting.Lights.push_back(ToLight(*light, transform));

				// Transforms turn only about the Z axis: all an entity draws is at its Z.
				const float z = transform[3].z;
				if (registry.any_of<SpriteRendererComponent, CircleRendererComponent, TextComponent>(visit.Handle) && z >= minZ && z <= maxZ)
					items.push_back({ visit.Handle, transform });

				const std::vector<EntityHandle>& children = registry.get<RelationshipComponent>(visit.Handle).Children;
				for (auto child = children.rbegin(); child != children.rend(); ++child)
					pending.push_back({ *child, transform });
			}
		}

		Renderer2D::BeginScene(target, viewProjection, lighting);

		for (const DrawItem& item : items)
		{
			if (const SpriteRendererComponent* sprite = registry.try_get<SpriteRendererComponent>(item.Handle); sprite && sprite->Visible)
			{
				SpriteParams params;
				params.Texture = sprite->Texture.Get();
				params.NormalMap = sprite->NormalMap.Get();
				params.Color = sprite->Color;
				params.UVMin = sprite->UVMin;
				params.UVMax = sprite->UVMax;
				params.Tiling = sprite->Tiling;
				params.FlipX = sprite->FlipX;
				params.FlipY = sprite->FlipY;
				params.Lit = sprite->Lit;

				const glm::vec2 size = sprite->GetSize();
				Renderer2D::SetSorting(sprite->SortingLayer, sprite->OrderInLayer);
				Renderer2D::DrawSprite(glm::scale(item.Transform, { size.x, size.y, 1.0f }), params);
			}

			if (const CircleRendererComponent* circle = registry.try_get<CircleRendererComponent>(item.Handle); circle && circle->Visible)
			{
				Renderer2D::SetSorting(circle->SortingLayer, circle->OrderInLayer);
				Renderer2D::DrawCircle(item.Transform, circle->Color, circle->Thickness, circle->Fade, circle->Lit);
			}

			if (const TextComponent* text = registry.try_get<TextComponent>(item.Handle); text && text->Visible)
			{
				Ref<Font> font = text->FontAsset.Get();
				if (!font)
					font = Font::GetDefault();

				TextParams params;
				params.Color = text->Color;
				params.Kerning = text->Kerning;
				params.LineSpacing = text->LineSpacing;
				params.Alignment = text->Alignment;
				params.VerticalAlignment = text->VerticalAlignment;

				Renderer2D::SetSorting(text->SortingLayer, text->OrderInLayer);
				Renderer2D::DrawString(text->TextString, font, item.Transform, params);
			}
		}

		Renderer2D::EndScene();
	}

}
