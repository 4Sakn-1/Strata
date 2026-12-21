#include "stpch.h"
#include "Platform/Vulkan/VulkanContext.h"

#include "Strata/Core/Window.h"
#include "Strata/Utils/PlatformUtils.h"

// nvrhi's Vulkan backend talks to Vulkan through vulkan.hpp's default dynamic dispatcher. This
// file initializes that dispatcher and uses the same function table (through the plain C entry
// points) so there is exactly one way into the Vulkan loader.
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include <vulkan/vulkan.hpp>

#include <nvrhi/validation.h>

#include <GLFW/glfw3.h>

// The dispatcher's storage must be defined exactly once per program. nvrhi only does so when
// it is built as a shared library; Strata links it statically.
VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

namespace Strata {

	namespace {

		constexpr const char* c_ValidationLayerName = "VK_LAYER_KHRONOS_validation";

		// Says that the machine has no Vulkan to offer at all: no loader, no driver or no device.
		// A window cannot do without it, which is an error. A headless context is only needed to
		// render, and the application goes on without it and warns of that, as on a server.
		void ReportMissingVulkan(bool hasWindow, const char* message)
		{
			if (hasWindow)
				ST_CORE_ERROR("{0}", message);
			else
				ST_CORE_WARN("{0}", message);
		}

		auto& Vk()
		{
			return VULKAN_HPP_DEFAULT_DISPATCHER;
		}

		const char* ResultToString(VkResult result)
		{
			return nvrhi::vulkan::resultToString(result);
		}

		bool HasExtension(const std::vector<VkExtensionProperties>& extensions, const char* name)
		{
			for (const VkExtensionProperties& extension : extensions)
			{
				if (std::strcmp(extension.extensionName, name) == 0)
					return true;
			}
			return false;
		}

		std::vector<VkExtensionProperties> EnumerateDeviceExtensions(VkPhysicalDevice device)
		{
			uint32_t count = 0;
			Vk().vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
			std::vector<VkExtensionProperties> extensions(count);
			if (count > 0)
				Vk().vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data());
			extensions.resize(count);
			return extensions;
		}

		VKAPI_ATTR VkBool32 VKAPI_CALL VulkanDebugCallback(
			VkDebugUtilsMessageSeverityFlagBitsEXT severity,
			VkDebugUtilsMessageTypeFlagsEXT types,
			const VkDebugUtilsMessengerCallbackDataEXT* callbackData,
			void* userData)
		{
			VulkanContext* context = (VulkanContext*)userData;
			const char* message = callbackData && callbackData->pMessage ? callbackData->pMessage : "";

			if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
			{
				ST_CORE_ERROR("Vulkan validation: {0}", message);
				if (context)
					context->ReportError();
			}
			else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
			{
				ST_CORE_WARN("Vulkan validation: {0}", message);
			}

			return VK_FALSE;
		}

		// Forwards nvrhi diagnostics to the engine log.
		class MessageCallback : public nvrhi::IMessageCallback
		{
		public:
			explicit MessageCallback(VulkanContext* context)
				: m_Context(context)
			{
			}

			void message(nvrhi::MessageSeverity severity, const char* messageText) override
			{
				switch (severity)
				{
					case nvrhi::MessageSeverity::Info:
						ST_CORE_INFO("nvrhi: {0}", messageText);
						break;
					case nvrhi::MessageSeverity::Warning:
						ST_CORE_WARN("nvrhi: {0}", messageText);
						break;
					case nvrhi::MessageSeverity::Error:
						ST_CORE_ERROR("nvrhi: {0}", messageText);
						m_Context->ReportError();
						break;
					case nvrhi::MessageSeverity::Fatal:
						ST_CORE_CRITICAL("nvrhi: {0}", messageText);
						m_Context->ReportError();
						break;
				}
			}
		private:
			VulkanContext* m_Context;
		};

