#include "GraphicsTestUtils.h"

#include <Strata/Core/EmbeddedResources.h>
#include <Strata/Renderer/Font.h>
#include <Strata/Renderer/Renderer2D.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <glm/gtc/matrix_transform.hpp>

#include <vector>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Approx;

namespace {

	std::span<const uint8_t> GetFontData()
	{
		return EmbeddedResources::Get("Fonts/Roboto-Medium.ttf");
	}

	Ref<Font> LoadTestFont()
	{
		Ref<Font> font = Font::Create(GetFontData(), "TestFont");
		REQUIRE(font);
		return font;
	}

	// Where something was drawn on a black TestCanvas, in world units.
	struct InkBounds
	{
		uint32_t PixelCount = 0;
		float Left = 0.0f, Right = 0.0f, Bottom = 0.0f, Top = 0.0f;

		float GetWidth() const { return Right - Left; }
		float GetHeight() const { return Top - Bottom; }
		glm::vec2 GetCenter() const { return { (Left + Right) * 0.5f, (Bottom + Top) * 0.5f }; }
	};

	InkBounds FindInk(const Image& image)
	{
		InkBounds bounds;
		const float halfWidth = (float)image.GetWidth() * 0.5f;
		const float halfHeight = (float)image.GetHeight() * 0.5f;

		for (uint32_t y = 0; y < image.GetHeight(); y++)
		{
			for (uint32_t x = 0; x < image.GetWidth(); x++)
			{
				const glm::u8vec4 pixel = image.GetPixel(x, y);
				if (pixel.r < 32 && pixel.g < 32 && pixel.b < 32)
					continue;

				const float left = (float)x - halfWidth;
				const float top = halfHeight - (float)y;
				if (bounds.PixelCount == 0)
				{
					bounds.Left = left;
					bounds.Right = left + 1.0f;
					bounds.Top = top;
					bounds.Bottom = top - 1.0f;
				}
				else
				{
					bounds.Left = std::min(bounds.Left, left);
					bounds.Right = std::max(bounds.Right, left + 1.0f);
					bounds.Top = std::max(bounds.Top, top);
					bounds.Bottom = std::min(bounds.Bottom, top - 1.0f);
				}
				bounds.PixelCount++;
			}
		}

		return bounds;
	}

	// Center of a laid out glyph's quad, in em relative to the text origin.
	glm::vec2 GetGlyphCenter(const PositionedGlyph& positioned)
	{
		const FontGlyph& glyph = *positioned.Glyph;
		return { positioned.Position.x + glyph.Offset.x + glyph.Size.x * 0.5f, positioned.Position.y + glyph.Offset.y - glyph.Size.y * 0.5f };
	}

	Image RenderText(TestCanvas& canvas, const std::string& text, float fontSize, const std::string& name, const TextParams& params = TextParams(), const glm::vec2& origin = { 0.0f, 0.0f })
	{
		canvas.Clear();
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawString(text, Font::GetDefault(), MakeTransform({ origin.x, origin.y, 0.0f }, { fontSize, fontSize }), params);
		Renderer2D::EndScene();
		return canvas.Capture(name);
	}

}

