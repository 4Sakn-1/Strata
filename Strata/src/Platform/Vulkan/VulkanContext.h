#pragma once

#include "Strata/Renderer/GraphicsContext.h"

#include <nvrhi/vulkan.h>

#include <atomic>
#include <deque>
#include <vector>

struct GLFWwindow;

namespace Strata {

	/// Vulkan 1.3 implementation of GraphicsContext.
	///
	/// Creates the instance, picks a physical device, creates the logical device and hands it
	/// to nvrhi. For windowed contexts it also manages the swap chain and frame pacing.
	class VulkanContext : public GraphicsContext
	{
	public:
		VulkanContext();
		/// Waits for the GPU, then destroys the swap chain, the device and the instance.
		virtual ~VulkanContext();

		/// Creates the instance, the device and, for a target window, the swap chain. Called once,
		/// by GraphicsContext::Create. Returns false, with the reason in the log, when there is no
		/// Vulkan 1.3 driver or no device that meets the requirements.
		bool Init(const GraphicsContextSpecification& specification);

		nvrhi::IDevice* GetDevice() override { return m_Device; }

		bool IsHeadless() const override { return m_Surface == VK_NULL_HANDLE; }
		bool BeginFrame() override;
		void Present() override;
		nvrhi::IFramebuffer* GetCurrentFramebuffer() override;

		void Resize(uint32_t width, uint32_t height) override;
		uint32_t GetWidth() const override { return m_SwapchainWidth; }
		uint32_t GetHeight() const override { return m_SwapchainHeight; }

		void SetVSync(bool enabled) override;
		bool IsVSync() const override { return m_VSync; }

		void WaitForIdle() override;

		const std::string& GetAdapterName() const override { return m_AdapterName; }
		uint32_t GetMaxTextureSize() const override { return m_MaxTextureSize; }
		bool IsValidationEnabled() const override { return m_ValidationLayerEnabled; }
		uint64_t GetValidationErrorCount() const override { return m_ErrorCount; }

		/// Records a validation error. Called from the Vulkan and nvrhi message callbacks.
		void ReportError() { m_ErrorCount++; }
	private:
		bool LoadVulkan();
		bool CreateInstance();
		bool CreateSurface();
		bool PickPhysicalDevice();
		bool CreateDevice();
		bool CreateSwapchain();
		void DestroySwapchain();
		void DestroySwapchainResources();
		void Shutdown();
	private:
		/// A back buffer of the swap chain, with the nvrhi texture and framebuffer that wrap it.
		struct SwapchainImage
		{
			VkImage Image = VK_NULL_HANDLE;
			nvrhi::TextureHandle Texture;
			nvrhi::FramebufferHandle Framebuffer;
		};

		struct Impl;
		Scope<Impl> m_Impl; // Owns the Vulkan loader and the nvrhi message callback.

		GLFWwindow* m_Window = nullptr;
		bool m_ValidationRequested = false;
		bool m_ValidationLayerEnabled = false;
		bool m_DebugUtilsEnabled = false;

		VkInstance m_Instance = VK_NULL_HANDLE;
		VkDebugUtilsMessengerEXT m_DebugMessenger = VK_NULL_HANDLE;
		VkSurfaceKHR m_Surface = VK_NULL_HANDLE;
		VkPhysicalDevice m_PhysicalDevice = VK_NULL_HANDLE;
		VkDevice m_VulkanDevice = VK_NULL_HANDLE;
		VkQueue m_GraphicsQueue = VK_NULL_HANDLE;
		uint32_t m_GraphicsQueueFamily = 0;

		std::vector<const char*> m_InstanceExtensions;
		std::vector<const char*> m_DeviceExtensions;

		nvrhi::vulkan::DeviceHandle m_VulkanNvrhiDevice;
		nvrhi::DeviceHandle m_Device; // Either m_VulkanNvrhiDevice or the validation wrapper around it.
		nvrhi::CommandListHandle m_BarrierCommandList;

		VkSwapchainKHR m_Swapchain = VK_NULL_HANDLE;
		VkFormat m_SwapchainVulkanFormat = VK_FORMAT_UNDEFINED;
		nvrhi::Format m_SwapchainFormat = nvrhi::Format::UNKNOWN;
		uint32_t m_SwapchainWidth = 0;
		uint32_t m_SwapchainHeight = 0;
		std::vector<SwapchainImage> m_SwapchainImages;
		uint32_t m_SwapchainIndex = 0;
		bool m_SwapchainDirty = false;
		bool m_FrameAcquired = false;
		bool m_VSync = true;

		std::vector<VkSemaphore> m_AcquireSemaphores;
		std::vector<VkSemaphore> m_PresentSemaphores;
		uint32_t m_AcquireSemaphoreIndex = 0;

		// Frame pacing: at most MaxFramesInFlight frames are queued on the GPU.
		std::deque<nvrhi::EventQueryHandle> m_FramesInFlight;
		std::vector<nvrhi::EventQueryHandle> m_QueryPool;

		std::string m_AdapterName;
		uint32_t m_MaxTextureSize = 0;
		std::atomic<uint64_t> m_ErrorCount = 0;
	};

}
