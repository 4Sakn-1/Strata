#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Renderer/Image.h"
#include "Strata/Renderer/Texture.h"

#include <glm/glm.hpp>
#include <nvrhi/nvrhi.h>

#include <string>

namespace Strata {

	/// Describes a framebuffer to create.
	struct FramebufferSpecification
	{
		uint32_t Width = 1280;
		uint32_t Height = 720;
		/// Filter used when the framebuffer is drawn somewhere else at a different size.
		TextureFilter Filter = TextureFilter::Linear;
		std::string DebugName = "Framebuffer";
	};

	/// An off-screen 8-bit RGBA render target.
	///
	/// Scenes are always rendered into a framebuffer. It is then shown in the window
	/// (Renderer::PresentToScreen), displayed inside the editor, or read back to main memory.
	class Framebuffer
	{
	public:
		/// Creates a framebuffer. Returns null when the renderer is not initialized or the size
		/// is not supported.
		static Ref<Framebuffer> Create(const FramebufferSpecification& specification);

		Framebuffer(const FramebufferSpecification& specification);
		~Framebuffer();

		Framebuffer(const Framebuffer&) = delete;
		Framebuffer& operator=(const Framebuffer&) = delete;

		/// Recreates the attachments at a new size. The contents are lost. Sizes of zero and
		/// sizes equal to the current one are ignored.
		void Resize(uint32_t width, uint32_t height);

		/// Fills the framebuffer with @p color (premultiplied alpha).
		void Clear(const glm::vec4& color = { 0.0f, 0.0f, 0.0f, 1.0f });

		/// Copies the contents to main memory. This waits for the GPU and is meant for tests,
		/// screenshots and tools, not for use every frame.
		Image ReadPixels();

		/// The specification, with the size of the last Resize.
		const FramebufferSpecification& GetSpecification() const { return m_Specification; }
		/// Width in pixels, as of the last Resize.
		uint32_t GetWidth() const { return m_Specification.Width; }
		/// Height in pixels, as of the last Resize.
		uint32_t GetHeight() const { return m_Specification.Height; }

		/// The nvrhi framebuffer to draw into. Replaced by every Resize, so do not keep it; null when
		/// a Resize could not make the attachments again.
		nvrhi::IFramebuffer* GetHandle() const { return m_Handle; }
		/// The texture that holds the contents, for sampling and copying. Replaced by every Resize
		/// like the handle.
		nvrhi::ITexture* GetColorAttachment() const { return m_ColorAttachment; }
		/// The sampler for drawing the framebuffer elsewhere: the filter of the specification, with
		/// clamped edges.
		nvrhi::ISampler* GetSampler() const { return m_Sampler; }
	private:
		void Invalidate();
	private:
		FramebufferSpecification m_Specification;
		nvrhi::TextureHandle m_ColorAttachment;
		nvrhi::FramebufferHandle m_Handle;
		nvrhi::StagingTextureHandle m_StagingTexture;
		nvrhi::SamplerHandle m_Sampler;
	};

}