TEST_CASE("Font rejects data that is not a font", "[renderer][font]")
{
	SECTION("no data")
	{
		const ScopedErrorCounter errors;
		CHECK(Font::Create({}) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("a few bytes")
	{
		const std::vector<uint8_t> data = { 0, 1, 0 };
		const ScopedErrorCounter errors;
		CHECK(Font::Create(data) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("garbage")
	{
		const std::vector<uint8_t> data(4096, 0x55);
		const ScopedErrorCounter errors;
		CHECK(Font::Create(data) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("a font file that was cut off")
	{
		// The header is intact and promises tables that are not there.
		const std::span<const uint8_t> complete = GetFontData();
		REQUIRE(complete.size() > 2048);

		const ScopedErrorCounter errors;
		CHECK(Font::Create(complete.subspan(0, 2048)) == nullptr);
		CHECK(Font::Create(complete.subspan(0, complete.size() / 2)) == nullptr);
		CHECK(Font::Create(complete.subspan(0, complete.size() / 4 * 3)) == nullptr);
		CHECK(errors.GetErrorCount() == 3);
	}

	SECTION("a font header that announces no tables")
	{
		std::vector<uint8_t> data(64, 0);
		data[1] = 1; // TrueType version 1.0, zero tables
		const ScopedErrorCounter errors;
		CHECK(Font::Create(data) == nullptr);
		CHECK(errors.GetErrorCount() == 1);
	}
}

TEST_CASE("Font loads without a renderer for measuring text", "[renderer][font]")
{
	const ScopedErrorCounter errors;
	const Ref<Font> font = LoadTestFont();

	CHECK(font->GetName() == "TestFont");
	CHECK(font->GetAtlasTexture() == nullptr);
	CHECK(errors.GetErrorCount() == 0);

	SECTION("vertical metrics are in em")
	{
		CHECK(font->GetAscent() > 0.5f);
		CHECK(font->GetDescent() < 0.0f);
		// One em is the distance from the top of a line to its bottom.
		CHECK(font->GetAscent() - font->GetDescent() == Approx(1.0f).margin(0.0001));
		CHECK(font->GetLineHeight() >= 1.0f - 0.0001f);
		CHECK(font->GetLineHeight() < 1.5f);
	}

	SECTION("covers Basic Latin and Latin-1")
	{
		for (char32_t codepoint = 0x20; codepoint <= 0x7E; codepoint++)
		{
			INFO("Code point " << (uint32_t)codepoint);
			CHECK(font->HasGlyph(codepoint));
		}

		CHECK(font->HasGlyph(0xE9));  // e with acute accent
		CHECK(font->HasGlyph(0xFC));  // u with diaeresis
		CHECK(font->HasGlyph(0xA9));  // copyright sign

		CHECK_FALSE(font->HasGlyph(0x4E2D)); // a CJK ideograph
		CHECK_FALSE(font->HasGlyph(0x1F600)); // an emoji
		CHECK_FALSE(font->HasGlyph(U'\n'));
	}

	SECTION("glyphs have sensible measurements")
	{
		const FontGlyph& space = font->GetGlyph(U' ');
		CHECK(space.Size == glm::vec2(0.0f, 0.0f));
		CHECK(space.Advance > 0.1f);
		CHECK(space.Advance < 0.5f);

		const FontGlyph& capital = font->GetGlyph(U'H');
		CHECK(capital.Size.x > 0.3f);
		CHECK(capital.Size.y > 0.5f);
		CHECK(capital.Advance > 0.4f);
		CHECK(capital.Advance < 1.0f);
		// The quad's top is above the baseline and its bottom just below it.
		CHECK(capital.Offset.y > 0.5f);
		CHECK(capital.Offset.y - capital.Size.y < 0.0f);
		CHECK(capital.Offset.y - capital.Size.y > -0.3f);

		// A descender reaches clearly further below the baseline.
		const FontGlyph& descender = font->GetGlyph(U'g');
		CHECK(descender.Offset.y - descender.Size.y < capital.Offset.y - capital.Size.y - 0.1f);

		// Wide letters advance further than narrow ones.
		CHECK(font->GetGlyph(U'W').Advance > font->GetGlyph(U'i').Advance * 2.0f);
	}

	SECTION("glyphs occupy separate parts of the atlas")
	{
		struct Rect { glm::vec2 Min, Max; char32_t Codepoint; };
		std::vector<Rect> rects;

		for (char32_t codepoint = 0x21; codepoint <= 0xFF; codepoint++)
		{
			if (!font->HasGlyph(codepoint))
				continue;

			const FontGlyph& glyph = font->GetGlyph(codepoint);
			if (glyph.Size.x <= 0.0f)
				continue;

			INFO("Code point " << (uint32_t)codepoint);
			CHECK(glyph.UVMin.x >= 0.0f);
			CHECK(glyph.UVMin.y >= 0.0f);
			CHECK(glyph.UVMax.x <= 1.0f);
			CHECK(glyph.UVMax.y <= 1.0f);
			CHECK(glyph.UVMin.x < glyph.UVMax.x);
			CHECK(glyph.UVMin.y < glyph.UVMax.y);
			rects.push_back({ glyph.UVMin, glyph.UVMax, codepoint });
		}

		REQUIRE(rects.size() > 150);

		size_t overlaps = 0;
		for (size_t i = 0; i < rects.size(); i++)
		{
			for (size_t j = i + 1; j < rects.size(); j++)
			{
				const bool separate = rects[i].Max.x <= rects[j].Min.x || rects[j].Max.x <= rects[i].Min.x
					|| rects[i].Max.y <= rects[j].Min.y || rects[j].Max.y <= rects[i].Min.y;
				if (!separate)
					overlaps++;
			}
		}
		CHECK(overlaps == 0);
	}

	SECTION("characters outside the font fall back to '?'")
	{
		const FontGlyph& fallback = font->GetGlyph(0x4E2D);
		const FontGlyph& question = font->GetGlyph(U'?');
		CHECK(fallback.UVMin == question.UVMin);
		CHECK(fallback.UVMax == question.UVMax);
		CHECK(fallback.Advance == question.Advance);
		CHECK(fallback.Size.x > 0.0f);
	}

	SECTION("kerning pairs come from the font")
	{
		// "AV" is the textbook pair that is pulled together.
		CHECK(font->GetKerning(U'A', U'V') < 0.0f);
		CHECK(font->GetKerning(U'A', U'V') > -0.2f);
		CHECK(font->GetKerning(U'H', U'H') == 0.0f);
		// Characters the font does not have never kern.
		CHECK(font->GetKerning(0x4E2D, U'A') == 0.0f);
	}
}

TEST_CASE("Font lays out a single line", "[renderer][font]")
{
	const Ref<Font> font = LoadTestFont();

	SECTION("nothing to lay out")
	{
		const TextLayout layout = font->Layout("");
		CHECK(layout.Glyphs.empty());
		CHECK(layout.Size == glm::vec2(0.0f, 0.0f));
		CHECK(layout.LineCount == 0);
	}

	SECTION("one character")
	{
		const TextLayout layout = font->Layout("A");
		REQUIRE(layout.Glyphs.size() == 1);
		CHECK(layout.LineCount == 1);
		CHECK(layout.Glyphs[0].Glyph == &font->GetGlyph(U'A'));
		CHECK(layout.Glyphs[0].Position.x == 0.0f);
		CHECK(layout.Size.x == Approx(font->GetGlyph(U'A').Advance));
		CHECK(layout.Size.y == Approx(font->GetAscent() - font->GetDescent()));

		// The line is vertically centered on the origin: its top is half the height above it.
		CHECK(layout.Glyphs[0].Position.y + font->GetAscent() == Approx(layout.Size.y * 0.5f));
		CHECK(layout.Glyphs[0].Position.y + font->GetDescent() == Approx(-layout.Size.y * 0.5f));
	}

	SECTION("characters advance the pen, adjusted by kerning pairs")
	{
		const TextLayout layout = font->Layout("AVA");
		REQUIRE(layout.Glyphs.size() == 3);

		const float advanceA = font->GetGlyph(U'A').Advance;
		const float advanceV = font->GetGlyph(U'V').Advance;
		const float secondX = advanceA + font->GetKerning(U'A', U'V');
		const float thirdX = secondX + advanceV + font->GetKerning(U'V', U'A');

		CHECK(layout.Glyphs[0].Position.x == 0.0f);
		CHECK(layout.Glyphs[1].Position.x == Approx(secondX));
		CHECK(layout.Glyphs[2].Position.x == Approx(thirdX));
		CHECK(layout.Size.x == Approx(thirdX + advanceA));

		// All on one baseline.
		CHECK(layout.Glyphs[1].Position.y == layout.Glyphs[0].Position.y);
		CHECK(layout.Glyphs[2].Position.y == layout.Glyphs[0].Position.y);
	}

	SECTION("extra spacing between characters")
	{
		TextLayoutParams params;
		params.Kerning = 0.25f;

		const float normalWidth = font->MeasureString("HHH").x;
		const TextLayout spaced = font->Layout("HHH", params);

		// Two gaps between three characters.
		CHECK(spaced.Size.x == Approx(normalWidth + 0.5f));
		CHECK(spaced.Glyphs[1].Position.x == Approx(font->GetGlyph(U'H').Advance + 0.25f));
	}

	SECTION("spaces take up room without producing a quad")
	{
		const TextLayout layout = font->Layout("A A");
		REQUIRE(layout.Glyphs.size() == 3);
		CHECK(layout.Glyphs[1].Glyph->Size == glm::vec2(0.0f, 0.0f));
		CHECK(layout.Glyphs[2].Position.x > font->GetGlyph(U'A').Advance + font->GetGlyph(U' ').Advance * 0.5f);
	}

	SECTION("tabs advance by four spaces")
	{
		const TextLayout layout = font->Layout("\tA");
		REQUIRE(layout.Glyphs.size() == 1);
		CHECK(layout.Glyphs[0].Position.x == Approx(font->GetGlyph(U' ').Advance * 4.0f));
		CHECK(layout.Size.x == Approx(font->GetGlyph(U' ').Advance * 4.0f + font->GetGlyph(U'A').Advance));

		// A trailing tab still counts towards the width.
		CHECK(font->MeasureString("A\t").x == Approx(font->GetGlyph(U'A').Advance + font->GetGlyph(U' ').Advance * 4.0f));
	}

	SECTION("text is decoded as UTF-8")
	{
		// "e-acute" is two bytes but one character.
		const TextLayout layout = font->Layout("\xC3\xA9");
		REQUIRE(layout.Glyphs.size() == 1);
		CHECK(layout.Glyphs[0].Glyph == &font->GetGlyph(0xE9));

		// Invalid bytes and characters the font lacks show up as the fallback glyph.
		const TextLayout broken = font->Layout("a\xFF" "b\xE4\xB8\xAD");
		REQUIRE(broken.Glyphs.size() == 4);
		CHECK(broken.Glyphs[1].Glyph->UVMin == font->GetGlyph(U'?').UVMin);
		CHECK(broken.Glyphs[3].Glyph->UVMin == font->GetGlyph(U'?').UVMin);
	}

	SECTION("MeasureString agrees with Layout")
	{
		TextLayoutParams params;
		params.Kerning = 0.05f;
		params.LineSpacing = 0.2f;

		const std::string text = "The quick brown fox\njumps over\nthe lazy dog";
		CHECK(font->MeasureString(text, params) == font->Layout(text, params).Size);
	}
}

TEST_CASE("Font aligns text around the origin", "[renderer][font]")
{
	const Ref<Font> font = LoadTestFont();
	const float width = font->MeasureString("Strata").x;

	TextLayoutParams params;

	SECTION("left")
	{
		params.Alignment = TextAlignment::Left;
		const TextLayout layout = font->Layout("Strata", params);
		CHECK(layout.Glyphs.front().Position.x == 0.0f);
	}

	SECTION("center")
	{
		params.Alignment = TextAlignment::Center;
		const TextLayout layout = font->Layout("Strata", params);
		CHECK(layout.Glyphs.front().Position.x == Approx(-width * 0.5f));
	}

	SECTION("right")
	{
		params.Alignment = TextAlignment::Right;
		const TextLayout layout = font->Layout("Strata", params);
		CHECK(layout.Glyphs.front().Position.x == Approx(-width));

		// The last character ends at the origin.
		const PositionedGlyph& last = layout.Glyphs.back();
		CHECK(last.Position.x + last.Glyph->Advance == Approx(0.0f).margin(0.0001));
	}

	SECTION("alignment does not change the size")
	{
		for (const TextAlignment alignment : { TextAlignment::Left, TextAlignment::Center, TextAlignment::Right })
		{
			params.Alignment = alignment;
			CHECK(font->MeasureString("Strata", params).x == Approx(width));
		}
	}

	SECTION("every line is aligned on its own")
	{
		params.Alignment = TextAlignment::Center;
		const TextLayout layout = font->Layout("HHHH\nH", params);
		REQUIRE(layout.Glyphs.size() == 5);

		const float advance = font->GetGlyph(U'H').Advance;
		CHECK(layout.Glyphs[0].Position.x == Approx(-advance * 2.0f));
		CHECK(layout.Glyphs[4].Position.x == Approx(-advance * 0.5f));

		params.Alignment = TextAlignment::Right;
		const TextLayout right = font->Layout("HHHH\nH", params);
		CHECK(right.Glyphs[0].Position.x == Approx(-advance * 4.0f));
		CHECK(right.Glyphs[4].Position.x == Approx(-advance));
	}
}

TEST_CASE("Font places the block of lines below, around or above the origin", "[renderer][font]")
{
	const Ref<Font> font = LoadTestFont();
	TextLayoutParams params;
	params.LineSpacing = 0.25f;
	const TextLayout centered = font->Layout("A\nB\nC", params);
	REQUIRE(centered.Glyphs.size() == 3);

	// Where the top of the first line and the bottom of the last one are.
	const auto getEdges = [&](const TextLayout& layout)
	{
		return std::pair(layout.Glyphs.front().Position.y + font->GetAscent(), layout.Glyphs.back().Position.y + font->GetDescent());
	};

	SECTION("centered, by default")
	{
		const auto [top, bottom] = getEdges(centered);
		CHECK(top == Approx(centered.Size.y * 0.5f));
		CHECK(bottom == Approx(-centered.Size.y * 0.5f));
		CHECK(TextLayout::GetTop(TextVerticalAlignment::Center, centered.Size.y) == centered.Size.y * 0.5f);
	}

	SECTION("hanging from the origin")
	{
		params.VerticalAlignment = TextVerticalAlignment::Top;
		const TextLayout layout = font->Layout("A\nB\nC", params);
		const auto [top, bottom] = getEdges(layout);
		CHECK(top == Approx(0.0f).margin(1e-5f));
		CHECK(bottom == Approx(-layout.Size.y));
		CHECK(TextLayout::GetTop(TextVerticalAlignment::Top, layout.Size.y) == 0.0f);
	}

	SECTION("standing on the origin")
	{
		params.VerticalAlignment = TextVerticalAlignment::Bottom;
		const TextLayout layout = font->Layout("A\nB\nC", params);
		const auto [top, bottom] = getEdges(layout);
		CHECK(top == Approx(layout.Size.y));
		CHECK(bottom == Approx(0.0f).margin(1e-5f));
		CHECK(TextLayout::GetTop(TextVerticalAlignment::Bottom, layout.Size.y) == layout.Size.y);
	}

	SECTION("which changes neither the size nor the lines from left to right")
	{
		for (const auto& [alignment, name] : TextVerticalAlignmentNames)
		{
			INFO("The text is aligned to the " << name);
			params.VerticalAlignment = alignment;
			const TextLayout layout = font->Layout("A\nB\nC", params);
			CHECK(layout.Size == centered.Size);
			for (size_t index = 0; index < layout.Glyphs.size(); index++)
			{
				CHECK(layout.Glyphs[index].Position.x == centered.Glyphs[index].Position.x);
				CHECK(layout.Glyphs[index].Position.y - centered.Glyphs[index].Position.y == Approx(TextLayout::GetTop(alignment, layout.Size.y) - centered.Size.y * 0.5f));
			}
		}
	}
}

TEST_CASE("Font lays out multiple lines", "[renderer][font]")
{
	const Ref<Font> font = LoadTestFont();
	const float lineBox = font->GetAscent() - font->GetDescent();

	SECTION("a line break starts a new line below")
	{
		const TextLayout layout = font->Layout("A\nB");
		REQUIRE(layout.Glyphs.size() == 2);
		CHECK(layout.LineCount == 2);
		CHECK(layout.Glyphs[1].Position.x == 0.0f);
		CHECK(layout.Glyphs[0].Position.y - layout.Glyphs[1].Position.y == Approx(font->GetLineHeight()));
		CHECK(layout.Size.y == Approx(font->GetLineHeight() + lineBox));

		// The block is centered on the origin: the top of the first line and the bottom of
		// the last one are equally far away.
		const float top = layout.Glyphs[0].Position.y + font->GetAscent();
		const float bottom = layout.Glyphs[1].Position.y + font->GetDescent();
		CHECK(top == Approx(-bottom));
		CHECK(top - bottom == Approx(layout.Size.y));
	}

	SECTION("extra line spacing")
	{
		TextLayoutParams params;
		params.LineSpacing = 0.5f;

		const TextLayout layout = font->Layout("A\nB\nC", params);
		REQUIRE(layout.Glyphs.size() == 3);
		CHECK(layout.LineCount == 3);
		CHECK(layout.Glyphs[0].Position.y - layout.Glyphs[1].Position.y == Approx(font->GetLineHeight() + 0.5f));
		CHECK(layout.Glyphs[1].Position.y - layout.Glyphs[2].Position.y == Approx(font->GetLineHeight() + 0.5f));
		CHECK(layout.Size.y == Approx((font->GetLineHeight() + 0.5f) * 2.0f + lineBox));
	}

	SECTION("the width is that of the widest line")
	{
		const TextLayout layout = font->Layout("H\nHHH\nHH");
		CHECK(layout.Size.x == Approx(font->MeasureString("HHH").x));
	}

	SECTION("kerning does not reach across lines")
	{
		const TextLayout layout = font->Layout("A\nV");
		REQUIRE(layout.Glyphs.size() == 2);
		CHECK(layout.Glyphs[1].Position.x == 0.0f);
	}

	SECTION("Windows line endings count as one line break")
	{
		const TextLayout layout = font->Layout("A\r\nB");
		REQUIRE(layout.Glyphs.size() == 2);
		CHECK(layout.LineCount == 2);
		CHECK(layout.Size == font->Layout("A\nB").Size);
	}

	SECTION("empty lines take up space")
	{
		const TextLayout layout = font->Layout("A\n\nB");
		REQUIRE(layout.Glyphs.size() == 2);
		CHECK(layout.LineCount == 3);
		CHECK(layout.Glyphs[0].Position.y - layout.Glyphs[1].Position.y == Approx(font->GetLineHeight() * 2.0f));

		// A trailing line break opens a last, empty line.
		const TextLayout trailing = font->Layout("A\n");
		CHECK(trailing.LineCount == 2);
		CHECK(trailing.Size.y == Approx(font->GetLineHeight() + lineBox));

		const TextLayout onlyBreaks = font->Layout("\n\n");
		CHECK(onlyBreaks.Glyphs.empty());
		CHECK(onlyBreaks.LineCount == 3);
		CHECK(onlyBreaks.Size.x == 0.0f);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Fonts created with a renderer have an atlas texture", "[renderer][font]")
{
	const Ref<Font> font = LoadTestFont();
	const Ref<Texture2D> atlas = font->GetAtlasTexture();
	REQUIRE(atlas);

	CHECK(atlas->GetWidth() == atlas->GetHeight());
	CHECK(atlas->GetWidth() >= 256);
	CHECK((atlas->GetWidth() & (atlas->GetWidth() - 1)) == 0); // power of two
	CHECK(atlas->GetSpecification().Filter == TextureFilter::Linear);

	// The built-in font is shared.
	const Ref<Font> defaultFont = Font::GetDefault();
	REQUIRE(defaultFont);
	CHECK(defaultFont == Font::GetDefault());
	CHECK(defaultFont->GetAtlasTexture() != nullptr);
	CHECK(defaultFont->GetName() == "Roboto-Medium");
}

TEST_CASE("The built-in font gets its atlas once a renderer runs", "[renderer][font]")
{
	// Made for measuring text, as the editor does before there is any graphics.
	Font::ReleaseDefault();
	const Ref<Font> measuring = Font::GetDefault();
	REQUIRE(measuring);
	CHECK(measuring->GetAtlasTexture() == nullptr);
	CHECK(Font::GetDefault() == measuring);

	GraphicsFixture fixture;
	const Ref<Font> drawing = Font::GetDefault();
	REQUIRE(drawing);
	CHECK(drawing->GetAtlasTexture() != nullptr);
	CHECK(Font::GetDefault() == drawing);
	CHECK(measuring->GetGlyph(U'H').Advance == drawing->GetGlyph(U'H').Advance);
}

TEST_CASE_METHOD(GraphicsFixture, "Text is drawn where the layout puts it", "[renderer][font][text]")
{
	TestCanvas canvas(128);
	const Ref<Font> font = Font::GetDefault();
	const float fontSize = 32.0f;
	const glm::vec2 size = font->MeasureString("Hxg") * fontSize;

	SECTION("left aligned text starts at the origin and is vertically centered on it")
	{
		const glm::vec2 origin = { -40.0f, 10.0f };
		const InkBounds ink = FindInk(RenderText(canvas, "Hxg", fontSize, "Text-Left", TextParams(), origin));

		REQUIRE(ink.PixelCount > 100);
		CHECK(ink.Left >= origin.x - 1.0f);
		CHECK(ink.Left <= origin.x + 6.0f);
		CHECK(ink.Right <= origin.x + size.x + 1.0f);
		CHECK(ink.Right >= origin.x + size.x - 6.0f);

		// The line box is one em tall and centered on the origin; ink stays inside it.
		CHECK(ink.Top <= origin.y + fontSize * 0.5f);
		CHECK(ink.Bottom >= origin.y - fontSize * 0.5f);
		// 'H' reaches up to the cap height and 'g' below the baseline.
		CHECK(ink.GetHeight() > fontSize * 0.6f);
	}

	SECTION("centered text straddles the origin")
	{
		TextParams params;
		params.Alignment = TextAlignment::Center;
		const InkBounds ink = FindInk(RenderText(canvas, "Hxg", fontSize, "Text-Center", params));

		REQUIRE(ink.PixelCount > 100);
		CHECK(std::abs(ink.GetCenter().x) <= 2.0f);
		CHECK(ink.GetWidth() == Approx(size.x).margin(8.0));
	}

	SECTION("right aligned text ends at the origin")
	{
		TextParams params;
		params.Alignment = TextAlignment::Right;
		const InkBounds ink = FindInk(RenderText(canvas, "Hxg", fontSize, "Text-Right", params, { 50.0f, 0.0f }));

		REQUIRE(ink.PixelCount > 100);
		CHECK(ink.Right <= 51.0f);
		CHECK(ink.Right >= 44.0f);
		CHECK(ink.Left >= 50.0f - size.x - 1.0f);
	}

	SECTION("the transform scales and rotates the text")
	{
		// Rotated by 90 degrees the line runs upwards.
		canvas.Clear();
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawString("Hxg", font, MakeTransform({ 0.0f, -30.0f, 0.0f }, { fontSize, fontSize }, 90.0f));
		Renderer2D::EndScene();

		const InkBounds ink = FindInk(canvas.Capture("Text-Rotated"));
		REQUIRE(ink.PixelCount > 100);
		CHECK(ink.GetHeight() == Approx(size.x).margin(8.0));
		CHECK(ink.GetWidth() <= fontSize);
		CHECK(ink.Bottom >= -31.0f);
		CHECK(std::abs(ink.GetCenter().x) <= fontSize * 0.5f);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Text lines stack downwards", "[renderer][font][text]")
{
	TestCanvas canvas(128);
	const Ref<Font> font = Font::GetDefault();
	const float fontSize = 32.0f;

	const InkBounds single = FindInk(RenderText(canvas, "H", fontSize, "Text-OneLine"));
	const InkBounds twoLines = FindInk(RenderText(canvas, "H\nH", fontSize, "Text-TwoLines"));

	REQUIRE(single.PixelCount > 50);
	REQUIRE(twoLines.PixelCount > 100);

	// The second line adds one line height to the extent of the ink.
	CHECK(twoLines.GetHeight() == Approx(single.GetHeight() + font->GetLineHeight() * fontSize).margin(2.0));
	CHECK(twoLines.GetWidth() == Approx(single.GetWidth()).margin(1.0));
	CHECK(twoLines.PixelCount == Approx((double)single.PixelCount * 2.0).epsilon(0.1));

	// Both blocks are centered on the origin, so the two-line block reaches higher and lower.
	CHECK(twoLines.Top > single.Top + 10.0f);
	CHECK(twoLines.Bottom < single.Bottom - 10.0f);

	// Extra line spacing moves the lines further apart.
	TextParams spaced;
	spaced.LineSpacing = 0.5f;
	const InkBounds spacedLines = FindInk(RenderText(canvas, "H\nH", fontSize, "Text-TwoLinesSpaced", spaced));
	CHECK(spacedLines.GetHeight() == Approx(twoLines.GetHeight() + 0.5f * fontSize).margin(2.0));
}

TEST_CASE_METHOD(GraphicsFixture, "Text is tinted and blended like other primitives", "[renderer][font][text]")
{
	TestCanvas canvas(128);
	const Ref<Font> font = Font::GetDefault();
	const float fontSize = 96.0f;

	// The middle of the stem of a large 'I' is solidly covered.
	TextParams params;
	params.Alignment = TextAlignment::Center;
	const TextLayout layout = font->Layout("I", { 0.0f, 0.0f, TextAlignment::Center });
	REQUIRE(layout.Glyphs.size() == 1);
	const glm::vec2 stem = GetGlyphCenter(layout.Glyphs[0]) * fontSize;

	SECTION("opaque color")
	{
		params.Color = { 1.0f, 0.5f, 0.0f, 1.0f };
		const Image image = RenderText(canvas, "I", fontSize, "Text-Color", params);
		CHECK_PIXEL(image, stem.x, stem.y, 255, 128, 0, 255);
		// Nothing far away from the glyph.
		CHECK_PIXEL(image, stem.x + 40.0f, stem.y, 0, 0, 0, 255);
		CHECK_PIXEL(image, stem.x - 40.0f, stem.y, 0, 0, 0, 255);
	}

	SECTION("translucent color over a background")
	{
		params.Color = { 1.0f, 0.0f, 0.0f, 0.5f };

		canvas.Clear({ 0.0f, 0.0f, 1.0f, 1.0f });
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::DrawString("I", font, MakeTransform({ 0.0f, 0.0f, 0.0f }, { fontSize, fontSize }), params);
		Renderer2D::EndScene();

		const Image image = canvas.Capture("Text-Translucent");
		CHECK_PIXEL(image, stem.x, stem.y, 128, 0, 128, 255);
		CHECK_PIXEL(image, stem.x + 40.0f, stem.y, 0, 0, 255, 255);
	}

	SECTION("sorting")
	{
		const glm::vec4 green = { 0.0f, 1.0f, 0.0f, 1.0f };

		canvas.Clear();
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::SetSorting(0, 1);
		Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), { 100.0f, 100.0f }, green);
		Renderer2D::SetSorting(0, 0);
		Renderer2D::DrawString("I", font, MakeTransform({ 0.0f, 0.0f, 0.0f }, { fontSize, fontSize }), params);
		Renderer2D::EndScene();

		// The quad was submitted first but sorts above the text.
		const Image hidden = canvas.Capture("Text-SortedBelow");
		CHECK_PIXEL(hidden, stem.x, stem.y, 0, 255, 0, 255);

		canvas.Clear();
		Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
		Renderer2D::SetSorting(0, 2);
		Renderer2D::DrawString("I", font, MakeTransform({ 0.0f, 0.0f, 0.0f }, { fontSize, fontSize }), params);
		Renderer2D::SetSorting(0, 1);
		Renderer2D::DrawQuad(glm::vec2(0.0f, 0.0f), { 100.0f, 100.0f }, green);
		Renderer2D::EndScene();

		const Image visible = canvas.Capture("Text-SortedAbove");
		CHECK_PIXEL(visible, stem.x, stem.y, 255, 255, 255, 255);
		CHECK_PIXEL(visible, stem.x + 40.0f, stem.y, 0, 255, 0, 255);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Text stays sharp at any size", "[renderer][font][text]")
{
	const Ref<Font> font = Font::GetDefault();

	TextParams params;
	params.Alignment = TextAlignment::Center;

	const TextLayout layout = font->Layout("I", { 0.0f, 0.0f, TextAlignment::Center });
	REQUIRE(layout.Glyphs.size() == 1);

	// Count the pixels along a horizontal cut through the stem of an 'I'.
	auto scanStem = [&](TestCanvas& canvas, float fontSize, const std::string& name, int& solid, int& partial)
	{
		const Image image = RenderText(canvas, "I", fontSize, name, params);
		const glm::vec2 stem = GetGlyphCenter(layout.Glyphs[0]) * fontSize;
		const glm::ivec2 center = canvas.WorldToPixel(stem.x, stem.y);

		solid = 0;
		partial = 0;
		for (uint32_t x = 0; x < image.GetWidth(); x++)
		{
			const uint8_t coverage = image.GetPixel(x, (uint32_t)center.y).r;
			if (coverage >= 250)
				solid++;
			else if (coverage > 5)
				partial++;
		}
	};

	SECTION("far larger than the atlas resolution")
	{
		TestCanvas canvas(256);
		int solid = 0, partial = 0;
		scanStem(canvas, 240.0f, "Text-Huge", solid, partial);

		// A crisp edge on either side: a wide solid core and only a pixel or two of transition.
		CHECK(solid >= 20);
		CHECK(partial <= 6);
	}

	SECTION("at the atlas resolution")
	{
		TestCanvas canvas(128);
		int solid = 0, partial = 0;
		scanStem(canvas, 48.0f, "Text-Native", solid, partial);

		CHECK(solid >= 2);
		CHECK(partial <= 6);
	}

	SECTION("small text is still legible")
	{
		TestCanvas canvas(64);
		const InkBounds ink = FindInk(RenderText(canvas, "Strata", 12.0f, "Text-Small", params));

		REQUIRE(ink.PixelCount > 20);
		CHECK(ink.GetWidth() == Approx(font->MeasureString("Strata").x * 12.0f).margin(4.0));
		CHECK(ink.GetHeight() <= 12.0f);
	}
}

TEST_CASE_METHOD(GraphicsFixture, "Text batches into a single draw call", "[renderer][font][text]")
{
	TestCanvas canvas(128);
	const Ref<Font> font = Font::GetDefault();

	Renderer2D::ResetStats();
	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawString("Hello World", font, MakeTransform({ -60.0f, 0.0f, 0.0f }, { 20.0f, 20.0f }));
	Renderer2D::EndScene();

	// Ten visible characters; the space produces no quad.
	CHECK(Renderer2D::GetStats().QuadCount == 10);
	CHECK(Renderer2D::GetStats().DrawCalls == 1);

	// Nothing to draw.
	Renderer2D::ResetStats();
	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawString("", font, glm::mat4(1.0f));
	Renderer2D::DrawString("   \n\t ", font, glm::mat4(1.0f));
	Renderer2D::DrawString("ignored", nullptr, glm::mat4(1.0f));
	Renderer2D::EndScene();

	CHECK(Renderer2D::GetStats().QuadCount == 0);
	CHECK(Renderer2D::GetStats().DrawCalls == 0);
}

TEST_CASE_METHOD(GraphicsFixture, "Characters outside the font are drawn as question marks", "[renderer][font][text]")
{
	TestCanvas canvas(64);

	// A CJK ideograph, an emoji and an invalid byte.
	const Image fallback = RenderText(canvas, "\xE4\xB8\xAD\xF0\x9F\x98\x80\xFF", 20.0f, "Text-Fallback");
	const Image expected = RenderText(canvas, "???", 20.0f, "Text-QuestionMarks");

	CHECK(FindInk(expected).PixelCount > 30);
	CHECK(Image::Compare(fallback, expected).Match);

	// Accented Latin characters are real glyphs, not fallbacks.
	const Image accented = RenderText(canvas, "\xC3\xA9\xC3\xBC\xC3\xB1", 20.0f, "Text-Accented");
	CHECK_FALSE(Image::Compare(accented, expected).Match);
	CHECK(FindInk(accented).PixelCount > 30);
}

TEST_CASE("Fonts created without a renderer cannot be drawn", "[renderer][font][text]")
{
	// Loaded before any GPU device exists, so there is no atlas texture.
	const Ref<Font> font = LoadTestFont();

	GraphicsFixture graphics;
	TestCanvas canvas(64);

	Renderer2D::ResetStats();
	Renderer2D::BeginScene(canvas.GetFramebuffer(), canvas.GetViewProjection());
	Renderer2D::DrawString("Text", font, MakeTransform({ 0.0f, 0.0f, 0.0f }, { 16.0f, 16.0f }));
	Renderer2D::EndScene();

	CHECK(Renderer2D::GetStats().QuadCount == 0);
	CHECK(FindInk(canvas.Capture("Text-NoAtlas")).PixelCount == 0);
}
