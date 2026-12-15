#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Renderer/Texture.h"

#include <glm/glm.hpp>

#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata {

	/// Horizontal placement of text lines relative to the text origin.
	enum class TextAlignment
	{
		Left = 0, ///< Lines start at the origin.
		Center,   ///< Lines are centered on the origin.
		Right     ///< Lines end at the origin.
	};

	/// What the alignments are called in scene files.
	inline constexpr std::pair<TextAlignment, std::string_view> TextAlignmentNames[] = {
		{ TextAlignment::Left, "Left" },
		{ TextAlignment::Center, "Center" },
		{ TextAlignment::Right, "Right" }
	};

	/// Vertical placement of the block of lines of a text relative to the text origin.
	enum class TextVerticalAlignment
	{
		Top = 0, ///< The top of the first line is at the origin, and the lines go down from it.
		Center,  ///< The block of lines is centered on the origin.
		Bottom   ///< The bottom of the last line is at the origin, and the lines go up from it.
	};

	/// What the vertical alignments are called in scene files.
	inline constexpr std::pair<TextVerticalAlignment, std::string_view> TextVerticalAlignmentNames[] = {
		{ TextVerticalAlignment::Top, "Top" },
		{ TextVerticalAlignment::Center, "Center" },
		{ TextVerticalAlignment::Bottom, "Bottom" }
	};

	/// One character of a font. All measurements are in em: 1 em is the font size, the
	/// distance from the top of the tallest glyph to the bottom of the lowest one.
	struct FontGlyph
	{
		glm::vec2 UVMin = { 0.0f, 0.0f };  ///< Top-left corner in the atlas.
		glm::vec2 UVMax = { 0.0f, 0.0f };  ///< Bottom-right corner in the atlas.
		glm::vec2 Offset = { 0.0f, 0.0f }; ///< From the pen position on the baseline to the quad's top-left corner (y up).
		glm::vec2 Size = { 0.0f, 0.0f };   ///< Size of the quad. Zero for whitespace.
		float Advance = 0.0f;              ///< How far the pen moves after this glyph.
	};

	/// How Font::Layout arranges a string.
	struct TextLayoutParams
	{
		/// Extra space between characters, in em.
		float Kerning = 0.0f;
		/// Extra space between lines, in em.
		float LineSpacing = 0.0f;
		TextAlignment Alignment = TextAlignment::Left;
		TextVerticalAlignment VerticalAlignment = TextVerticalAlignment::Center;
	};

	/// A glyph placed by Font::Layout.
	struct PositionedGlyph
	{
		const FontGlyph* Glyph = nullptr;
		glm::vec2 Position = { 0.0f, 0.0f }; ///< Pen position on the baseline, in em.
	};

	/// Result of laying out a string: glyph positions relative to the text origin, y up, where
	/// the alignment and the vertical alignment place the origin. GetTop says where the top
	/// of the block of lines is.
	struct TextLayout
	{
		std::vector<PositionedGlyph> Glyphs;
		glm::vec2 Size = { 0.0f, 0.0f }; ///< Width of the widest line and height of all lines, in em.
		uint32_t LineCount = 0;

		/// How far above the origin the top of a block of lines @p height em high is, as
		/// @p alignment places it: 0 at the top, a negative height at the bottom.
		static float GetTop(TextVerticalAlignment alignment, float height);
	};

	/// A TrueType font baked into a signed distance field atlas, which stays sharp at any size.
	///
	/// Covers Basic Latin and Latin-1 (U+0020-U+007E, U+00A0-U+00FF). Other characters are
	/// drawn as '?'.
	class Font
	{
	public:
		/// Creates a font from the bytes of a .ttf or .otf file. Returns null when the data is
		/// not a usable font.
		static Ref<Font> Create(std::span<const uint8_t> fontData, const std::string& name = "Font");
		/// The font built into the engine (Roboto Medium). One that was made without a
		/// renderer, for measuring text, is made again with its atlas once a renderer runs;
		/// those who hold the earlier one keep it.
		static Ref<Font> GetDefault();
		/// Releases the built-in font. Called when the renderer shuts down.
		static void ReleaseDefault();

		~Font();

		Font(const Font&) = delete;
		Font& operator=(const Font&) = delete;

		/// Names the font in messages: the asset path of a font that AssetManager loaded.
		const std::string& GetName() const { return m_Name; }
		/// The glyph atlas. Null when the font was created without a renderer.
		const Ref<Texture2D>& GetAtlasTexture() const { return m_AtlasTexture; }

		/// Glyph for @p codepoint, falling back to '?' for characters the font does not cover.
		const FontGlyph& GetGlyph(char32_t codepoint) const;
		/// Whether the font covers @p codepoint itself, rather than drawing it as '?'.
		bool HasGlyph(char32_t codepoint) const { return m_Glyphs.find(codepoint) != m_Glyphs.end(); }
		/// Adjustment to the advance between two specific characters, in em.
		float GetKerning(char32_t left, char32_t right) const;

		/// Distance from the baseline to the top of a line, in em.
		float GetAscent() const { return m_Ascent; }
		/// Distance from the baseline to the bottom of a line, in em (negative).
		float GetDescent() const { return m_Descent; }
		/// Distance between the baselines of consecutive lines, in em.
		float GetLineHeight() const { return m_LineHeight; }

		/// Positions the glyphs of UTF-8 @p text. '\n' starts a new line.
		TextLayout Layout(std::string_view text, const TextLayoutParams& params = TextLayoutParams()) const;
		/// Size of @p text in em. The same as Layout(text, params).Size.
		glm::vec2 MeasureString(std::string_view text, const TextLayoutParams& params = TextLayoutParams()) const;
	private:
		Font() = default;
		bool Load(std::span<const uint8_t> fontData, const std::string& name);
	private:
		struct Impl;
		Scope<Impl> m_Impl; // Keeps the font file and its parsed tables for kerning queries.

		std::string m_Name;
		Ref<Texture2D> m_AtlasTexture;
		std::unordered_map<char32_t, FontGlyph> m_Glyphs;
		FontGlyph m_FallbackGlyph;
		float m_Ascent = 0.0f;
		float m_Descent = 0.0f;
		float m_LineHeight = 1.0f;
	};

}
