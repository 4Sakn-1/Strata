#include "TestUtils.h"

#include <Strata/Core/FileSystem.h>
#include <Strata/Renderer/Image.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <vector>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// A 4x3 image in which every pixel has a different color.
	Image CreateGradient()
	{
		Image image(4, 3);
		for (uint32_t y = 0; y < image.GetHeight(); y++)
		{
			for (uint32_t x = 0; x < image.GetWidth(); x++)
				image.SetPixel(x, y, { (uint8_t)(x * 60), (uint8_t)(y * 100), (uint8_t)(x * 10 + y), (uint8_t)(255 - x * 40) });
		}
		return image;
	}

}

TEST_CASE("Image starts out invalid", "[renderer][image]")
{
	const Image image;
	CHECK_FALSE(image.IsValid());
	CHECK_FALSE((bool)image);
	CHECK(image.GetWidth() == 0);
	CHECK(image.GetHeight() == 0);
	CHECK(image.GetDataSize() == 0);
	CHECK(image.AsSpan().empty());

	// There is nothing to encode.
	CHECK_FALSE((bool)image.EncodePNG());
}

TEST_CASE("Image creates transparent black pixels", "[renderer][image]")
{
	const Image image(3, 2);
	REQUIRE(image.IsValid());
	CHECK(image.GetWidth() == 3);
	CHECK(image.GetHeight() == 2);
	CHECK(image.GetDataSize() == 3 * 2 * 4);

	for (uint32_t y = 0; y < 2; y++)
	{
		for (uint32_t x = 0; x < 3; x++)
			CHECK(image.GetPixel(x, y) == glm::u8vec4(0, 0, 0, 0));
	}
}

TEST_CASE("Image stores pixels row by row from the top", "[renderer][image]")
{
	const std::vector<uint8_t> pixels = {
		1, 2, 3, 4,      5, 6, 7, 8,
		9, 10, 11, 12,   13, 14, 15, 16
	};

	Image image(2, 2, pixels);
	REQUIRE(image.IsValid());
	CHECK(image.GetPixel(0, 0) == glm::u8vec4(1, 2, 3, 4));
	CHECK(image.GetPixel(1, 0) == glm::u8vec4(5, 6, 7, 8));
	CHECK(image.GetPixel(0, 1) == glm::u8vec4(9, 10, 11, 12));
	CHECK(image.GetPixel(1, 1) == glm::u8vec4(13, 14, 15, 16));

	image.SetPixel(1, 0, { 50, 60, 70, 80 });
	CHECK(image.GetPixel(1, 0) == glm::u8vec4(50, 60, 70, 80));
	CHECK(image.GetData()[4] == 50);
	CHECK(image.GetPixel(0, 0) == glm::u8vec4(1, 2, 3, 4));

	image.Fill({ 9, 8, 7, 6 });
	CHECK(image.GetPixel(0, 0) == glm::u8vec4(9, 8, 7, 6));
	CHECK(image.GetPixel(1, 1) == glm::u8vec4(9, 8, 7, 6));
}

TEST_CASE("Image rejects misuse", "[renderer][image]")
{
	Image image(2, 2);

	CHECK_THROWS_AS(image.GetPixel(2, 0), AssertionException);
	CHECK_THROWS_AS(image.GetPixel(0, 2), AssertionException);
	CHECK_THROWS_AS(image.SetPixel(5, 5, { 1, 1, 1, 1 }), AssertionException);

	// Pixel data that does not match the size.
	const std::vector<uint8_t> tooShort(15, 0);
	CHECK_THROWS_AS(Image(2, 2, tooShort), AssertionException);
}

TEST_CASE("Image round-trips through PNG without loss", "[renderer][image]")
{
	const Image original = CreateGradient();

	const Buffer encoded = original.EncodePNG();
	REQUIRE((bool)encoded);
	REQUIRE(encoded.Size() > 8);

	// PNG signature.
	const uint8_t signature[] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
	CHECK(std::equal(std::begin(signature), std::end(signature), encoded.As<uint8_t>()));

	const Image decoded = Image::Decode(encoded.AsSpan());
	REQUIRE(decoded.IsValid());
	CHECK(decoded.GetWidth() == original.GetWidth());
	CHECK(decoded.GetHeight() == original.GetHeight());

	const ImageComparison comparison = Image::Compare(original, decoded);
	CHECK(comparison.Match);
	CHECK(comparison.MaxDifference == 0);
	CHECK(comparison.DifferentPixels == 0);
}

