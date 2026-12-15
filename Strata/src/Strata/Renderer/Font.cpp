#include "stpch.h"
#include "Strata/Renderer/Font.h"

#include "Strata/Core/EmbeddedResources.h"
#include "Strata/Renderer/Renderer.h"
#include "Strata/Utils/Utf8.h"

#include <stb_rect_pack.h>
#include <stb_truetype.h>

namespace Strata {

	namespace {

		// Glyphs are rasterized at this height; the distance field keeps them sharp when scaled.
		constexpr float c_PixelHeight = 48.0f;
		// How far (in atlas pixels) the distance field extends around a glyph outline.
		constexpr int c_Padding = 6;
		constexpr uint8_t c_OnEdgeValue = 128;
		constexpr float c_PixelDistanceScale = (float)c_OnEdgeValue / (float)c_Padding;
		constexpr int c_MaxAtlasSize = 4096;
		constexpr int c_TabWidth = 4;

		struct BakedGlyph
		{
			char32_t Codepoint = 0;
			unsigned char* Bitmap = nullptr;
			int Width = 0, Height = 0;
			int OffsetX = 0, OffsetY = 0;
			int Advance = 0;
		};

		uint32_t ReadU16(const std::vector<uint8_t>& data, size_t offset)
		{
			return ((uint32_t)data[offset] << 8) | (uint32_t)data[offset + 1];
		}

		uint32_t ReadU32(const std::vector<uint8_t>& data, size_t offset)
		{
			return (ReadU16(data, offset) << 16) | ReadU16(data, offset + 2);
		}

		// stb_truetype does not know how large the buffer is and trusts the offsets stored in
		// the file. Checking the table directory up front keeps truncated or corrupt files from
		// making it read outside of the buffer.
		bool IsTableDirectoryValid(const std::vector<uint8_t>& data, size_t fontOffset)
		{
			constexpr size_t headerSize = 12;
			constexpr size_t recordSize = 16;

			if (fontOffset > data.size() || data.size() - fontOffset < headerSize)
				return false;

			const size_t tableCount = ReadU16(data, fontOffset + 4);
			if (tableCount == 0 || (data.size() - fontOffset - headerSize) / recordSize < tableCount)
				return false;

			for (size_t i = 0; i < tableCount; i++)
			{
				const size_t record = fontOffset + headerSize + i * recordSize;
				const size_t tableOffset = ReadU32(data, record + 8);
				const size_t tableLength = ReadU32(data, record + 12);
				if (tableOffset > data.size() || data.size() - tableOffset < tableLength)
					return false;
			}

			return true;
		}

		std::vector<char32_t> GetCodepoints()
		{
			std::vector<char32_t> codepoints;
			for (char32_t codepoint = 0x20; codepoint <= 0x7E; codepoint++)
				codepoints.push_back(codepoint);
			for (char32_t codepoint = 0xA0; codepoint <= 0xFF; codepoint++)
				codepoints.push_back(codepoint);
			return codepoints;
		}

		Ref<Font> s_DefaultFont;

	}

	struct Font::Impl
	{
		std::vector<uint8_t> Data;
		stbtt_fontinfo Info = {};
		float Scale = 1.0f; // Font units to atlas pixels.
	};

	Ref<Font> Font::Create(std::span<const uint8_t> fontData, const std::string& name)
	{
		Ref<Font> font = Ref<Font>(new Font());
		if (!font->Load(fontData, name))
			return nullptr;

		return font;
	}

	Ref<Font> Font::GetDefault()
	{
		if (!s_DefaultFont || (!s_DefaultFont->GetAtlasTexture() && Renderer::IsInitialized()))
		{
			s_DefaultFont = Create(EmbeddedResources::Get("Fonts/Roboto-Medium.ttf"), "Roboto-Medium");
			ST_CORE_VERIFY(s_DefaultFont, "The built-in font could not be loaded");
		}

		return s_DefaultFont;
	}

	void Font::ReleaseDefault()
	{
		s_DefaultFont.reset();
	}

	Font::~Font()
	{
	}