		// Higher is better. Zero means the device cannot run Strata.
		struct DeviceCandidate
		{
			VkPhysicalDevice Device = VK_NULL_HANDLE;
			uint32_t QueueFamily = 0;
			int Score = 0;
			std::string Name;
			uint32_t MaxTextureSize = 0;
		};

	}

	struct VulkanContext::Impl
	{
		Scope<vk::detail::DynamicLoader> Loader;
		Scope<MessageCallback> Messages;
	};

	VulkanContext::VulkanContext()
		: m_Impl(CreateScope<Impl>())
	{
	}

	VulkanContext::~VulkanContext()
	{
		Shutdown();
	}

	bool VulkanContext::Init(const GraphicsContextSpecification& specification)
	{
		ST_PROFILE_FUNCTION();

		m_Window = specification.TargetWindow ? (GLFWwindow*)specification.TargetWindow->GetNativeWindow() : nullptr;
		m_VSync = specification.VSync;
		m_ValidationRequested = specification.EnableValidation;
		m_Impl->Messages = CreateScope<MessageCallback>(this);

		if (!LoadVulkan() || !CreateInstance() || !CreateSurface() || !PickPhysicalDevice() || !CreateDevice())
		{
			Shutdown();
			return false;
		}

		if (m_Window && !CreateSwapchain())
		{
			Shutdown();
			return false;
		}

		ST_CORE_INFO("Graphics device: {0} (Vulkan 1.3{1})", m_AdapterName, m_ValidationLayerEnabled ? ", validation enabled" : "");
		return true;
	}

	bool VulkanContext::LoadVulkan()
	{
		try
		{
			m_Impl->Loader = CreateScope<vk::detail::DynamicLoader>();
		}
		catch (const std::exception&)
		{
			m_Impl->Loader.reset();
		}

		if (!m_Impl->Loader || !m_Impl->Loader->success())
		{
			ReportMissingVulkan(m_Window != nullptr, "The Vulkan loader library could not be found. Install a graphics driver with Vulkan 1.3 support.");
			return false;
		}

		const PFN_vkGetInstanceProcAddr getInstanceProcAddr = m_Impl->Loader->getProcAddress<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr");
		if (!getInstanceProcAddr)
		{
			ST_CORE_ERROR("The Vulkan loader library does not export vkGetInstanceProcAddr.");
			return false;
		}

		VULKAN_HPP_DEFAULT_DISPATCHER.init(getInstanceProcAddr);
		return true;
	}

	bool VulkanContext::CreateInstance()
	{
		uint32_t instanceVersion = VK_API_VERSION_1_0;
		if (Vk().vkEnumerateInstanceVersion)
			Vk().vkEnumerateInstanceVersion(&instanceVersion);

		if (instanceVersion < VK_API_VERSION_1_3)
		{
			ST_CORE_ERROR("Strata requires Vulkan 1.3 but only Vulkan {0}.{1} is available. Update the graphics driver.",
				VK_API_VERSION_MAJOR(instanceVersion), VK_API_VERSION_MINOR(instanceVersion));
			return false;
		}

		uint32_t extensionCount = 0;
		Vk().vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, nullptr);
		std::vector<VkExtensionProperties> availableExtensions(extensionCount);
		if (extensionCount > 0)
			Vk().vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, availableExtensions.data());
		availableExtensions.resize(extensionCount);

		uint32_t layerCount = 0;
		Vk().vkEnumerateInstanceLayerProperties(&layerCount, nullptr);
		std::vector<VkLayerProperties> availableLayers(layerCount);
		if (layerCount > 0)
			Vk().vkEnumerateInstanceLayerProperties(&layerCount, availableLayers.data());
		availableLayers.resize(layerCount);

		m_InstanceExtensions.clear();

		if (m_Window)
		{
			uint32_t glfwExtensionCount = 0;
			const char** glfwExtensions = glfwGetRequiredInstanceExtensions(&glfwExtensionCount);
			if (!glfwExtensions)
			{
				ST_CORE_ERROR("This system cannot present Vulkan images to a window.");
				return false;
			}

			for (uint32_t i = 0; i < glfwExtensionCount; i++)
				m_InstanceExtensions.push_back(glfwExtensions[i]);
		}

		// MoltenVK (macOS) is a "portability" implementation that is hidden unless asked for.
		VkInstanceCreateFlags instanceFlags = 0;
		if (HasExtension(availableExtensions, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME))
		{
			m_InstanceExtensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
			instanceFlags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
		}

		std::vector<const char*> layers;
		if (m_ValidationRequested)
		{
			bool validationAvailable = false;
			for (const VkLayerProperties& layer : availableLayers)
			{
				if (std::strcmp(layer.layerName, c_ValidationLayerName) == 0)
				{
					validationAvailable = true;
					break;
				}
			}

			if (validationAvailable)
			{
				layers.push_back(c_ValidationLayerName);
				m_ValidationLayerEnabled = true;
			}
			else
			{
				ST_CORE_WARN("Vulkan validation was requested but {0} is not installed. Install the Vulkan SDK to enable it.", c_ValidationLayerName);
			}

			if (HasExtension(availableExtensions, VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
			{
				m_InstanceExtensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
				m_DebugUtilsEnabled = true;
			}
		}

		VkApplicationInfo applicationInfo{};
		applicationInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
		applicationInfo.pApplicationName = "Strata";
		applicationInfo.applicationVersion = VK_MAKE_API_VERSION(0, 1, 0, 0);
		applicationInfo.pEngineName = "Strata";
		applicationInfo.engineVersion = VK_MAKE_API_VERSION(0, 1, 0, 0);
		applicationInfo.apiVersion = VK_API_VERSION_1_3;

		VkInstanceCreateInfo createInfo{};
		createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
		createInfo.flags = instanceFlags;
		createInfo.pApplicationInfo = &applicationInfo;
		createInfo.enabledLayerCount = (uint32_t)layers.size();
		createInfo.ppEnabledLayerNames = layers.data();
		createInfo.enabledExtensionCount = (uint32_t)m_InstanceExtensions.size();
		createInfo.ppEnabledExtensionNames = m_InstanceExtensions.data();

		const VkResult result = Vk().vkCreateInstance(&createInfo, nullptr, &m_Instance);
		if (result == VK_ERROR_INCOMPATIBLE_DRIVER)
		{
			// The loader found no driver of Vulkan.
			ReportMissingVulkan(m_Window != nullptr, "No Vulkan driver is installed. Install a graphics driver with Vulkan 1.3 support.");
			m_Instance = VK_NULL_HANDLE;
			return false;
		}
		if (result != VK_SUCCESS)
		{
			ST_CORE_ERROR("Could not create the Vulkan instance: {0}", ResultToString(result));
			m_Instance = VK_NULL_HANDLE;
			return false;
		}

		VULKAN_HPP_DEFAULT_DISPATCHER.init(vk::Instance(m_Instance));

		if (m_DebugUtilsEnabled)
		{
			VkDebugUtilsMessengerCreateInfoEXT messengerInfo{};
			messengerInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
			messengerInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
			messengerInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
			messengerInfo.pfnUserCallback = VulkanDebugCallback;
			messengerInfo.pUserData = this;

			const VkResult messengerResult = Vk().vkCreateDebugUtilsMessengerEXT(m_Instance, &messengerInfo, nullptr, &m_DebugMessenger);
			if (messengerResult != VK_SUCCESS)
			{
				ST_CORE_WARN("Could not create the Vulkan debug messenger: {0}", ResultToString(messengerResult));
				m_DebugMessenger = VK_NULL_HANDLE;
			}
		}

		return true;
	}

	bool VulkanContext::CreateSurface()
	{
		if (!m_Window)
			return true;

		const VkResult result = glfwCreateWindowSurface(m_Instance, m_Window, nullptr, &m_Surface);
		if (result != VK_SUCCESS)
		{
			ST_CORE_ERROR("Could not create the window surface: {0}", ResultToString(result));
			m_Surface = VK_NULL_HANDLE;
			return false;
		}

		return true;
	}

	bool VulkanContext::PickPhysicalDevice()
	{
		uint32_t deviceCount = 0;
		Vk().vkEnumeratePhysicalDevices(m_Instance, &deviceCount, nullptr);
		std::vector<VkPhysicalDevice> devices(deviceCount);
		if (deviceCount > 0)
			Vk().vkEnumeratePhysicalDevices(m_Instance, &deviceCount, devices.data());
		devices.resize(deviceCount);

		if (devices.empty())
		{
			ReportMissingVulkan(m_Window != nullptr, "No Vulkan capable graphics device was found.");
			return false;
		}

		// STRATA_GPU selects a device by (part of) its name, e.g. "llvmpipe" for software rendering.
		const std::string preferredName = PlatformUtils::GetEnvironment("STRATA_GPU");

		std::vector<DeviceCandidate> candidates;
		std::string rejections;

		for (VkPhysicalDevice device : devices)
		{
			VkPhysicalDeviceProperties properties;
			Vk().vkGetPhysicalDeviceProperties(device, &properties);

			auto reject = [&](const char* reason)
			{
				rejections += fmt::format("\n  {0}: {1}", properties.deviceName, reason);
			};

			if (properties.apiVersion < VK_API_VERSION_1_3)
			{
				reject("does not support Vulkan 1.3");
				continue;
			}

			VkPhysicalDeviceVulkan13Features features13{};
			features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
			VkPhysicalDeviceVulkan12Features features12{};
			features12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
			features12.pNext = &features13;
			VkPhysicalDeviceFeatures2 features2{};
			features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
			features2.pNext = &features12;
			Vk().vkGetPhysicalDeviceFeatures2(device, &features2);

			// Shaders compiled for Vulkan 1.3 turn discard into a demotion to a helper invocation.
			if (!features13.dynamicRendering || !features13.synchronization2 || !features13.shaderDemoteToHelperInvocation || !features12.timelineSemaphore)
			{
				reject("is missing dynamic rendering, synchronization2, demotion to helper invocations or timeline semaphores");
				continue;
			}

			if (m_Surface != VK_NULL_HANDLE && !HasExtension(EnumerateDeviceExtensions(device), VK_KHR_SWAPCHAIN_EXTENSION_NAME))
			{
				reject("cannot present to a window");
				continue;
			}

			uint32_t queueFamilyCount = 0;
			Vk().vkGetPhysicalDeviceQueueFamilyProperties(device, &queueFamilyCount, nullptr);
			std::vector<VkQueueFamilyProperties> queueFamilies(queueFamilyCount);
			if (queueFamilyCount > 0)
				Vk().vkGetPhysicalDeviceQueueFamilyProperties(device, &queueFamilyCount, queueFamilies.data());

			bool foundQueue = false;
			uint32_t queueFamily = 0;
			for (uint32_t i = 0; i < queueFamilyCount; i++)
			{
				if (!(queueFamilies[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) || queueFamilies[i].queueCount == 0)
					continue;

				if (m_Surface != VK_NULL_HANDLE)
				{
					VkBool32 presentSupported = VK_FALSE;
					Vk().vkGetPhysicalDeviceSurfaceSupportKHR(device, i, m_Surface, &presentSupported);
					if (!presentSupported)
						continue;
				}

				foundQueue = true;
				queueFamily = i;
				break;
			}

			if (!foundQueue)
			{
				reject("has no suitable graphics queue");
				continue;
			}

			DeviceCandidate candidate;
			candidate.Device = device;
			candidate.QueueFamily = queueFamily;
			candidate.Name = properties.deviceName;
			candidate.MaxTextureSize = properties.limits.maxImageDimension2D;

			switch (properties.deviceType)
			{
				case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:   candidate.Score = 1000; break;
				case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: candidate.Score = 500; break;
				case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:    candidate.Score = 250; break;
				case VK_PHYSICAL_DEVICE_TYPE_CPU:            candidate.Score = 50; break;
				default:                                     candidate.Score = 10; break;
			}

			if (!preferredName.empty() && candidate.Name.find(preferredName) != std::string::npos)
				candidate.Score += 100000;

			candidates.push_back(std::move(candidate));
		}

		if (candidates.empty())
		{
			ST_CORE_ERROR("No graphics device meets Strata's requirements (Vulkan 1.3):{0}", rejections);
			return false;
		}

		const DeviceCandidate& best = *std::max_element(candidates.begin(), candidates.end(),
			[](const DeviceCandidate& a, const DeviceCandidate& b) { return a.Score < b.Score; });

		m_PhysicalDevice = best.Device;
		m_GraphicsQueueFamily = best.QueueFamily;
		m_AdapterName = best.Name;
		m_MaxTextureSize = best.MaxTextureSize;
		return true;
	}

	bool VulkanContext::CreateDevice()
	{
		const std::vector<VkExtensionProperties> availableExtensions = EnumerateDeviceExtensions(m_PhysicalDevice);

		m_DeviceExtensions.clear();
		if (m_Surface != VK_NULL_HANDLE)
			m_DeviceExtensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);

		// Required by the specification whenever a portability implementation exposes it.
		if (HasExtension(availableExtensions, "VK_KHR_portability_subset"))
			m_DeviceExtensions.push_back("VK_KHR_portability_subset");

		VkPhysicalDeviceFeatures supportedFeatures;
		Vk().vkGetPhysicalDeviceFeatures(m_PhysicalDevice, &supportedFeatures);

		VkPhysicalDeviceVulkan13Features features13{};
		features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
		features13.dynamicRendering = VK_TRUE;
		features13.synchronization2 = VK_TRUE;
		features13.shaderDemoteToHelperInvocation = VK_TRUE;

		VkPhysicalDeviceVulkan12Features features12{};
		features12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
		features12.timelineSemaphore = VK_TRUE;
		features12.pNext = &features13;

		VkPhysicalDeviceFeatures2 features2{};
		features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
		features2.features.samplerAnisotropy = supportedFeatures.samplerAnisotropy;
		features2.pNext = &features12;

		const float queuePriority = 1.0f;
		VkDeviceQueueCreateInfo queueInfo{};
		queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
		queueInfo.queueFamilyIndex = m_GraphicsQueueFamily;
		queueInfo.queueCount = 1;
		queueInfo.pQueuePriorities = &queuePriority;

		VkDeviceCreateInfo createInfo{};
		createInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
		createInfo.pNext = &features2;
		createInfo.queueCreateInfoCount = 1;
		createInfo.pQueueCreateInfos = &queueInfo;
		createInfo.enabledExtensionCount = (uint32_t)m_DeviceExtensions.size();
		createInfo.ppEnabledExtensionNames = m_DeviceExtensions.data();

		const VkResult result = Vk().vkCreateDevice(m_PhysicalDevice, &createInfo, nullptr, &m_VulkanDevice);
		if (result != VK_SUCCESS)
		{
			ST_CORE_ERROR("Could not create the Vulkan device: {0}", ResultToString(result));
			m_VulkanDevice = VK_NULL_HANDLE;
			return false;
		}

		VULKAN_HPP_DEFAULT_DISPATCHER.init(vk::Device(m_VulkanDevice));

		Vk().vkGetDeviceQueue(m_VulkanDevice, m_GraphicsQueueFamily, 0, &m_GraphicsQueue);

		nvrhi::vulkan::DeviceDesc deviceDesc;
		deviceDesc.errorCB = m_Impl->Messages.get();
		deviceDesc.instance = m_Instance;
		deviceDesc.physicalDevice = m_PhysicalDevice;
		deviceDesc.device = m_VulkanDevice;
		deviceDesc.graphicsQueue = m_GraphicsQueue;
		deviceDesc.graphicsQueueIndex = (int)m_GraphicsQueueFamily;
		deviceDesc.transferQueue = VK_NULL_HANDLE;
		deviceDesc.computeQueue = VK_NULL_HANDLE;
		deviceDesc.instanceExtensions = m_InstanceExtensions.data();
		deviceDesc.numInstanceExtensions = m_InstanceExtensions.size();
		deviceDesc.deviceExtensions = m_DeviceExtensions.data();
		deviceDesc.numDeviceExtensions = m_DeviceExtensions.size();

		m_VulkanNvrhiDevice = nvrhi::vulkan::createDevice(deviceDesc);
		if (!m_VulkanNvrhiDevice)
		{
			ST_CORE_ERROR("Could not create the nvrhi device.");
			return false;
		}

		// nvrhi's own validation catches API misuse that the Vulkan layers cannot see.
		if (m_ValidationRequested)
			m_Device = nvrhi::validation::createValidationLayer(m_VulkanNvrhiDevice);
		else
			m_Device = m_VulkanNvrhiDevice;

		m_BarrierCommandList = m_Device->createCommandList();
		return true;
	}

	bool VulkanContext::CreateSwapchain()
	{
		ST_PROFILE_FUNCTION();

		m_SwapchainDirty = false;

		VkSurfaceCapabilitiesKHR capabilities;
		VkResult result = Vk().vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_PhysicalDevice, m_Surface, &capabilities);
		if (result != VK_SUCCESS)
		{
			ST_CORE_ERROR("Could not query the window surface: {0}", ResultToString(result));
			return false;
		}

		VkExtent2D extent = capabilities.currentExtent;
		if (extent.width == std::numeric_limits<uint32_t>::max())
		{
			int width = 0, height = 0;
			glfwGetFramebufferSize(m_Window, &width, &height);
			extent.width = std::clamp((uint32_t)std::max(width, 0), capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
			extent.height = std::clamp((uint32_t)std::max(height, 0), capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
		}

		if (extent.width == 0 || extent.height == 0)
		{
			// Minimized: there is nothing to present to. The swap chain is created on the next resize.
			DestroySwapchain();
			return true;
		}

		uint32_t formatCount = 0;
		Vk().vkGetPhysicalDeviceSurfaceFormatsKHR(m_PhysicalDevice, m_Surface, &formatCount, nullptr);
		std::vector<VkSurfaceFormatKHR> formats(formatCount);
		if (formatCount > 0)
			Vk().vkGetPhysicalDeviceSurfaceFormatsKHR(m_PhysicalDevice, m_Surface, &formatCount, formats.data());

		// Strata blends in gamma space, so the back buffer is a plain UNORM format.
		VkSurfaceFormatKHR surfaceFormat = {};
		nvrhi::Format nvrhiFormat = nvrhi::Format::UNKNOWN;
		for (const VkSurfaceFormatKHR& candidate : formats)
		{
			if (candidate.colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
				continue;

			if (candidate.format == VK_FORMAT_B8G8R8A8_UNORM)
			{
				surfaceFormat = candidate;
				nvrhiFormat = nvrhi::Format::BGRA8_UNORM;
				break;
			}

			if (candidate.format == VK_FORMAT_R8G8B8A8_UNORM && nvrhiFormat == nvrhi::Format::UNKNOWN)
			{
				surfaceFormat = candidate;
				nvrhiFormat = nvrhi::Format::RGBA8_UNORM;
			}
		}

		if (nvrhiFormat == nvrhi::Format::UNKNOWN)
		{
			ST_CORE_ERROR("The window surface supports neither BGRA8 nor RGBA8 back buffers.");
			return false;
		}

		uint32_t presentModeCount = 0;
		Vk().vkGetPhysicalDeviceSurfacePresentModesKHR(m_PhysicalDevice, m_Surface, &presentModeCount, nullptr);
		std::vector<VkPresentModeKHR> presentModes(presentModeCount);
		if (presentModeCount > 0)
			Vk().vkGetPhysicalDeviceSurfacePresentModesKHR(m_PhysicalDevice, m_Surface, &presentModeCount, presentModes.data());

		auto hasPresentMode = [&](VkPresentModeKHR mode)
		{
			return std::find(presentModes.begin(), presentModes.end(), mode) != presentModes.end();
		};

		// FIFO is always available and is what "vsync on" means. On Wayland it waits in every
		// present for the compositor to ask for the next frame, which it never does for a window
		// that is not shown: such a window, whose frames nobody sees, presents without vsync.
		const bool hiddenOnWayland = glfwGetPlatform() == GLFW_PLATFORM_WAYLAND && glfwGetWindowAttrib(m_Window, GLFW_VISIBLE) == GLFW_FALSE;
		VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
		if (!m_VSync || hiddenOnWayland)
		{
			if (hasPresentMode(VK_PRESENT_MODE_MAILBOX_KHR))
				presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
			else if (hasPresentMode(VK_PRESENT_MODE_IMMEDIATE_KHR))
				presentMode = VK_PRESENT_MODE_IMMEDIATE_KHR;
		}

		uint32_t imageCount = capabilities.minImageCount + 1;
		if (capabilities.maxImageCount > 0)
			imageCount = std::min(imageCount, capabilities.maxImageCount);

		VkCompositeAlphaFlagBitsKHR compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
		if (!(capabilities.supportedCompositeAlpha & compositeAlpha))
		{
			for (const VkCompositeAlphaFlagBitsKHR candidate : { VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR })
			{
				if (capabilities.supportedCompositeAlpha & candidate)
				{
					compositeAlpha = candidate;
					break;
				}
			}
		}

		// The previous swap chain must be idle before its images are released.
		WaitForIdle();
		DestroySwapchainResources();

		const VkSwapchainKHR oldSwapchain = m_Swapchain;

		VkSwapchainCreateInfoKHR createInfo{};
		createInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
		createInfo.surface = m_Surface;
		createInfo.minImageCount = imageCount;
		createInfo.imageFormat = surfaceFormat.format;
		createInfo.imageColorSpace = surfaceFormat.colorSpace;
		createInfo.imageExtent = extent;
		createInfo.imageArrayLayers = 1;
		createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
		createInfo.preTransform = capabilities.currentTransform;
		createInfo.compositeAlpha = compositeAlpha;
		createInfo.presentMode = presentMode;
		createInfo.clipped = VK_TRUE;
		createInfo.oldSwapchain = oldSwapchain;

		VkSwapchainKHR swapchain = VK_NULL_HANDLE;
		result = Vk().vkCreateSwapchainKHR(m_VulkanDevice, &createInfo, nullptr, &swapchain);

		if (oldSwapchain != VK_NULL_HANDLE)
			Vk().vkDestroySwapchainKHR(m_VulkanDevice, oldSwapchain, nullptr);
		m_Swapchain = VK_NULL_HANDLE;

		if (result != VK_SUCCESS)
		{
			ST_CORE_ERROR("Could not create the swap chain: {0}", ResultToString(result));
			return false;
		}

		m_Swapchain = swapchain;
		m_SwapchainVulkanFormat = surfaceFormat.format;
		m_SwapchainFormat = nvrhiFormat;
		m_SwapchainWidth = extent.width;
		m_SwapchainHeight = extent.height;

		uint32_t actualImageCount = 0;
		Vk().vkGetSwapchainImagesKHR(m_VulkanDevice, m_Swapchain, &actualImageCount, nullptr);
		std::vector<VkImage> images(actualImageCount);
		Vk().vkGetSwapchainImagesKHR(m_VulkanDevice, m_Swapchain, &actualImageCount, images.data());

		m_SwapchainImages.resize(actualImageCount);
		for (uint32_t i = 0; i < actualImageCount; i++)
		{
			nvrhi::TextureDesc textureDesc;
			textureDesc.width = extent.width;
			textureDesc.height = extent.height;
			textureDesc.format = m_SwapchainFormat;
			textureDesc.debugName = "Swap chain image";
			textureDesc.initialState = nvrhi::ResourceStates::Present;
			textureDesc.keepInitialState = true;
			textureDesc.isRenderTarget = true;

			SwapchainImage& swapchainImage = m_SwapchainImages[i];
			swapchainImage.Image = images[i];
			swapchainImage.Texture = m_Device->createHandleForNativeTexture(nvrhi::ObjectTypes::VK_Image, nvrhi::Object(images[i]), textureDesc);
			swapchainImage.Framebuffer = m_Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(swapchainImage.Texture));
		}

		// One more acquire semaphore than frames in flight guarantees a free one every frame.
		const size_t acquireSemaphoreCount = std::max<size_t>(MaxFramesInFlight + 1, actualImageCount);
		VkSemaphoreCreateInfo semaphoreInfo{};
		semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

		m_AcquireSemaphores.resize(acquireSemaphoreCount, VK_NULL_HANDLE);
		for (VkSemaphore& semaphore : m_AcquireSemaphores)
			Vk().vkCreateSemaphore(m_VulkanDevice, &semaphoreInfo, nullptr, &semaphore);

		m_PresentSemaphores.resize(actualImageCount, VK_NULL_HANDLE);
		for (VkSemaphore& semaphore : m_PresentSemaphores)
			Vk().vkCreateSemaphore(m_VulkanDevice, &semaphoreInfo, nullptr, &semaphore);

		m_AcquireSemaphoreIndex = 0;
		m_SwapchainIndex = 0;
		return true;
	}

	void VulkanContext::DestroySwapchainResources()
	{
		m_SwapchainImages.clear();
		m_FramesInFlight.clear();

		if (m_Device)
			m_Device->runGarbageCollection();

		if (m_VulkanDevice != VK_NULL_HANDLE)
		{
			for (VkSemaphore semaphore : m_AcquireSemaphores)
			{
				if (semaphore != VK_NULL_HANDLE)
					Vk().vkDestroySemaphore(m_VulkanDevice, semaphore, nullptr);
			}

			for (VkSemaphore semaphore : m_PresentSemaphores)
			{
				if (semaphore != VK_NULL_HANDLE)
					Vk().vkDestroySemaphore(m_VulkanDevice, semaphore, nullptr);
			}
		}

		m_AcquireSemaphores.clear();
		m_PresentSemaphores.clear();
		m_FrameAcquired = false;
	}

	void VulkanContext::DestroySwapchain()
	{
		if (m_Swapchain == VK_NULL_HANDLE)
			return;

		WaitForIdle();
		DestroySwapchainResources();

		Vk().vkDestroySwapchainKHR(m_VulkanDevice, m_Swapchain, nullptr);
		m_Swapchain = VK_NULL_HANDLE;
		m_SwapchainWidth = 0;
		m_SwapchainHeight = 0;
	}

	bool VulkanContext::BeginFrame()
	{
		ST_PROFILE_FUNCTION();

		if (m_Surface == VK_NULL_HANDLE)
			return false;

		if (m_Swapchain == VK_NULL_HANDLE || m_SwapchainDirty)
		{
			if (!CreateSwapchain() || m_Swapchain == VK_NULL_HANDLE)
				return false;
		}

		constexpr int c_MaxAcquireAttempts = 3;
		VkResult result = VK_ERROR_OUT_OF_DATE_KHR;
		VkSemaphore semaphore = VK_NULL_HANDLE;

		for (int attempt = 0; attempt < c_MaxAcquireAttempts; attempt++)
		{
			semaphore = m_AcquireSemaphores[m_AcquireSemaphoreIndex];
			result = Vk().vkAcquireNextImageKHR(m_VulkanDevice, m_Swapchain, std::numeric_limits<uint64_t>::max(), semaphore, VK_NULL_HANDLE, &m_SwapchainIndex);
			if (result != VK_ERROR_OUT_OF_DATE_KHR)
				break;

			// The surface changed (typically a resize): rebuild the swap chain and try again.
			if (!CreateSwapchain() || m_Swapchain == VK_NULL_HANDLE)
				return false;
		}

		if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
		{
			if (result != VK_ERROR_OUT_OF_DATE_KHR)
				ST_CORE_ERROR("Could not acquire a swap chain image: {0}", ResultToString(result));
			return false;
		}

		if (result == VK_SUBOPTIMAL_KHR)
			m_SwapchainDirty = true;

		m_AcquireSemaphoreIndex = (m_AcquireSemaphoreIndex + 1) % (uint32_t)m_AcquireSemaphores.size();
		m_VulkanNvrhiDevice->queueWaitForSemaphore(nvrhi::CommandQueue::Graphics, semaphore, 0);
		m_FrameAcquired = true;
		return true;
	}

	void VulkanContext::Present()
	{
		ST_PROFILE_FUNCTION();

		if (!m_FrameAcquired)
			return;

		m_FrameAcquired = false;

		const VkSemaphore semaphore = m_PresentSemaphores[m_SwapchainIndex];
		m_VulkanNvrhiDevice->queueSignalSemaphore(nvrhi::CommandQueue::Graphics, semaphore, 0);

		// nvrhi signals queued semaphores with its next submission; an empty command list provides one.
		m_BarrierCommandList->open();
		m_BarrierCommandList->close();
		m_Device->executeCommandList(m_BarrierCommandList);

		VkPresentInfoKHR presentInfo{};
		presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
		presentInfo.waitSemaphoreCount = 1;
		presentInfo.pWaitSemaphores = &semaphore;
		presentInfo.swapchainCount = 1;
		presentInfo.pSwapchains = &m_Swapchain;
		presentInfo.pImageIndices = &m_SwapchainIndex;

		const VkResult result = Vk().vkQueuePresentKHR(m_GraphicsQueue, &presentInfo);
		if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
			m_SwapchainDirty = true;
		else if (result != VK_SUCCESS)
			ST_CORE_ERROR("Could not present the frame: {0}", ResultToString(result));

		// Frame pacing: never let the CPU run more than MaxFramesInFlight frames ahead of the GPU.
		nvrhi::EventQueryHandle query;
		if (!m_QueryPool.empty())
		{
			query = m_QueryPool.back();
			m_QueryPool.pop_back();
		}
		else
		{
			query = m_Device->createEventQuery();
		}

		m_Device->resetEventQuery(query);
		m_Device->setEventQuery(query, nvrhi::CommandQueue::Graphics);
		m_FramesInFlight.push_back(query);

		while (m_FramesInFlight.size() > MaxFramesInFlight)
		{
			nvrhi::EventQueryHandle oldest = m_FramesInFlight.front();
			m_FramesInFlight.pop_front();

			m_Device->waitEventQuery(oldest);
			m_QueryPool.push_back(oldest);
		}
	}

	nvrhi::IFramebuffer* VulkanContext::GetCurrentFramebuffer()
	{
		if (!m_FrameAcquired || m_SwapchainIndex >= m_SwapchainImages.size())
			return nullptr;

		return m_SwapchainImages[m_SwapchainIndex].Framebuffer;
	}

	void VulkanContext::Resize(uint32_t width, uint32_t height)
	{
		if (m_Surface == VK_NULL_HANDLE)
			return;

		if (width != m_SwapchainWidth || height != m_SwapchainHeight)
			m_SwapchainDirty = true;
	}

	void VulkanContext::SetVSync(bool enabled)
	{
		if (m_VSync == enabled)
			return;

		m_VSync = enabled;
		m_SwapchainDirty = true;
	}

	void VulkanContext::WaitForIdle()
	{
		if (m_Device)
			m_Device->waitForIdle();
	}

	void VulkanContext::Shutdown()
	{
		ST_PROFILE_FUNCTION();

		if (m_Device)
			m_Device->waitForIdle();

		DestroySwapchainResources();
		m_QueryPool.clear();
		m_BarrierCommandList = nullptr;

		if (m_Device)
			m_Device->runGarbageCollection();

		if (m_Swapchain != VK_NULL_HANDLE)
		{
			Vk().vkDestroySwapchainKHR(m_VulkanDevice, m_Swapchain, nullptr);
			m_Swapchain = VK_NULL_HANDLE;
		}

		// The nvrhi device must be released before the Vulkan device it was created from.
		m_Device = nullptr;
		m_VulkanNvrhiDevice = nullptr;

		if (m_VulkanDevice != VK_NULL_HANDLE)
		{
			Vk().vkDestroyDevice(m_VulkanDevice, nullptr);
			m_VulkanDevice = VK_NULL_HANDLE;
		}

		if (m_Surface != VK_NULL_HANDLE)
		{
			Vk().vkDestroySurfaceKHR(m_Instance, m_Surface, nullptr);
			m_Surface = VK_NULL_HANDLE;
		}

		if (m_DebugMessenger != VK_NULL_HANDLE)
		{
			Vk().vkDestroyDebugUtilsMessengerEXT(m_Instance, m_DebugMessenger, nullptr);
			m_DebugMessenger = VK_NULL_HANDLE;
		}

		if (m_Instance != VK_NULL_HANDLE)
		{
			Vk().vkDestroyInstance(m_Instance, nullptr);
			m_Instance = VK_NULL_HANDLE;
		}

		m_PhysicalDevice = VK_NULL_HANDLE;
		m_GraphicsQueue = VK_NULL_HANDLE;
		m_Impl->Loader.reset();
	}

}
