#include "stpch.h"
#include "Strata/Renderer/GraphicsContext.h"

#include "Platform/Vulkan/VulkanContext.h"

namespace Strata {

	Scope<GraphicsContext> GraphicsContext::Create(const GraphicsContextSpecification& specification)
	{
		Scope<VulkanContext> context = CreateScope<VulkanContext>();
		if (!context->Init(specification))
			return nullptr;

		return context;
	}

}
