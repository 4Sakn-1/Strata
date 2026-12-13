#include "stpch.h"
#include "Strata/Renderer/Texture.h"

#include "Strata/Renderer/Renderer.h"

namespace Strata {

	namespace {

		// Largest texture dimension every Vulkan 1.3 implementation in practice supports.
		constexpr uint32_t c_MaxTextureSize = 16384;

	}

	Ref<Texture2D> Texture2D::Create(const TextureSpecification& specification, std::span<const uint8_t> pixels)
	{
		if (!Renderer::IsInitialized())
		{
			ST_CORE_ERROR("Cannot create texture '{0}': the renderer is not initialized", specification.DebugName);
			return nullptr;
		}

		if (specification.Width == 0 || specification.Height == 0 || specification.Width > c_MaxTextureSize || specification.Height > c_MaxTextureSize)
		{
			ST_CORE_ERROR("Cannot create texture '{0}': unsupported size {1}x{2}", specification.DebugName, specification.Width, specification.Height);
			return nullptr;
		}

		const size_t expectedSize = (size_t)specification.Width * specification.Height * 4;
		if (!pixels.empty() && pixels.size() != expectedSize)
		{
			ST_CORE_ERROR("Cannot create texture '{0}': {1} bytes of pixel data given, {2} expected", specification.DebugName, pixels.size(), expectedSize);
			return nullptr;
		}

		Ref<Texture2D> texture = CreateRef<Texture2D>(specification);
		if (!texture->GetHandle())
			return nullptr;

		if (!pixels.empty())
			texture->SetData(pixels);

		return texture;
	}

	Ref<Texture2D> Texture2D::Create(const Image& image, TextureSpecification specification, bool premultiplyAlpha)
	{
		if (!image.IsValid())
		{
			ST_CORE_ERROR("Cannot create texture '{0}' from an invalid image", specification.DebugName);
			return nullptr;
		}

		specification.Width = image.GetWidth();
		specification.Height = image.GetHeight();

		if (!premultiplyAlpha)
			return Create(specification, image.AsSpan());

		Image premultiplied = image;
		premultiplied.PremultiplyAlpha();
		return Create(specification, premultiplied.AsSpan());
	}

	Texture2D::Texture2D(const TextureSpecification& specification)
		: m_Specification(specification)
	{
		ST_PROFILE_FUNCTION();

		nvrhi::TextureDesc textureDesc;
		textureDesc.width = m_Specification.Width;
		textureDesc.height = m_Specification.Height;
		textureDesc.format = nvrhi::Format::RGBA8_UNORM;
		textureDesc.debugName = m_Specification.DebugName;
		textureDesc.isShaderResource = true;
		textureDesc.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource);

		m_Handle = Renderer::GetDevice()->createTexture(textureDesc);
		if (!m_Handle)
		{
			ST_CORE_ERROR("Could not create the GPU texture '{0}'", m_Specification.DebugName);
			return;
		}

		SetSampling(m_Specification.Filter, m_Specification.Wrap);
	}

	Texture2D::~Texture2D()
	{
		ST_PROFILE_FUNCTION();
	}

	void Texture2D::SetData(std::span<const uint8_t> pixels)
	{
		ST_PROFILE_FUNCTION();

		const size_t expectedSize = (size_t)m_Specification.Width * m_Specification.Height * 4;
		ST_CORE_VERIFY(pixels.size() == expectedSize, "Data must be entire texture!");
		if (pixels.size() != expectedSize || !m_Handle)
			return;

		Renderer::GetCommandList()->writeTexture(m_Handle, 0, 0, pixels.data(), (size_t)m_Specification.Width * 4);
	}

	void Texture2D::SetSampling(TextureFilter filter, TextureWrap wrap)
	{
		m_Specification.Filter = filter;
		m_Specification.Wrap = wrap;
		m_Sampler = Renderer::GetSampler(filter, wrap);
	}

}
