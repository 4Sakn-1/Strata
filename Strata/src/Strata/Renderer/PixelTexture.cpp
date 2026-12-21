#include "stpch.h"
#include "Strata/Renderer/PixelTexture.h"

#include "Strata/Renderer/GraphicsContext.h"
#include "Strata/Renderer/Renderer.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace Strata {

	namespace {

		// Pixels are read and written as 32-bit numbers whose lowest byte is the first in memory.
		static_assert(std::endian::native == std::endian::little, "PixelTexture expects a little-endian CPU");

		// One staging texture for each frame the GPU may still be reading from, and one to write.
		constexpr size_t c_MaxStagingTextures = GraphicsContext::MaxFramesInFlight + 1;

		uint8_t ToChannel(float value)
		{
			return (uint8_t)std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f);
		}

	}

	Ref<PixelTexture> PixelTexture::Create(const TextureSpecification& specification)
	{
		const uint32_t maxSize = Texture2D::GetMaxSize();
		if (specification.Width == 0 || specification.Height == 0 || specification.Width > maxSize || specification.Height > maxSize)
		{
			ST_CORE_ERROR("Cannot create the pixel texture '{0}': unsupported size {1}x{2}, which has to be from 1x1 to {3}x{3}",
				specification.DebugName, specification.Width, specification.Height, maxSize);
			return nullptr;
		}

		const bool onDevice = Renderer::IsInitialized();
		Ref<PixelTexture> texture = CreateRef<PixelTexture>(specification, onDevice);
		if (onDevice && !texture->GetHandle())
			return nullptr;

		return texture;
	}

	uint32_t PixelTexture::ToPixel(const glm::vec4& color)
	{
		return ToPixel(ToChannel(color.r), ToChannel(color.g), ToChannel(color.b), ToChannel(color.a));
	}

	uint32_t PixelTexture::Premultiply(uint32_t pixel)
	{
		const uint32_t alpha = pixel >> 24;
		if (alpha == 255)
			return pixel;
		if (alpha == 0)
			return 0;

		// Rounded division by 255, as Image::PremultiplyAlpha does it.
		const uint32_t red = ((pixel & 0xFF) * alpha + 127) / 255;
		const uint32_t green = (((pixel >> 8) & 0xFF) * alpha + 127) / 255;
		const uint32_t blue = (((pixel >> 16) & 0xFF) * alpha + 127) / 255;
		return red | (green << 8) | (blue << 16) | (alpha << 24);
	}

	PixelTexture::PixelTexture(const TextureSpecification& specification, bool onDevice)
		: Texture2D(specification, onDevice), m_Pixels((size_t)specification.Width * specification.Height, 0)
	{
		ST_PROFILE_FUNCTION();

		m_ChangedBands.resize((specification.Height + BandHeight - 1) / BandHeight);

		// The pixels start out transparent, and so does the GPU texture, through the upload of
		// a texture that is made once rather than through the staging textures of the changes.
		if (GetHandle())
			Texture2D::SetData({ reinterpret_cast<const uint8_t*>(m_Pixels.data()), m_Pixels.size() * sizeof(uint32_t) });
	}

	PixelTexture::~PixelTexture()
	{
		ST_PROFILE_FUNCTION();
	}

	void PixelTexture::CheckRegion(uint32_t x, uint32_t y, uint32_t width, uint32_t height) const
	{
		ST_CORE_VERIFY((uint64_t)x + width <= GetWidth() && (uint64_t)y + height <= GetHeight(),
			"The rectangle at {0}, {1} of {2}x{3} texels does not lie within the pixel texture '{4}' of {5}x{6}",
			x, y, width, height, GetSpecification().DebugName, GetWidth(), GetHeight());
	}

	void PixelTexture::SetPixels(uint32_t x, uint32_t y, uint32_t width, uint32_t height, const uint32_t* pixels, size_t strideInPixels)
	{
		ST_PROFILE_FUNCTION();

		CheckRegion(x, y, width, height);
		ST_CORE_VERIFY(strideInPixels >= width, "The rows of the pixels cannot be closer together than they are wide");
		ST_CORE_VERIFY(pixels || width == 0 || height == 0, "Pixels are needed for a rectangle that is not empty");
		if (width == 0 || height == 0)
			return;

		const size_t textureWidth = GetWidth();
		for (uint32_t row = 0; row < height; row++)
		{
			const uint32_t* source = pixels + row * strideInPixels;
			uint32_t* target = &m_Pixels[(y + row) * textureWidth + x];
			for (uint32_t column = 0; column < width; column++)
				target[column] = Premultiply(source[column]);
		}

		MarkChanged(x, y, width, height);
	}

	void PixelTexture::SetPixels(uint32_t x, uint32_t y, uint32_t width, uint32_t height, std::span<const uint8_t> bytes)
	{
		ST_PROFILE_FUNCTION();

		CheckRegion(x, y, width, height);
		ST_CORE_VERIFY(bytes.size() == (size_t)width * height * 4, "{0} bytes of pixels given for {1}x{2} texels, {3} expected",
			bytes.size(), width, height, (size_t)width * height * 4);
		if (width == 0 || height == 0)
			return;

		const size_t textureWidth = GetWidth();
		const uint8_t* source = bytes.data();
		for (uint32_t row = 0; row < height; row++)
		{
			uint32_t* target = &m_Pixels[(y + row) * textureWidth + x];
			for (uint32_t column = 0; column < width; column++, source += 4)
			{
				uint32_t pixel;
				std::memcpy(&pixel, source, sizeof(pixel));
				target[column] = Premultiply(pixel);
			}
		}

		MarkChanged(x, y, width, height);
	}

	void PixelTexture::Fill(uint32_t pixel)
	{
		Fill(0, 0, GetWidth(), GetHeight(), pixel);
	}

	void PixelTexture::Fill(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t pixel)
	{
		ST_PROFILE_FUNCTION();

		CheckRegion(x, y, width, height);
		if (width == 0 || height == 0)
			return;

		const uint32_t premultiplied = Premultiply(pixel);
		const size_t textureWidth = GetWidth();
		for (uint32_t row = 0; row < height; row++)
		{
			uint32_t* target = &m_Pixels[(y + row) * textureWidth + x];
			std::fill(target, target + width, premultiplied);
		}

		MarkChanged(x, y, width, height);
	}

	void PixelTexture::SetData(std::span<const uint8_t> pixels)
	{
		ST_PROFILE_FUNCTION();

		ST_CORE_VERIFY(pixels.size() == m_Pixels.size() * 4, "Data must be entire texture!");
		if (pixels.size() != m_Pixels.size() * 4)
			return;

		std::memcpy(m_Pixels.data(), pixels.data(), pixels.size());
		MarkChanged(0, 0, GetWidth(), GetHeight());
	}

	uint32_t PixelTexture::GetPixel(uint32_t x, uint32_t y) const
	{
		ST_CORE_VERIFY(x < GetWidth() && y < GetHeight(), "The texel {0}, {1} lies outside the pixel texture '{2}' of {3}x{4}",
			x, y, GetSpecification().DebugName, GetWidth(), GetHeight());
		return m_Pixels[(size_t)y * GetWidth() + x];
	}

	void PixelTexture::MarkChanged(uint32_t x, uint32_t y, uint32_t width, uint32_t height)
	{
		CheckRegion(x, y, width, height);
		if (width == 0 || height == 0 || !GetHandle())
			return;

		const uint32_t firstBand = y / BandHeight;
		const uint32_t endBand = (y + height - 1) / BandHeight + 1;
		for (uint32_t band = firstBand; band < endBand; band++)
		{
			const uint32_t y0 = std::max(y, band * BandHeight);
			const uint32_t y1 = std::min(y + height, (band + 1) * BandHeight);
			Region& changed = m_ChangedBands[band];
			if (changed.X0 == changed.X1)
				changed = { x, y0, x + width, y1 };
			else
				changed = { std::min(changed.X0, x), std::min(changed.Y0, y0), std::max(changed.X1, x + width), std::max(changed.Y1, y1) };
		}

		if (m_HasChanges)
		{
			m_FirstChangedBand = std::min(m_FirstChangedBand, firstBand);
			m_EndChangedBand = std::max(m_EndChangedBand, endBand);
		}
		else
		{
			m_FirstChangedBand = firstBand;
			m_EndChangedBand = endBand;
			m_HasChanges = true;
		}
	}

	void PixelTexture::FindChangedRegions()
	{
		// The rectangle of a band joins that of the band above when they line up, so that a
		// texture that changed everywhere is one rectangle. No two rectangles share a row,
		// which lets each of them start at the left of the staging texture.
		m_Regions.clear();
		for (uint32_t band = m_FirstChangedBand; band < m_EndChangedBand; band++)
		{
			const Region& changed = m_ChangedBands[band];
			if (changed.X0 == changed.X1)
				continue;

			if (!m_Regions.empty())
			{
				Region& previous = m_Regions.back();
				if (previous.Y1 == changed.Y0 && previous.X0 == changed.X0 && previous.X1 == changed.X1)
				{
					previous.Y1 = changed.Y1;
					continue;
				}
			}

			m_Regions.push_back(changed);
		}
	}

	PixelTexture::StagingTexture* PixelTexture::AcquireStagingTexture()
	{
		const uint64_t frame = Renderer::GetFrameIndex();

		// A staging texture last copied from in an earlier frame was submitted with that frame.
		// Its memory can be written once the GPU has run the copy, which the mapping waits for.
		StagingTexture* oldest = nullptr;
		for (StagingTexture& staging : m_Staging)
		{
			const bool free = !staging.Used || staging.Frame < frame;
			if (free && (!oldest || !staging.Used || (oldest->Used && staging.Frame < oldest->Frame)))
				oldest = &staging;
		}

		// One that the GPU is done with in all likelihood: a window lets the CPU run only
		// MaxFramesInFlight frames ahead, and then the mapping does not wait.
		if (oldest && (!oldest->Used || oldest->Frame + GraphicsContext::MaxFramesInFlight < frame))
			return oldest;

		if (m_Staging.size() < c_MaxStagingTextures)
		{
			nvrhi::TextureDesc stagingDesc;
			stagingDesc.width = GetWidth();
			stagingDesc.height = GetHeight();
			stagingDesc.format = nvrhi::Format::RGBA8_UNORM;
			stagingDesc.debugName = GetSpecification().DebugName + " (staging)";

			nvrhi::StagingTextureHandle handle = Renderer::GetDevice()->createStagingTexture(stagingDesc, nvrhi::CpuAccessMode::Write);
			if (!handle)
				return nullptr;

			m_Staging.push_back({ handle, 0, false });
			return &m_Staging.back();
		}

		if (oldest)
			return oldest;

		// Every staging texture was copied from in this frame already, in commands that may
		// not have been submitted: submit them, so that the mapping can wait for them.
		Renderer::Flush();
		return &*std::min_element(m_Staging.begin(), m_Staging.end(),
			[](const StagingTexture& a, const StagingTexture& b) { return a.Frame < b.Frame; });
	}

	void PixelTexture::UploadChanges()
	{
		if (!m_HasChanges)
			return;

		ST_PROFILE_FUNCTION();

		FindChangedRegions();

		nvrhi::IDevice* device = Renderer::GetDevice();
		StagingTexture* staging = AcquireStagingTexture();
		size_t rowPitch = 0;
		uint8_t* mapped = staging ? (uint8_t*)device->mapStagingTexture(staging->Handle, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Write, &rowPitch) : nullptr;
		if (!mapped)
		{
			// The changes stay, and the next call uploads them with those made meanwhile. A
			// texture is uploaded wherever it is drawn, so only the first failure in a row is
			// logged.
			if (!m_UploadFailed)
			{
				if (staging)
					ST_CORE_ERROR("Could not write to the staging texture of the pixel texture '{0}'", GetSpecification().DebugName);
				else
					ST_CORE_ERROR("Could not create a staging texture for the pixel texture '{0}'", GetSpecification().DebugName);
			}

			m_UploadFailed = true;
			return;
		}

		m_UploadFailed = false;

		// The rows of a rectangle start at the left of the staging texture: nvrhi finds the
		// place of a copy in staging memory from its column as if a texel were one byte.
		const size_t textureWidth = GetWidth();
		for (const Region& region : m_Regions)
		{
			const size_t rowBytes = (size_t)(region.X1 - region.X0) * 4;
			for (uint32_t y = region.Y0; y < region.Y1; y++)
				std::memcpy(mapped + y * rowPitch, &m_Pixels[y * textureWidth + region.X0], rowBytes);
		}

		device->unmapStagingTexture(staging->Handle);

		nvrhi::ICommandList* commandList = Renderer::GetCommandList();
		for (const Region& region : m_Regions)
		{
			const uint32_t width = region.X1 - region.X0;
			const uint32_t height = region.Y1 - region.Y0;
			const nvrhi::TextureSlice target = nvrhi::TextureSlice().setOrigin(region.X0, region.Y0).setWidth(width).setHeight(height);
			const nvrhi::TextureSlice source = nvrhi::TextureSlice().setOrigin(0, region.Y0).setWidth(width).setHeight(height);
			commandList->copyTexture(GetHandle(), target, staging->Handle, source);

			m_Stats.Regions++;
			m_Stats.Texels += (uint64_t)width * height;
		}

		staging->Frame = Renderer::GetFrameIndex();
		staging->Used = true;
		m_Stats.Uploads++;
		ForgetChanges();
	}

	void PixelTexture::ForgetChanges()
	{
		for (uint32_t band = m_FirstChangedBand; band < m_EndChangedBand; band++)
			m_ChangedBands[band] = Region();

		m_HasChanges = false;
	}

}