TEST_CASE("Image saves and loads files", "[renderer][image]")
{
	const std::filesystem::path directory = CreateCleanDirectory("ImageTests");
	const Image original = CreateGradient();

	SECTION("ASCII path")
	{
		const std::filesystem::path filepath = directory / "gradient.png";
		REQUIRE(original.SavePNG(filepath));
		REQUIRE(std::filesystem::exists(filepath));

		const Image loaded = Image::Load(filepath);
		REQUIRE(loaded.IsValid());
		CHECK(Image::Compare(original, loaded).Match);
	}

	SECTION("non-ASCII path in a directory that does not exist yet")
	{
		const std::filesystem::path filepath = directory / FileSystem::ToPath("gr\xC3\xB6\xC3\x9F" "e/\xE7\x94\xBB\xE5\x83\x8F.png");
		REQUIRE(original.SavePNG(filepath));

		const Image loaded = Image::Load(filepath);
		REQUIRE(loaded.IsValid());
		CHECK(Image::Compare(original, loaded).Match);
	}

	SECTION("an invalid image is not written")
	{
		const std::filesystem::path filepath = directory / "invalid.png";
		CHECK_FALSE(Image().SavePNG(filepath));
		CHECK_FALSE(std::filesystem::exists(filepath));
	}
}

TEST_CASE("Image reports files it cannot load", "[renderer][image]")
{
	const std::filesystem::path directory = CreateCleanDirectory("ImageTestsBroken");

	SECTION("missing file")
	{
		const ScopedErrorCounter errors;
		CHECK_FALSE(Image::Load(directory / "does-not-exist.png").IsValid());
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("no data")
	{
		const ScopedErrorCounter errors;
		CHECK_FALSE(Image::Decode({}).IsValid());
		CHECK(errors.GetErrorCount() == 1);

		CHECK_FALSE(Image::Decode({}, "Textures/Empty.png").IsValid());
		CHECK(errors.GetErrorCount() == 2);
	}

	SECTION("data that is not an image")
	{
		const std::string text = "This is definitely not an image file.";
		const ScopedErrorCounter errors;
		CHECK_FALSE(Image::Decode({ (const uint8_t*)text.data(), text.size() }).IsValid());
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("a truncated PNG")
	{
		const Buffer encoded = CreateGradient().EncodePNG();
		REQUIRE(encoded.Size() > 40);

		// Keep the header, which still describes a valid 4x3 image, but cut off the pixels.
		const ScopedErrorCounter errors;
		CHECK_FALSE(Image::Decode(encoded.AsSpan().subspan(0, 40)).IsValid());
		CHECK(errors.GetErrorCount() == 1);
	}

	SECTION("a file with garbage in it")
	{
		const std::filesystem::path filepath = directory / "garbage.png";
		const std::vector<uint8_t> garbage(256, 0xAB);
		REQUIRE(FileSystem::WriteFileBinary(filepath, garbage));

		const ScopedErrorCounter errors;
		CHECK_FALSE(Image::Load(filepath).IsValid());
		CHECK(errors.GetErrorCount() == 1);
	}
}

TEST_CASE("Image decodes other formats and channel layouts as RGBA", "[renderer][image]")
{
	// A 2x1 uncompressed 24-bit BMP: one blue and one red pixel (BMP stores BGR).
	const std::vector<uint8_t> bmp = {
		'B', 'M', 62, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,         // file header
		40, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0, 1, 0, 24, 0,       // info header: 2x1, 24 bpp
		0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		255, 0, 0,   0, 0, 255,   0, 0                          // pixels + row padding
	};

	const Image image = Image::Decode(bmp);
	REQUIRE(image.IsValid());
	REQUIRE(image.GetWidth() == 2);
	REQUIRE(image.GetHeight() == 1);

	// Formats without an alpha channel decode as opaque.
	CHECK(image.GetPixel(0, 0) == glm::u8vec4(0, 0, 255, 255));
	CHECK(image.GetPixel(1, 0) == glm::u8vec4(255, 0, 0, 255));
}

TEST_CASE("Image::PremultiplyAlpha scales color by alpha", "[renderer][image]")
{
	Image image(4, 1);
	image.SetPixel(0, 0, { 255, 128, 64, 255 }); // opaque: unchanged
	image.SetPixel(1, 0, { 255, 128, 64, 0 });   // transparent: color disappears
	image.SetPixel(2, 0, { 255, 200, 100, 128 });
	image.SetPixel(3, 0, { 255, 255, 255, 1 });

	image.PremultiplyAlpha();

	CHECK(image.GetPixel(0, 0) == glm::u8vec4(255, 128, 64, 255));
	CHECK(image.GetPixel(1, 0) == glm::u8vec4(0, 0, 0, 0));
	// Rounded: 255 * 128 / 255 = 128, 200 * 128 / 255 = 100.39, 100 * 128 / 255 = 50.2.
	CHECK(image.GetPixel(2, 0) == glm::u8vec4(128, 100, 50, 128));
	CHECK(image.GetPixel(3, 0) == glm::u8vec4(1, 1, 1, 1));
}

TEST_CASE("Image::FlipVertically reverses the rows", "[renderer][image]")
{
	SECTION("odd number of rows")
	{
		Image image = CreateGradient();
		const Image original = image;

		image.FlipVertically();
		for (uint32_t y = 0; y < image.GetHeight(); y++)
		{
			for (uint32_t x = 0; x < image.GetWidth(); x++)
				CHECK(image.GetPixel(x, y) == original.GetPixel(x, image.GetHeight() - 1 - y));
		}

		// Flipping twice restores the image.
		image.FlipVertically();
		CHECK(Image::Compare(image, original).Match);
	}

	SECTION("a single row stays as it is")
	{
		Image image(2, 1);
		image.SetPixel(0, 0, { 1, 2, 3, 4 });
		image.FlipVertically();
		CHECK(image.GetPixel(0, 0) == glm::u8vec4(1, 2, 3, 4));
	}
}

TEST_CASE("Image::Compare reports how images differ", "[renderer][image]")
{
	const Image reference = CreateGradient();

	SECTION("identical images match")
	{
		const ImageComparison comparison = Image::Compare(reference, reference);
		CHECK(comparison.Match);
		CHECK(comparison.MaxDifference == 0);
		CHECK(comparison.DifferentPixels == 0);
	}

	SECTION("differences are counted per pixel")
	{
		Image changed = reference;
		glm::u8vec4 pixel = changed.GetPixel(1, 1);
		pixel.r = (uint8_t)(pixel.r + 3);
		pixel.b = (uint8_t)(pixel.b + 7);
		changed.SetPixel(1, 1, pixel);

		glm::u8vec4 other = changed.GetPixel(3, 2);
		other.a = (uint8_t)(other.a - 2);
		changed.SetPixel(3, 2, other);

		const ImageComparison exact = Image::Compare(reference, changed);
		CHECK_FALSE(exact.Match);
		CHECK(exact.MaxDifference == 7);
		CHECK(exact.DifferentPixels == 2);

		// With a tolerance only the pixel that exceeds it counts.
		const ImageComparison tolerant = Image::Compare(reference, changed, 2);
		CHECK_FALSE(tolerant.Match);
		CHECK(tolerant.MaxDifference == 7);
		CHECK(tolerant.DifferentPixels == 1);

		const ImageComparison lenient = Image::Compare(reference, changed, 7);
		CHECK(lenient.Match);
		CHECK(lenient.MaxDifference == 7);
		CHECK(lenient.DifferentPixels == 0);
	}

	SECTION("images of different sizes never match")
	{
		const ImageComparison comparison = Image::Compare(reference, Image(4, 4), 255);
		CHECK_FALSE(comparison.Match);
		CHECK(comparison.MaxDifference == 255);
		CHECK(comparison.DifferentPixels == 16);

		CHECK_FALSE(Image::Compare(reference, Image()).Match);
	}

	SECTION("two invalid images are equal")
	{
		CHECK(Image::Compare(Image(), Image()).Match);
	}
}
