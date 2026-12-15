#pragma once

#include "Strata/Core/Base.h"

#include "Strata/Renderer/Camera.h"
#include "Strata/Renderer/Font.h"
#include "Strata/Renderer/Framebuffer.h"
#include "Strata/Renderer/Texture.h"

#include <glm/glm.hpp>

#include <string_view>
#include <utility>
#include <vector>

namespace Strata {

	/// The kinds of Light.
	enum class LightType
	{
		Point = 0,   ///< Shines in all directions from a position.
		Spot,        ///< A point light restricted to a cone.
		Directional  ///< Parallel rays that reach everything, like sunlight.
	};

	/// What the kinds of light are called in scene files.
	inline constexpr std::pair<LightType, std::string_view> LightTypeNames[] = {
		{ LightType::Point, "Point" },
		{ LightType::Spot, "Spot" },
		{ LightType::Directional, "Directional" }
	};

	/// A light as the renderer sees it. Lights only affect primitives drawn as "lit".
	struct Light
	{
		LightType Type = LightType::Point;
		/// World position. Z is the height above the sprite plane: low lights graze the
		/// surface and bring out normal maps, high lights illuminate evenly.
		glm::vec3 Position = { 0.0f, 0.0f, 1.0f };
		glm::vec3 Color = { 1.0f, 1.0f, 1.0f };
		float Intensity = 1.0f;
		/// Distance in the sprite plane at which a point or spot light fades to nothing.
		float Radius = 5.0f;
		/// Shape of the fade towards the radius. Higher values concentrate light near the center.
		float Falloff = 1.0f;
		/// Spot: direction in the sprite plane the cone points in (xy).
		/// Directional: direction the light travels in.
		glm::vec3 Direction = { 0.0f, -1.0f, 0.0f };
		/// Spot: angle from the cone axis within which the light is at full strength, in radians.
		/// Angles below zero count as zero, angles beyond half a turn as half a turn: a cone of
		/// half a turn lights every direction, the way a point light does.
		float InnerAngle = glm::radians(20.0f);
		/// Spot: angle from the cone axis at which the light reaches zero, in radians. An outer
		/// angle that is not larger than the inner one gives the cone a hard edge at the inner one.
		float OuterAngle = glm::radians(30.0f);
	};

	/// Lighting of a scene. The default is a fully lit scene without lights.
	struct SceneLighting
	{
		/// Light that reaches everything. White means "fully lit"; darken it to let lights stand out.
		glm::vec3 AmbientColor = { 1.0f, 1.0f, 1.0f };
		std::vector<Light> Lights;
	};

	/// Everything that describes how a sprite is drawn.
	struct SpriteParams
	{
		/// Color texture. Null draws a solid quad.
		Ref<Texture2D> Texture;
		/// Tangent-space normal map (OpenGL convention, +Y up). Null means a flat surface.
		/// A channel value of 128 stands for zero, so (128, 128, 255) is a flat texel.
		/// Created like any other texture, with premultiplied alpha; transparent parts of
		/// the map are flat.
		Ref<Texture2D> NormalMap;
		/// Tint, straight (non-premultiplied) alpha.
		glm::vec4 Color = { 1.0f, 1.0f, 1.0f, 1.0f };
		/// Top-left corner of the part of the texture to draw, in 0-1 texture coordinates.
		glm::vec2 UVMin = { 0.0f, 0.0f };
		/// Bottom-right corner of the part of the texture to draw.
		glm::vec2 UVMax = { 1.0f, 1.0f };
		/// How many times the texture repeats across the quad (needs TextureWrap::Repeat).
		glm::vec2 Tiling = { 1.0f, 1.0f };
		bool FlipX = false;
		bool FlipY = false;
		/// Whether scene lighting applies.
		bool Lit = true;
	};

	/// How Renderer2D::DrawString draws a string.
	struct TextParams
	{
		/// Straight (non-premultiplied) alpha.
		glm::vec4 Color = { 1.0f, 1.0f, 1.0f, 1.0f };
		/// Extra space between characters, in em.
		float Kerning = 0.0f;
		/// Extra space between lines, in em.
		float LineSpacing = 0.0f;
		TextAlignment Alignment = TextAlignment::Left;
		TextVerticalAlignment VerticalAlignment = TextVerticalAlignment::Center;
	};

