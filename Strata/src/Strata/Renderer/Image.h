#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Core/Buffer.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace Strata {

	/// Result of comparing two images pixel by pixel.
	struct ImageComparison
	{
		/// False when the images differ in size or any channel differs by more than the tolerance.
		bool Match = false;
		/// Largest absolute difference found in any channel (0-255). 255 when the sizes differ.
		uint32_t MaxDifference = 255;
		/// Number of pixels with at least one channel outside the tolerance.
		uint64_t DifferentPixels = 0;
	};

	/// 8-bit RGBA image held in main memory. Row 0 is the top of the image.
	///
	/// Images are what the engine decodes texture files into and what framebuffer read-backs
	/// return; tests and tools use them to inspect and compare rendered output.
	class Image
	{
	public:
		Image() = default;
		/// Creates a transparent black image.
		Image(uint32_t width, uint32_t height);
		/// Creates an image from tightly packed RGBA pixels (width * height * 4 bytes).
		Image(uint32_t width, uint32_t height, std::span<const uint8_t> pixels);

		/// Decodes a PNG, JPEG, BMP, TGA or GIF file held in memory. Returns an invalid image
		/// and logs an error when the data cannot be decoded. @p name says where the data
		/// came from and only appears in that error.
		static Image Decode(std::span<const uint8_t> encoded, std::string_view name = {});
		/// Reads and decodes an image file from disk. Returns an invalid image and logs an
		/// error when the file cannot be read or decoded.
		static Image Load(const std::filesystem::path& filepath);

		/// Encodes the image as PNG. Returns an empty buffer for an invalid image, and after
		/// logging an error when the encoder fails.
		Buffer EncodePNG() const;
		/// Writes the image to disk as PNG.
		bool SavePNG(const std::filesystem::path& filepath) const;

		/// False for an image without pixels: one made empty, of size zero, or one that could not
		/// be decoded.
		bool IsValid() const { return m_Width > 0 && m_Height > 0; }
		/// The same as IsValid.
		explicit operator bool() const { return IsValid(); }

		/// Width in pixels. 0 for an invalid image.
		uint32_t GetWidth() const { return m_Width; }
		/// Height in pixels. 0 for an invalid image.
		uint32_t GetHeight() const { return m_Height; }

		/// The pixels, row by row from the top, 4 bytes each in RGBA order. An invalid image has
		/// none to point to.
		uint8_t* GetData() { return m_Pixels.data(); }
		/// The same, for reading.
		const uint8_t* GetData() const { return m_Pixels.data(); }
		/// Size of the pixel data in bytes.
		size_t GetDataSize() const { return m_Pixels.size(); }
		/// The pixels as GetData lays them out, GetDataSize bytes.
		std::span<const uint8_t> AsSpan() const { return m_Pixels; }

		/// Color of the pixel at (@p x, @p y). The coordinates must be inside the image.
		glm::u8vec4 GetPixel(uint32_t x, uint32_t y) const;
		/// Sets the pixel at (@p x, @p y) to @p color. Coordinates outside the image are a mistake
		/// of the caller.
		void SetPixel(uint32_t x, uint32_t y, const glm::u8vec4& color);
		/// Sets every pixel to @p color.
		void Fill(const glm::u8vec4& color);

		/// Multiplies the color channels by alpha, which is the form textures are filtered
		/// and blended in.
		void PremultiplyAlpha();
		/// Reverses the order of the rows, so that the top becomes the bottom.
		void FlipVertically();

		/// Compares two images. @p tolerance is the largest per-channel difference (0-255)
		/// that still counts as equal; GPUs may round blended colors differently.
		static ImageComparison Compare(const Image& a, const Image& b, uint32_t tolerance = 0);
	private:
		uint32_t m_Width = 0;
		uint32_t m_Height = 0;
		std::vector<uint8_t> m_Pixels;
	};

}
