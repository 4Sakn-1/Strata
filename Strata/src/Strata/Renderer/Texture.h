#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Renderer/Image.h"

#include <nvrhi/nvrhi.h>

#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace Strata {

	/// How a texture is sampled between texels.
	enum class TextureFilter
	{
		Nearest = 0, ///< Blocky; right for pixel art.
		Linear       ///< Smooth.
	};

	/// What sampling outside the 0-1 range returns.
	enum class TextureWrap
	{
		Clamp = 0, ///< The edge texel.
		Repeat     ///< The texture tiled.
	};

	/// What the filters are called in project files and import settings.
	inline constexpr std::pair<TextureFilter, std::string_view> TextureFilterNames[] = {
		{ TextureFilter::Nearest, "Nearest" },
		{ TextureFilter::Linear, "Linear" }
	};

	/// What the wrap modes are called in import settings.
	inline constexpr std::pair<TextureWrap, std::string_view> TextureWrapNames[] = {
		{ TextureWrap::Clamp, "Clamp" },
		{ TextureWrap::Repeat, "Repeat" }
	};

	/// Describes a texture to create.
	struct TextureSpecification
	{
		uint32_t Width = 1;
		uint32_t Height = 1;
		TextureFilter Filter = TextureFilter::Linear;
		TextureWrap Wrap = TextureWrap::Clamp;
		std::string DebugName = "Texture2D";
	};

	/// An 8-bit RGBA texture on the GPU.
	///
	/// Textures are expected to hold premultiplied alpha; Texture2D::Create(Image) takes care
	/// of that for images decoded from files. A PixelTexture is a texture whose pixels code
	/// changes while the game runs.
	class Texture2D
	{
	public:
		/// Creates a texture from tightly packed RGBA pixels (Width * Height * 4 bytes).
		/// Passing no pixels leaves the contents undefined until SetData is called. Returns
		/// null and logs an error without a renderer, for a size of 0 or beyond GetMaxSize,
		/// for pixels that are not Width * Height * 4 bytes, and when the GPU cannot create
		/// the texture.
		static Ref<Texture2D> Create(const TextureSpecification& specification, std::span<const uint8_t> pixels = {});
		/// Creates a texture from an image. With @p premultiplyAlpha the color channels are
		/// multiplied by alpha first, which is what the renderer expects of every texture it
		/// draws, normal maps included. Pass false only for pixels that are premultiplied
		/// already or are not colors at all. The size in @p specification is ignored.
		static Ref<Texture2D> Create(const Image& image, TextureSpecification specification = TextureSpecification(), bool premultiplyAlpha = true);

		/// Largest width and height of a texture: what the GPU supports, up to 16384, and
		/// 16384 without a renderer.
		static uint32_t GetMaxSize();

		Texture2D(const TextureSpecification& specification);
		virtual ~Texture2D();

		Texture2D(const Texture2D&) = delete;
		Texture2D& operator=(const Texture2D&) = delete;

		/// The specification, with the sampling of the last SetSampling.
		const TextureSpecification& GetSpecification() const { return m_Specification; }
		/// Width in texels.
		uint32_t GetWidth() const { return m_Specification.Width; }
		/// Height in texels.
		uint32_t GetHeight() const { return m_Specification.Height; }

		/// Replaces the whole contents with premultiplied pixels. @p pixels must be
		/// Width * Height * 4 bytes.
		virtual void SetData(std::span<const uint8_t> pixels);

		/// Records the upload of the changes that the GPU does not have yet into the command
		/// list of the frame. Renderer2D and the user interface call it for every texture they
		/// draw with, before they draw; code that samples a texture in other ways calls it
		/// first. Textures that are no PixelTexture have no such changes: SetData records its
		/// upload at once. Changes that the GPU cannot take are kept for a later call (see
		/// PixelTexture::UploadChanges).
		virtual void UploadChanges() {}

		/// Changes how the texture is sampled.
		void SetSampling(TextureFilter filter, TextureWrap wrap);

		/// The nvrhi texture, for binding sets and copies. Null for a PixelTexture of an
		/// application without a renderer.
		nvrhi::ITexture* GetHandle() const { return m_Handle; }
		/// The sampler of the filter and wrap of the specification, shared by every texture that is
		/// sampled alike. Null where the handle is.
		nvrhi::ISampler* GetSampler() const { return m_Sampler; }

		bool operator==(const Texture2D& other) const { return this == &other; }
	protected:
		/// Creates the GPU texture when @p onDevice is true. Without, the texture is only
		/// described, for a PixelTexture that keeps its pixels in memory without a renderer.
		Texture2D(const TextureSpecification& specification, bool onDevice);
	private:
		TextureSpecification m_Specification;
		nvrhi::TextureHandle m_Handle;
		nvrhi::SamplerHandle m_Sampler;
	};

}