	/// Batched renderer for 2D primitives: sprites, quads, circles, lines and text.
	///
	/// Primitives are submitted between BeginScene and EndScene in any order. EndScene sorts
	/// them back to front by sorting layer, then order within the layer, then world Z, then
	/// submission order, and draws them into the target framebuffer with as few draw calls
	/// as the texture changes allow.
	///
	/// The world is Y-up. Colors passed to the draw functions use straight alpha. Draw calls
	/// made outside of a scene are ignored.
	class Renderer2D
	{
	public:
		/// Most lights a scene can be lit by at once. When more are visible the ones nearest
		/// to the middle of the view are used.
		static constexpr uint32_t MaxLights = 32;

		/// Creates the pipelines and buffers that primitives are drawn with. Called by
		/// Renderer::Init; initializing it twice is a mistake of the caller.
		static void Init();
		/// Releases them, and the built-in font with them (see Font::ReleaseDefault). Called by
		/// Renderer::Shutdown.
		static void Shutdown();
		/// Housekeeping at the end of a frame. Called by Renderer::EndFrame.
		static void OnEndFrame();

		/// Starts a scene that is drawn into @p target with the given view-projection matrix.
		static void BeginScene(const Ref<Framebuffer>& target, const glm::mat4& viewProjection, const SceneLighting& lighting = SceneLighting());
		/// Starts a scene seen through @p camera placed in the world by @p transform.
		static void BeginScene(const Ref<Framebuffer>& target, const Camera& camera, const glm::mat4& transform, const SceneLighting& lighting = SceneLighting());
		/// Sorts and draws everything submitted since BeginScene.
		static void EndScene();

		/// Sets the sorting layer and order of the primitives submitted from now on. Higher
		/// layers are drawn on top; within a layer higher orders are on top. BeginScene resets
		/// both to 0.
		static void SetSorting(int32_t layer, int32_t order = 0);

		// Primitives
		/// Draws an unlit, axis-aligned quad of @p size centered on @p position, at a Z of 0.
		static void DrawQuad(const glm::vec2& position, const glm::vec2& size, const glm::vec4& color);
		/// Draws an unlit, axis-aligned quad of @p size centered on @p position.
		static void DrawQuad(const glm::vec3& position, const glm::vec2& size, const glm::vec4& color);
		/// @p rotation is in radians, counter-clockwise.
		static void DrawRotatedQuad(const glm::vec3& position, const glm::vec2& size, float rotation, const glm::vec4& color);
		/// Draws the unit quad (-0.5..0.5) transformed by @p transform. Unlit.
		static void DrawQuad(const glm::mat4& transform, const glm::vec4& color);

		/// Draws the unit quad (-0.5..0.5) transformed by @p transform with a sprite on it.
		static void DrawSprite(const glm::mat4& transform, const SpriteParams& sprite);

		/// Draws a circle inscribed in the unit quad transformed by @p transform.
		/// @p thickness is the ring width as a fraction of the radius: 1 and more is a filled
		/// disc, 0 and less draws nothing. @p fade softens the edges; 0 and less is a hard edge.
		static void DrawCircle(const glm::mat4& transform, const glm::vec4& color, float thickness = 1.0f, float fade = 0.005f, bool lit = false);

		/// Draws a line segment. @p thickness is in world units.
		static void DrawLine(const glm::vec3& p0, const glm::vec3& p1, const glm::vec4& color, float thickness = 0.02f);

		/// Draws the outline of an axis-aligned rectangle centered on @p position.
		static void DrawRect(const glm::vec3& position, const glm::vec2& size, const glm::vec4& color, float thickness = 0.02f);
		/// Draws the outline of the unit quad transformed by @p transform. The outline lies
		/// inside the quad and @p thickness is in world units.
		static void DrawRect(const glm::mat4& transform, const glm::vec4& color, float thickness = 0.02f);

		/// Draws UTF-8 text. One unit of @p transform is the font size; see TextLayout for
		/// where the text sits relative to the transform's origin.
		static void DrawString(std::string_view string, const Ref<Font>& font, const glm::mat4& transform, const TextParams& textParams = TextParams());

		// Stats
		/// What was drawn since the last ResetStats. Sprites, circles, lines and glyphs are all quads.
		struct Statistics
		{
			uint32_t DrawCalls = 0;
			uint32_t QuadCount = 0;

			/// Vertices of the quads drawn: four a quad.
			uint32_t GetTotalVertexCount() const { return QuadCount * 4; }
			/// Indices of the quads drawn: six a quad.
			uint32_t GetTotalIndexCount() const { return QuadCount * 6; }
		};
		/// Zeroes the statistics. Call once per frame before rendering.
		static void ResetStats();
		/// The statistics since the last ResetStats. All zero while Renderer2D is not initialized.
		static Statistics GetStats();
	private:
		static void Flush();
	};

}
