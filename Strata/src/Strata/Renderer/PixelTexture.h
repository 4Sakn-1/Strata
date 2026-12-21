#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Renderer/Texture.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <span>
#include <vector>

namespace Strata {

	/// A texture whose pixels code changes while the game runs, such as a world of falling
	/// sand drawn one texel a cell. Sprites draw it like any other texture.
	///
	/// A pixel is 32 bits of RGBA, red in the first byte in memory, which ToPixel puts
	/// together. The texture keeps all of its pixels in memory, premultiplied as the GPU holds
	/// them, and every change goes there first. What changed is remembered as one rectangle
	/// in each band of BandHeight rows, and uploaded once, when the texture is drawn next
	/// (UploadChanges): however many changes a frame makes, it costs one copy for each band
	/// that they touched, or fewer where the rectangles of bands line up, through staging
	/// memory that is reused and never written while the GPU may still read it.
	///
	/// Without a renderer, as in a headless application without a GPU, the texture keeps its
	/// pixels in memory alone. Everything here belongs to the main thread.
	class PixelTexture : public Texture2D
	{
	public:
		/// Rows of the bands in each of which the rectangle around the changes is remembered.
		static constexpr uint32_t BandHeight = 32;

		/// What uploading the changes has cost so far (see GetStats).
		struct Statistics
		{
			/// Calls of UploadChanges that had changes to upload.
			uint32_t Uploads = 0;
			/// Rectangles copied to the GPU.
			uint32_t Regions = 0;
			/// Texels copied to the GPU.
			uint64_t Texels = 0;
		};

		/// Creates a texture of transparent black with the size, the sampling and the name of
		/// @p specification. Returns null and logs an error for a size of 0 or beyond
		/// Texture2D::GetMaxSize, and when the GPU cannot create the texture. Without a
		/// renderer, the texture keeps its pixels in memory alone.
		static Ref<PixelTexture> Create(const TextureSpecification& specification);

		/// A pixel of straight alpha, the way SetPixels and Fill take them.
		static constexpr uint32_t ToPixel(uint8_t red, uint8_t green, uint8_t blue, uint8_t alpha = 255)
		{
			return (uint32_t)red | ((uint32_t)green << 8) | ((uint32_t)blue << 16) | ((uint32_t)alpha << 24);
		}
		/// A pixel of a color with straight alpha, each channel from 0 to 1 and limited to that.
		static uint32_t ToPixel(const glm::vec4& color);
		/// A pixel of straight alpha with its color multiplied by its alpha, rounded as
		/// Image::PremultiplyAlpha rounds.
		static uint32_t Premultiply(uint32_t pixel);

		/// Use Create, which checks the specification. Makes the GPU texture when @p onDevice
		/// is true.
		PixelTexture(const TextureSpecification& specification, bool onDevice);
		~PixelTexture() override;

		/// Copies pixels of straight alpha into the rectangle at @p x, @p y of @p width by
		/// @p height texels, row 0 at the top, and premultiplies them. Rows of @p pixels start
		/// @p strideInPixels pixels apart, which is at least @p width. A rectangle that does
		/// not lie within the texture is a mistake of the caller.
		void SetPixels(uint32_t x, uint32_t y, uint32_t width, uint32_t height, const uint32_t* pixels, size_t strideInPixels);
		/// The same for tightly packed bytes, four a pixel in the order red, green, blue and
		/// alpha, which need not be aligned: @p bytes is @p width * @p height * 4 bytes.
		void SetPixels(uint32_t x, uint32_t y, uint32_t width, uint32_t height, std::span<const uint8_t> bytes);
		/// Fills the whole texture with a pixel of straight alpha.
		void Fill(uint32_t pixel);
		/// Fills a rectangle that lies within the texture with a pixel of straight alpha.
		void Fill(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t pixel);
		/// Replaces every pixel with premultiplied ones, Width * Height * 4 bytes of them.
		void SetData(std::span<const uint8_t> pixels) override;

		/// The pixel at @p x, @p y, premultiplied. A place outside the texture is a mistake of
		/// the caller.
		uint32_t GetPixel(uint32_t x, uint32_t y) const;
		/// Every pixel, premultiplied, row by row from the top.
		std::span<const uint32_t> GetPixels() const { return m_Pixels; }
		/// Every pixel, for code that writes premultiplied pixels itself, such as a simulation
		/// that has the texture as its picture. MarkChanged says what was written.
		std::span<uint32_t> GetPixelsForWriting() { return m_Pixels; }
		/// Has the rectangle at @p x, @p y of @p width by @p height texels, which lies within
		/// the texture, uploaded with the next changes.
		void MarkChanged(uint32_t x, uint32_t y, uint32_t width, uint32_t height);
		/// Whether there are changes that the GPU does not have yet. Never without a renderer.
		bool HasChanges() const { return m_HasChanges; }

		/// Records the copies of the changed rectangles into the command list of the frame.
		/// Renderer2D calls it before it draws with the texture. When the GPU cannot take
		/// them, as when it is out of memory, the texture is drawn as the GPU last had it, and
		/// the changes stay, to be uploaded by a later call with those made meanwhile. An error
		/// is logged for the first such call, and again only after an upload has succeeded.
		void UploadChanges() override;

		/// What the uploads have cost since the texture was created or ResetStats was called.
		const Statistics& GetStats() const { return m_Stats; }
		/// Zeroes the statistics.
		void ResetStats() { m_Stats = Statistics(); }
		/// Number of staging textures that the uploads go through, which are made the first
		/// time they are needed and kept: never more than GraphicsContext::MaxFramesInFlight + 1.
		size_t GetStagingTextureCount() const { return m_Staging.size(); }
	private:
		// A rectangle of texels, from X0 to X1 and Y0 to Y1, the ends left out.
		struct Region
		{
			uint32_t X0 = 0;
			uint32_t Y0 = 0;
			uint32_t X1 = 0;
			uint32_t Y1 = 0;
		};

		struct StagingTexture
		{
			nvrhi::StagingTextureHandle Handle;
			// The frame of the last copy out of it; free once that frame was submitted.
			uint64_t Frame = 0;
			bool Used = false;
		};

		void CheckRegion(uint32_t x, uint32_t y, uint32_t width, uint32_t height) const;
		void FindChangedRegions();
		// A staging texture that the copies of this call can go through, or null when the GPU
		// cannot create one.
		StagingTexture* AcquireStagingTexture();
		void ForgetChanges();
	private:
		// Premultiplied, row by row from the top.
		std::vector<uint32_t> m_Pixels;

		// The rectangle around the changes of each band; empty where nothing changed.
		std::vector<Region> m_ChangedBands;
		uint32_t m_FirstChangedBand = 0;
		uint32_t m_EndChangedBand = 0;
		bool m_HasChanges = false;
		// Whether the last upload failed, so that the failures that follow it log nothing.
		bool m_UploadFailed = false;

		// Kept between uploads so that they allocate nothing.
		std::vector<Region> m_Regions;

		std::vector<StagingTexture> m_Staging;
		Statistics m_Stats;
	};

}
