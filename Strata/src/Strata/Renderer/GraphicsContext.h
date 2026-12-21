#pragma once

#include "Strata/Core/Base.h"

#include <nvrhi/nvrhi.h>

#include <string>

namespace Strata {

	class Window;

	/// Describes the graphics device to create.
	struct GraphicsContextSpecification
	{
		/// Window to present to. Null creates a headless context that can only render off-screen.
		/// A machine without Vulkan is an error for a context with a window, and only worth a
		/// warning for a headless one, which applications can do without.
		Window* TargetWindow = nullptr;
		/// Synchronize presentation with the display refresh rate.
		bool VSync = true;
		/// Enable the Vulkan validation layer (when installed) and nvrhi's API validation.
		bool EnableValidation = false;
	};

	/// Owns the GPU device and, when created for a window, the swap chain.
	///
	/// The device is exposed through nvrhi so the rest of the renderer is independent of the
	/// underlying graphics API. Vulkan is the only backend.
	class GraphicsContext
	{
	public:
		/// Most frames that a window lets the CPU record ahead of the GPU. Resources that the
		/// CPU writes for the GPU are safe to write again once this many more frames have ended.
		static constexpr uint32_t MaxFramesInFlight = 2;

		virtual ~GraphicsContext() = default;

		/// The nvrhi device that every GPU resource is made with.
		virtual nvrhi::IDevice* GetDevice() = 0;

		/// True when the context was created without a window and can only render off-screen.
		virtual bool IsHeadless() const = 0;
		/// Acquires the next back buffer. Returns false when nothing can be presented this
		/// frame (for example while the window is minimized, or for headless contexts).
		virtual bool BeginFrame() = 0;
		/// Presents the back buffer acquired by BeginFrame.
		virtual void Present() = 0;
		/// Framebuffer wrapping the back buffer acquired by BeginFrame. Null outside of a frame
		/// and for headless contexts.
		virtual nvrhi::IFramebuffer* GetCurrentFramebuffer() = 0;

		/// Recreates the swap chain for a new drawable size in pixels.
		virtual void Resize(uint32_t width, uint32_t height) = 0;
		/// Width of the back buffers in pixels. 0 for headless contexts.
		virtual uint32_t GetWidth() const = 0;
		/// Height of the back buffers in pixels. 0 for headless contexts.
		virtual uint32_t GetHeight() const = 0;

		/// Whether presentation waits for the refresh of the display. A change takes effect when
		/// the next frame begins. A window that is not shown does not wait on Wayland, whose
		/// compositors never ask it for a frame.
		virtual void SetVSync(bool enabled) = 0;
		/// Whether presentation waits for the refresh of the display, as last set.
		virtual bool IsVSync() const = 0;

		/// Blocks until the GPU has finished all submitted work.
		virtual void WaitForIdle() = 0;

		/// Name of the GPU in use, as reported by the driver.
		virtual const std::string& GetAdapterName() const = 0;
		/// Largest width and height of a texture that the GPU supports, as the driver reports it.
		virtual uint32_t GetMaxTextureSize() const = 0;
		/// True when the Vulkan validation layer is active.
		virtual bool IsValidationEnabled() const = 0;
		/// Number of errors reported by the validation layers since the context was created.
		/// Tests assert that this stays at zero.
		virtual uint64_t GetValidationErrorCount() const = 0;

		/// Creates the context. Returns null when no suitable GPU or driver is available; the
		/// reason is written to the log.
		static Scope<GraphicsContext> Create(const GraphicsContextSpecification& specification);
	};

}
