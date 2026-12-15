#include "Editor/ScenePicking.h"

#include <Strata/Renderer/Font.h>
#include <Strata/Scene/Components.h>
#include <Strata/Scene/Scene.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <tuple>
#include <vector>

namespace Strata {

	namespace {

		// Where a drawing ends up among the others: higher is drawn later, on top. This is
		// the order SceneRenderer documents: sorting layer, order in layer, Z, and then the
		// order in which the drawings are made.
		struct DrawOrder
		{
			int32_t SortingLayer = 0;
			int32_t OrderInLayer = 0;
			float Z = 0.0f;
			uint64_t Sequence = 0;

			bool operator<(const DrawOrder& other) const
			{
				return std::tie(SortingLayer, OrderInLayer, Z, Sequence) < std::tie(other.SortingLayer, other.OrderInLayer, other.Z, other.Sequence);
			}
		};

		std::optional<EntityBounds> GetTextBounds(const TextComponent& text)
		{
			Ref<Font> font = text.FontAsset.Get();
			if (!font)
				font = Font::GetDefault();
			if (!font || text.TextString.empty())
				return std::nullopt;

			TextLayoutParams params;
			params.Kerning = text.Kerning;
			params.LineSpacing = text.LineSpacing;
			params.Alignment = text.Alignment;
			params.VerticalAlignment = text.VerticalAlignment;
			const glm::vec2 size = font->MeasureString(text.TextString, params);

			// Lines start at the origin, are centered on it or end there, and the block of
			// lines hangs from it, is centered on it or stands on it.
			float left = 0.0f;
			if (text.Alignment == TextAlignment::Center)
				left = -size.x * 0.5f;
			else if (text.Alignment == TextAlignment::Right)
				left = -size.x;

			const float top = TextLayout::GetTop(text.VerticalAlignment, size.y);
			return EntityBounds{ { left, top - size.y }, { left + size.x, top } };
		}

		void Include(std::optional<EntityBounds>& bounds, const EntityBounds& other)
		{
			if (!bounds)
			{
				bounds = other;
				return;
			}

			bounds->Min = glm::min(bounds->Min, other.Min);
			bounds->Max = glm::max(bounds->Max, other.Max);
		}

		// The point of the world in the space of an entity with this world transform. None
		// for a transform that squashes everything onto a line or a point.
		std::optional<glm::vec2> ToLocal(const glm::mat4& transform, const glm::vec2& point)
		{
			const glm::vec2 xAxis(transform[0]);
			const glm::vec2 yAxis(transform[1]);
			const float determinant = xAxis.x * yAxis.y - yAxis.x * xAxis.y;
			if (!std::isnormal(determinant))
				return std::nullopt;

			const glm::vec2 offset = point - glm::vec2(transform[3]);
			return glm::vec2(offset.x * yAxis.y - offset.y * yAxis.x, xAxis.x * offset.y - xAxis.y * offset.x) / determinant;
		}

		bool Contains(const EntityBounds& bounds, const glm::vec2& point)
		{
			return point.x >= bounds.Min.x && point.x <= bounds.Max.x && point.y >= bounds.Min.y && point.y <= bounds.Max.y;
		}

	}

	std::optional<EntityBounds> GetDrawBounds(Entity entity)
	{
		std::optional<EntityBounds> bounds;

		if (const SpriteRendererComponent* sprite = entity.TryGetComponent<SpriteRendererComponent>())
		{
			const glm::vec2 half = sprite->GetSize() * 0.5f;
			Include(bounds, { -half, half });
		}

		if (entity.HasComponent<CircleRendererComponent>())
			Include(bounds, { { -0.5f, -0.5f }, { 0.5f, 0.5f } });

		if (const TextComponent* text = entity.TryGetComponent<TextComponent>())
		{
			if (const std::optional<EntityBounds> textBounds = GetTextBounds(*text))
				Include(bounds, *textBounds);
		}

		return bounds;
	}

	Entity PickEntity(Scene& scene, const glm::vec2& point)
	{
		struct Visit
		{
			Entity Handle;
			glm::mat4 ParentTransform = glm::mat4(1.0f);
		};

		Entity picked;
		std::optional<DrawOrder> top;
		uint64_t sequence = 0;
		const auto consider = [&](Entity entity, int32_t sortingLayer, int32_t orderInLayer, float z)
		{
			const DrawOrder order{ sortingLayer, orderInLayer, z, sequence };
			if (!top || *top < order)
			{
				top = order;
				picked = entity;
			}
		};

		const std::vector<Entity> roots = scene.GetRootEntities();
		std::vector<Visit> pending;
		for (auto root = roots.rbegin(); root != roots.rend(); ++root)
			pending.push_back({ *root });

		while (!pending.empty())
		{
			const Visit visit = pending.back();
			pending.pop_back();

			// Nothing below an entity that is not active is drawn.
			const Entity entity = visit.Handle;
			if (!entity.IsActive())
				continue;

			const glm::mat4 transform = visit.ParentTransform * entity.GetComponent<TransformComponent>().GetTransform();
			const float z = transform[3].z;

			if (const std::optional<glm::vec2> local = ToLocal(transform, point))
			{
				if (const SpriteRendererComponent* sprite = entity.TryGetComponent<SpriteRendererComponent>(); sprite && sprite->Visible)
				{
					const glm::vec2 half = sprite->GetSize() * 0.5f;
					if (Contains({ -half, half }, *local))
						consider(entity, sprite->SortingLayer, sprite->OrderInLayer, z);
				}
				sequence++;

				if (const CircleRendererComponent* circle = entity.TryGetComponent<CircleRendererComponent>(); circle && circle->Visible && circle->Thickness > 0.0f)
				{
					const float distance = glm::length(*local);
					const float inner = 0.5f * (1.0f - std::min(circle->Thickness, 1.0f));
					if (distance <= 0.5f && distance >= inner)
						consider(entity, circle->SortingLayer, circle->OrderInLayer, z);
				}
				sequence++;

				if (const TextComponent* text = entity.TryGetComponent<TextComponent>(); text && text->Visible)
				{
					if (const std::optional<EntityBounds> bounds = GetTextBounds(*text); bounds && Contains(*bounds, *local))
						consider(entity, text->SortingLayer, text->OrderInLayer, z);
				}
				sequence++;
			}

			const std::vector<Entity> children = entity.GetChildren();
			for (auto child = children.rbegin(); child != children.rend(); ++child)
				pending.push_back({ *child, transform });
		}

		return picked;
	}

}
