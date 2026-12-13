#include "stpch.h"
#include "Strata/Renderer/Image.h"

#include "Strata/Core/FileSystem.h"

#include <stb_image.h>
#include <stb_image_write.h>

namespace Strata {

	namespace {

		constexpr uint32_t c_Channels = 4;
		// Refuse absurd dimensions from corrupt or hostile files before allocating for them.
		constexpr int c_MaxDimension = 16384;

		void WriteToBuffer(void* context, void* data, int size)
		{
			std::vector<uint8_t>& output = *(std::vector<uint8_t>*)context;
			const uint8_t* bytes = (const uint8_t*)data;
			output.insert(output.end(), bytes, bytes + size);
		}

		// Decodes an image file held in memory. Returns an invalid image and says what is
		// wrong with the data in @p problem.
		Image DecodeImage(std::span<const uint8_t> encoded, std::string& problem)
		{
			if (encoded.empty())
			{
				problem = "there is no data";
				return {};
			}

			if (encoded.size() > (size_t)std::numeric_limits<int>::max())
			{
				problem = "there is too much data";
				return {};
			}

			int width = 0, height = 0, channels = 0;
			if (!stbi_info_from_memory(encoded.data(), (int)encoded.size(), &width, &height, &channels))
			{
				problem = stbi_failure_reason();
				return {};
			}

			if (width <= 0 || height <= 0 || width > c_MaxDimension || height > c_MaxDimension)
			{
				problem = fmt::format("a size of {0}x{1} pixels is not supported", width, height);
				return {};
			}

			stbi_uc* data = stbi_load_from_memory(encoded.data(), (int)encoded.size(), &width, &height, &channels, (int)c_Channels);
			if (!data)
			{
				problem = stbi_failure_reason();
				return {};
			}

			Image image((uint32_t)width, (uint32_t)height, std::span<const uint8_t>(data, (size_t)width * height * c_Channels));
			stbi_image_free(data);
			return image;
		}

	}

	Image::Image(uint32_t width, uint32_t height)
		: m_Width(width), m_Height(height), m_Pixels((size_t)width * height * c_Channels, 0)
	{
	}

	Image::Image(uint32_t width, uint32_t height, std::span<const uint8_t> pixels)
		: m_Width(width), m_Height(height)
	{
		const size_t expectedSize = (size_t)width * height * c_Channels;
		ST_CORE_VERIFY(pixels.size() == expectedSize, "Image data is {0} bytes but {1}x{2} RGBA needs {3}", pixels.size(), width, height, expectedSize);
		if (pixels.size() != expectedSize)
		{
			m_Width = 0;
			m_Height = 0;
			return;
		}

		m_Pixels.assign(pixels.begin(), pixels.end());
	}

	Image Image::Decode(std::span<const uint8_t> encoded, std::string_view name)
	{
		ST_PROFILE_FUNCTION();

		std::string problem;
		Image image = DecodeImage(encoded, problem);
		if (!image)
		{
			if (name.empty())
				ST_CORE_ERROR("Could not decode an image: {0}", problem);
			else
				ST_CORE_ERROR("Could not decode the image '{0}': {1}", name, problem);
		}

		return image;
	}

	Image Image::Load(const std::filesystem::path& filepath)
	{
		const std::optional<Buffer> file = FileSystem::ReadFileBinary(filepath);
		if (!file)
		{
			ST_CORE_ERROR("Could not read the image file '{0}'", filepath);
			return {};
		}

		return Decode(file->AsSpan(), FileSystem::ToString(filepath));
	}

	Buffer Image::EncodePNG() const
	{
		if (!IsValid())
			return {};

		std::vector<uint8_t> output;
		const int stride = (int)(m_Width * c_Channels);
		if (!stbi_write_png_to_func(WriteToBuffer, &output, (int)m_Width, (int)m_Height, (int)c_Channels, m_Pixels.data(), stride))
		{
			ST_CORE_ERROR("Could not encode a {0}x{1} image as PNG", m_Width, m_Height);
			return {};
		}

		return Buffer::Copy(output.data(), output.size());
	}

	bool Image::SavePNG(const std::filesystem::path& filepath) const
	{
		const Buffer png = EncodePNG();
		if (!png)
			return false;

		return FileSystem::WriteFileBinary(filepath, png.AsSpan());
	}

	glm::u8vec4 Image::GetPixel(uint32_t x, uint32_t y) const
	{
		ST_CORE_VERIFY(x < m_Width && y < m_Height, "Pixel ({0}, {1}) is outside the {2}x{3} image", x, y, m_Width, m_Height);
		if (x >= m_Width || y >= m_Height)
			return { 0, 0, 0, 0 };

		const uint8_t* pixel = &m_Pixels[((size_t)y * m_Width + x) * c_Channels];
		return { pixel[0], pixel[1], pixel[2], pixel[3] };
	}

	void Image::SetPixel(uint32_t x, uint32_t y, const glm::u8vec4& color)
	{
		ST_CORE_VERIFY(x < m_Width && y < m_Height, "Pixel ({0}, {1}) is outside the {2}x{3} image", x, y, m_Width, m_Height);
		if (x >= m_Width || y >= m_Height)
			return;

		uint8_t* pixel = &m_Pixels[((size_t)y * m_Width + x) * c_Channels];
		pixel[0] = color.r;
		pixel[1] = color.g;
		pixel[2] = color.b;
		pixel[3] = color.a;
	}

	void Image::Fill(const glm::u8vec4& color)
	{
		for (size_t i = 0; i < m_Pixels.size(); i += c_Channels)
		{
			m_Pixels[i + 0] = color.r;
			m_Pixels[i + 1] = color.g;
			m_Pixels[i + 2] = color.b;
			m_Pixels[i + 3] = color.a;
		}
	}

	void Image::PremultiplyAlpha()
	{
		for (size_t i = 0; i < m_Pixels.size(); i += c_Channels)
		{
			const uint32_t alpha = m_Pixels[i + 3];
			if (alpha == 255)
				continue;

			// Rounded division by 255.
			for (size_t channel = 0; channel < 3; channel++)
				m_Pixels[i + channel] = (uint8_t)((m_Pixels[i + channel] * alpha + 127) / 255);
		}
	}

	void Image::FlipVertically()
	{
		const size_t rowSize = (size_t)m_Width * c_Channels;
		for (uint32_t y = 0; y < m_Height / 2; y++)
		{
			uint8_t* top = &m_Pixels[(size_t)y * rowSize];
			uint8_t* bottom = &m_Pixels[(size_t)(m_Height - 1 - y) * rowSize];
			std::swap_ranges(top, top + rowSize, bottom);
		}
	}

	ImageComparison Image::Compare(const Image& a, const Image& b, uint32_t tolerance)
	{
		ImageComparison result;

		if (a.m_Width != b.m_Width || a.m_Height != b.m_Height)
		{
			result.DifferentPixels = std::max<uint64_t>((uint64_t)a.m_Width * a.m_Height, (uint64_t)b.m_Width * b.m_Height);
			return result;
		}

		result.MaxDifference = 0;
		for (size_t i = 0; i < a.m_Pixels.size(); i += c_Channels)
		{
			bool different = false;
			for (size_t channel = 0; channel < c_Channels; channel++)
			{
				const uint32_t difference = (uint32_t)std::abs((int)a.m_Pixels[i + channel] - (int)b.m_Pixels[i + channel]);
				result.MaxDifference = std::max(result.MaxDifference, difference);
				different |= difference > tolerance;
			}

			if (different)
				result.DifferentPixels++;
		}

		result.Match = result.DifferentPixels == 0;
		return result;
	}

}