	bool Font::Load(std::span<const uint8_t> fontData, const std::string& name)
	{
		ST_PROFILE_FUNCTION();

		m_Name = name;

		if (fontData.empty())
		{
			ST_CORE_ERROR("Could not load font '{0}': no data", name);
			return false;
		}

		m_Impl = CreateScope<Impl>();
		m_Impl->Data.assign(fontData.begin(), fontData.end());

		// The smallest header stb_truetype reads to find the first font of a file or collection.
		constexpr size_t minimumSize = 16;
		const int offset = m_Impl->Data.size() >= minimumSize ? stbtt_GetFontOffsetForIndex(m_Impl->Data.data(), 0) : -1;
		if (offset < 0 || !IsTableDirectoryValid(m_Impl->Data, (size_t)offset) || !stbtt_InitFont(&m_Impl->Info, m_Impl->Data.data(), offset))
		{
			ST_CORE_ERROR("Could not load font '{0}': not a valid TrueType or OpenType font", name);
			return false;
		}

		m_Impl->Scale = stbtt_ScaleForPixelHeight(&m_Impl->Info, c_PixelHeight);

		int ascent = 0, descent = 0, lineGap = 0;
		stbtt_GetFontVMetrics(&m_Impl->Info, &ascent, &descent, &lineGap);
		if (ascent - descent <= 0)
		{
			ST_CORE_ERROR("Could not load font '{0}': invalid vertical metrics", name);
			return false;
		}

		// stbtt_ScaleForPixelHeight maps (ascent - descent) to c_PixelHeight, which is 1 em here.
		const float emPerUnit = m_Impl->Scale / c_PixelHeight;
		m_Ascent = (float)ascent * emPerUnit;
		m_Descent = (float)descent * emPerUnit;
		m_LineHeight = (float)(ascent - descent + lineGap) * emPerUnit;

		// Rasterize every covered glyph the font actually contains.
		std::vector<BakedGlyph> baked;
		for (const char32_t codepoint : GetCodepoints())
		{
			if (codepoint != U' ' && stbtt_FindGlyphIndex(&m_Impl->Info, (int)codepoint) == 0)
				continue;

			BakedGlyph glyph;
			glyph.Codepoint = codepoint;
			glyph.Bitmap = stbtt_GetCodepointSDF(&m_Impl->Info, m_Impl->Scale, (int)codepoint, c_Padding, c_OnEdgeValue, c_PixelDistanceScale,
				&glyph.Width, &glyph.Height, &glyph.OffsetX, &glyph.OffsetY);

			int leftSideBearing = 0;
			stbtt_GetCodepointHMetrics(&m_Impl->Info, (int)codepoint, &glyph.Advance, &leftSideBearing);
			baked.push_back(glyph);
		}

		auto freeBitmaps = [&baked]()
		{
			for (BakedGlyph& glyph : baked)
			{
				if (glyph.Bitmap)
					stbtt_FreeSDF(glyph.Bitmap, nullptr);
				glyph.Bitmap = nullptr;
			}
		};

		// Pack the glyphs, growing the atlas until everything fits.
		std::vector<stbrp_rect> rects;
		for (size_t i = 0; i < baked.size(); i++)
		{
			if (!baked[i].Bitmap)
				continue;

			stbrp_rect rect = {};
			rect.id = (int)i;
			rect.w = baked[i].Width + 1; // One pixel gap so neighbours do not bleed into each other.
			rect.h = baked[i].Height + 1;
			rects.push_back(rect);
		}

		int atlasSize = 256;
		bool packed = rects.empty();
		while (!packed && atlasSize <= c_MaxAtlasSize)
		{
			stbrp_context context = {};
			std::vector<stbrp_node> nodes((size_t)atlasSize);
			stbrp_init_target(&context, atlasSize, atlasSize, nodes.data(), (int)nodes.size());
			packed = stbrp_pack_rects(&context, rects.data(), (int)rects.size()) == 1;
			if (!packed)
				atlasSize *= 2;
		}

		if (!packed)
		{
			ST_CORE_ERROR("Could not load font '{0}': the glyphs do not fit into a {1}x{1} atlas", name, c_MaxAtlasSize);
			freeBitmaps();
			return false;
		}

		// The distance goes into alpha; color stays white so the atlas works like any texture.
		Image atlas((uint32_t)atlasSize, (uint32_t)atlasSize);
		atlas.Fill({ 255, 255, 255, 0 });

		for (const stbrp_rect& rect : rects)
		{
			const BakedGlyph& glyph = baked[(size_t)rect.id];
			for (int y = 0; y < glyph.Height; y++)
			{
				for (int x = 0; x < glyph.Width; x++)
				{
					uint8_t* pixel = atlas.GetData() + ((size_t)(rect.y + y) * (size_t)atlasSize + (size_t)(rect.x + x)) * 4;
					pixel[3] = glyph.Bitmap[(size_t)y * (size_t)glyph.Width + (size_t)x];
				}
			}
		}

		std::unordered_map<int, const stbrp_rect*> rectByGlyph;
		for (const stbrp_rect& rect : rects)
			rectByGlyph[rect.id] = &rect;

		const float emPerPixel = 1.0f / c_PixelHeight;
		for (size_t i = 0; i < baked.size(); i++)
		{
			const BakedGlyph& source = baked[i];

			FontGlyph glyph;
			glyph.Advance = (float)source.Advance * emPerUnit;

			auto it = rectByGlyph.find((int)i);
			if (it != rectByGlyph.end())
			{
				const stbrp_rect& rect = *it->second;
				glyph.UVMin = glm::vec2((float)rect.x, (float)rect.y) / (float)atlasSize;
				glyph.UVMax = glm::vec2((float)(rect.x + source.Width), (float)(rect.y + source.Height)) / (float)atlasSize;
				// stb reports the offset with y pointing down; text space has y pointing up.
				glyph.Offset = glm::vec2((float)source.OffsetX, -(float)source.OffsetY) * emPerPixel;
				glyph.Size = glm::vec2((float)source.Width, (float)source.Height) * emPerPixel;
			}

			m_Glyphs[source.Codepoint] = glyph;
		}

		freeBitmaps();

		if (m_Glyphs.find(U' ') == m_Glyphs.end())
		{
			ST_CORE_ERROR("Could not load font '{0}': it contains no usable glyphs", name);
			return false;
		}

		auto fallback = m_Glyphs.find(U'?');
		m_FallbackGlyph = fallback != m_Glyphs.end() ? fallback->second : m_Glyphs[U' '];

		// Fonts can be loaded for measuring text only, without a GPU.
		if (Renderer::IsInitialized())
		{
			TextureSpecification specification;
			specification.DebugName = name + " (atlas)";
			specification.Filter = TextureFilter::Linear;
			specification.Wrap = TextureWrap::Clamp;
			m_AtlasTexture = Texture2D::Create(atlas, specification, false);
			if (!m_AtlasTexture)
			{
				ST_CORE_ERROR("Could not load font '{0}': the atlas texture could not be created", name);
				return false;
			}
		}

		return true;
	}

