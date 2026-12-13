#include "stpch.h"
#include "Strata/Renderer/Framebuffer.h"

#include "Strata/Renderer/Renderer.h"

namespace Strata {

	static const uint32_t s_MaxFramebufferSize = 8192;

	Ref<Framebuffer> Framebuffer::Create(const FramebufferSpecification& specification)
	{
		if (!Renderer::IsInitialized())
		{
			ST_CORE_ERROR("Cannot create framebuffer '{0}': the renderer is not initialized", specification.DebugName);
			return nullptr;
		}

		if (specification.Width == 0 || specification.Height == 0 || specification.Width > s_MaxFramebufferSize || specification.Height > s_MaxFramebufferSize)
		{
			ST_CORE_ERROR("Cannot create framebuffer '{0}': unsupported size {1}x{2}", specification.DebugName, specification.Width, specification.Height);
			return nullptr;
		}

		Ref<Framebuffer> framebuffer = CreateRef<Framebuffer>(specification);
		if (!framebuffer->GetHandle())
			return nullptr;

		return framebuffer;
	}

	Framebuffer::Framebuffer(const FramebufferSpecification& specification)
		: m_Specification(specification)
	{
		Invalidate();
	}

	Framebuffer::~Framebuffer()
	{
	}

	void Framebuffer::Invalidate()
	{
		ST_PROFILE_FUNCTION();

		nvrhi::IDevice* device = Renderer::GetDevice();

		// Commands recorded so far may still refer to the old attachments; nvrhi keeps those
		// alive until the commands have executed, so dropping our references here is safe.
		m_Handle = nullptr;
		m_ColorAttachment = nullptr;
		m_StagingTexture = nullptr;

		nvrhi::TextureDesc colorDesc;
		colorDesc.width = m_Specification.Width;
		colorDesc.height = m_Specification.Height;
		colorDesc.format = nvrhi::Format::RGBA8_UNORM;
		colorDesc.debugName = m_Specification.DebugName;
		colorDesc.isRenderTarget = true;
		colorDesc.isShaderResource = true;
		colorDesc.setClearValue(nvrhi::Color(0.0f, 0.0f, 0.0f, 1.0f));
		colorDesc.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource);

		m_ColorAttachment = device->createTexture(colorDesc);
		if (!m_ColorAttachment)
		{
			ST_CORE_ERROR("Could not create the color attachment of framebuffer '{0}'", m_Specification.DebugName);
			return;
		}

		m_Handle = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(m_ColorAttachment));
		if (!m_Handle)
		{
			ST_CORE_ERROR("Could not create framebuffer '{0}'", m_Specification.DebugName);
			m_ColorAttachment = nullptr;
			return;
		}

		m_Sampler = Renderer::GetSampler(m_Specification.Filter, TextureWrap::Clamp);
	}

	void Framebuffer::Resize(uint32_t width, uint32_t height)
	{
		if (width == 0 || height == 0 || width > s_MaxFramebufferSize || height > s_MaxFramebufferSize)
		{
			ST_CORE_WARN("Attempted to resize framebuffer to {0}, {1}", width, height);
			return;
		}

		if (width == m_Specification.Width && height == m_Specification.Height)
			return;

		m_Specification.Width = width;
		m_Specification.Height = height;

		Invalidate();
	}

	void Framebuffer::Clear(const glm::vec4& color)
	{
		if (!m_ColorAttachment)
			return;

		Renderer::ClearTexture(m_ColorAttachment, color);
	}

	Image Framebuffer::ReadPixels()
	{
		ST_PROFILE_FUNCTION();

		if (!m_ColorAttachment)
			return {};

		nvrhi::IDevice* device = Renderer::GetDevice();

		if (!m_StagingTexture)
		{
			nvrhi::TextureDesc stagingDesc = m_ColorAttachment->getDesc();
			stagingDesc.debugName = m_Specification.DebugName + " (read-back)";
			stagingDesc.isRenderTarget = false;
			stagingDesc.isShaderResource = false;
			stagingDesc.useClearValue = false;
			stagingDesc.initialState = nvrhi::ResourceStates::Unknown;
			stagingDesc.keepInitialState = false;

			m_StagingTexture = device->createStagingTexture(stagingDesc, nvrhi::CpuAccessMode::Read);
			if (!m_StagingTexture)
			{
				ST_CORE_ERROR("Could not create the read-back texture of framebuffer '{0}'", m_Specification.DebugName);
				return {};
			}
		}

		Renderer::GetCommandList()->copyTexture(m_StagingTexture, nvrhi::TextureSlice(), m_ColorAttachment, nvrhi::TextureSlice());
		Renderer::FlushAndWait();

		size_t rowPitch = 0;
		const uint8_t* data = (const uint8_t*)device->mapStagingTexture(m_StagingTexture, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &rowPitch);
		if (!data)
		{
			ST_CORE_ERROR("Could not map the read-back texture of framebuffer '{0}'", m_Specification.DebugName);
			return {};
		}

		Image image(m_Specification.Width, m_Specification.Height);
		const size_t rowSize = (size_t)m_Specification.Width * 4;
		for (uint32_t y = 0; y < m_Specification.Height; y++)
			std::memcpy(image.GetData() + (size_t)y * rowSize, data + (size_t)y * rowPitch, rowSize);

		device->unmapStagingTexture(m_StagingTexture);
		return image;
	}

}
