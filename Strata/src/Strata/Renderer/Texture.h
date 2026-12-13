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
	/// of that for images decoded from files.
	class Texture2D
	{
	public:
		/// Creates a texture from tightly packed RGBA pixels (Width * Height * 4 bytes).
		/// Passing no pixels leaves the contents undefined until SetData is called.
		static Ref<Texture2D> Create(const TextureSpecification& specification, std::span<const uint8_t> pixels = {});
		/// Creates a texture from an image. With @p premultiplyAlpha the color channels are
		/// multiplied by alpha first, which is what the renderer expects of every texture it
		/// draws, normal maps included. Pass false only for pixels that are premultiplied
		/// already or are not colors at all. The size in @p specification is ignored.
		static Ref<Texture2D> Create(const Image& image, TextureSpecification specification = TextureSpecification(), bool premultiplyAlpha = true);

		Texture2D(const TextureSpecification& specification);
		~Texture2D();

		Texture2D(const Texture2D&) = delete;
		Texture2D& operator=(const Texture2D&) = delete;

		/// The specification, with the sampling of the last SetSampling.
		const TextureSpecification& GetSpecification() const { return m_Specification; }
		/// Width in texels.
		uint32_t GetWidth() const { return m_Specification.Width; }
		/// Height in texels.
		uint32_t GetHeight() const { return m_Specification.Height; }

		/// Replaces the whole contents. @p pixels must be Width * Height * 4 bytes.
		void SetData(std::span<const uint8_t> pixels);

		/// Changes how the texture is sampled.
		void SetSampling(TextureFilter filter, TextureWrap wrap);

		/// The nvrhi texture, for binding sets and copies.
		nvrhi::ITexture* GetHandle() const { return m_Handle; }
		/// The sampler of the filter and wrap of the specification, shared by every texture that is
		/// sampled alike.
		nvrhi::ISampler* GetSampler() const { return m_Sampler; }

		bool operator==(const Texture2D& other) const { return m_Handle == other.m_Handle; }
	private:
		TextureSpecification m_Specification;
		nvrhi::TextureHandle m_Handle;
		nvrhi::SamplerHandle m_Sampler;
	};

}