	const FontGlyph& Font::GetGlyph(char32_t codepoint) const
	{
		auto it = m_Glyphs.find(codepoint);
		return it != m_Glyphs.end() ? it->second : m_FallbackGlyph;
	}

	float Font::GetKerning(char32_t left, char32_t right) const
	{
		const int kerning = stbtt_GetCodepointKernAdvance(&m_Impl->Info, (int)left, (int)right);
		return (float)kerning * m_Impl->Scale / c_PixelHeight;
	}

	TextLayout Font::Layout(std::string_view text, const TextLayoutParams& params) const
	{
		TextLayout layout;
		if (text.empty())
			return layout;

		struct Line
		{
			size_t FirstGlyph = 0;
			size_t GlyphCount = 0;
			float Width = 0.0f;
		};

		const std::u32string codepoints = Utf8::Decode(text);
		const float spaceAdvance = GetGlyph(U' ').Advance;

		std::vector<Line> lines(1);
		float penX = 0.0f;
		char32_t previous = 0;

		for (const char32_t codepoint : codepoints)
		{
			if (codepoint == U'\r')
				continue;

			if (codepoint == U'\n')
			{
				lines.emplace_back();
				lines.back().FirstGlyph = layout.Glyphs.size();
				penX = 0.0f;
				previous = 0;
				continue;
			}

			if (codepoint == U'\t')
			{
				penX += (spaceAdvance + params.Kerning) * (float)c_TabWidth;
				lines.back().Width = penX;
				previous = 0;
				continue;
			}

			if (previous != 0)
				penX += GetKerning(previous, codepoint) + params.Kerning;

			const FontGlyph& glyph = GetGlyph(codepoint);
			layout.Glyphs.push_back({ &glyph, { penX, 0.0f } });
			lines.back().GlyphCount++;

			penX += glyph.Advance;
			lines.back().Width = penX;
			previous = codepoint;
		}

		const float lineAdvance = m_LineHeight + params.LineSpacing;
		const float blockHeight = (float)(lines.size() - 1) * lineAdvance + (m_Ascent - m_Descent);
		const float firstBaseline = TextLayout::GetTop(params.VerticalAlignment, blockHeight) - m_Ascent;

		for (size_t lineIndex = 0; lineIndex < lines.size(); lineIndex++)
		{
			const Line& line = lines[lineIndex];
			layout.Size.x = std::max(layout.Size.x, line.Width);

			float startX = 0.0f;
			if (params.Alignment == TextAlignment::Center)
				startX = -line.Width * 0.5f;
			else if (params.Alignment == TextAlignment::Right)
				startX = -line.Width;

			const float baseline = firstBaseline - (float)lineIndex * lineAdvance;
			for (size_t i = 0; i < line.GlyphCount; i++)
			{
				PositionedGlyph& positioned = layout.Glyphs[line.FirstGlyph + i];
				positioned.Position.x += startX;
				positioned.Position.y = baseline;
			}
		}

		layout.Size.y = blockHeight;
		layout.LineCount = (uint32_t)lines.size();
		return layout;
	}

	float TextLayout::GetTop(TextVerticalAlignment alignment, float height)
	{
		switch (alignment)
		{
			case TextVerticalAlignment::Top: return 0.0f;
			case TextVerticalAlignment::Bottom: return height;
			case TextVerticalAlignment::Center: break;
		}
		return height * 0.5f;
	}

	glm::vec2 Font::MeasureString(std::string_view text, const TextLayoutParams& params) const
	{
		return Layout(text, params).Size;
	}

}
