#pragma once

#include "Strata/Core/Base.h"

#include <glm/glm.hpp>
#include <nvrhi/nvrhi.h>

#include <string>

namespace Strata {

	class Framebuffer;
	class GraphicsContext;
	class Texture2D;
	enum class TextureFilter;
	enum class TextureWrap;

	/// How an image is fitted into a target of a different size or shape.
	enum class ScreenFit
	{
		Stretch = 0, ///< Fill the target, ignoring the aspect ratio.
		Letterbox    ///< Scale uniformly to fit; the rest of the target shows the border color.
	};

	/// Shared rendering state: the GPU device, the frame's command list, built-in shaders and
	/// default resources. Renderer2D and the editor's UI renderer are built on top of it.
	///
	/// Everything is rendered into off-screen Framebuffers. A windowed application then copies
	/// one of them to the back buffer with PresentToScreen; a headless one simply reads them back.
	class Renderer
	{
	public:
		/// Called by the Application once the graphics context exists.
		static void Init(GraphicsContext& context);
		/// Waits for the GPU, shuts Renderer2D down and releases the shared resources. Called by
		/// the Application when it ends. Does nothing when the renderer is not initialized.
		static void Shutdown();
		/// False when the application runs without a GPU device. No rendering API may be used then.
		static bool IsInitialized();

		/// The graphics context that Init was given. Calling it while the renderer is not
		/// initialized is a mistake of the caller.
		static GraphicsContext& GetContext();
		/// The device of that context, which every GPU resource is made with. Calling it while the
		/// renderer is not initialized is a mistake of the caller.
		static nvrhi::IDevice* GetDevice();

		/// The command list all rendering of the current frame is recorded into. It is opened
		/// on first use, so rendering also works outside of the application's frame loop.
		static nvrhi::ICommandList* GetCommandList();
		/// Submits everything recorded so far to the GPU.
		static void Flush();
		/// Submits everything recorded so far and blocks until the GPU has executed it.
		static void FlushAndWait();
		/// Starts a frame that will be presented: clears the window's back buffer to black, so
		/// that a frame in which nothing is presented still shows a defined image. Called by
		/// the Application once a back buffer has been acquired.
		static void BeginFrame();
		/// Ends the frame: submits recorded commands and releases resources that are no longer
		/// referenced. Called by the Application after the layers have updated, and between
		/// its frames by code that renders where the application runs none, once it is done.
		static void EndFrame();
		/// Number of frames ended so far.
		static uint64_t GetFrameIndex();

		/// Draws @p source into the window's back buffer. Does nothing for headless applications
		/// or while no back buffer is available.
		static void PresentToScreen(const Ref<Framebuffer>& source, ScreenFit fit = ScreenFit::Letterbox, const glm::vec4& borderColor = { 0.0f, 0.0f, 0.0f, 1.0f });
		/// Copies @p source into @p target, scaling it with the source's filter. The whole
		/// target is overwritten: what the image does not cover is filled with @p borderColor,
		/// and the result is opaque. Used to scale a low-resolution scene up, for example.
		static void Blit(const Ref<Framebuffer>& source, const Ref<Framebuffer>& target, ScreenFit fit = ScreenFit::Letterbox, const glm::vec4& borderColor = { 0.0f, 0.0f, 0.0f, 1.0f });

		/// Fills @p texture with @p color. Use this instead of nvrhi's clearTextureFloat, which
		/// does not keep the texture alive until the GPU has executed the clear.
		static void ClearTexture(nvrhi::ITexture* texture, const glm::vec4& color);

		/// Loads a built-in shader, e.g. LoadShader("Renderer2D.vert", nvrhi::ShaderType::Vertex).
		static nvrhi::ShaderHandle LoadShader(const std::string& name, nvrhi::ShaderType type);

		/// Shared sampler for a filter and wrap mode combination.
		static nvrhi::ISampler* GetSampler(TextureFilter filter, TextureWrap wrap);

		/// 1x1 opaque white texture, used when a sprite has no texture.
		static Ref<Texture2D> GetWhiteTexture();
		/// 1x1 texture holding the "straight up" normal (0, 0, 1), used when a sprite has no normal map.
		static Ref<Texture2D> GetFlatNormalTexture();
	};

}
