#include "stpch.h"
#include "Strata/Renderer/Renderer.h"

#include "Strata/Core/EmbeddedResources.h"

#include "Strata/Renderer/BindingSetCache.h"
#include "Strata/Renderer/Framebuffer.h"
#include "Strata/Renderer/GraphicsContext.h"
#include "Strata/Renderer/Renderer2D.h"
#include "Strata/Renderer/Texture.h"

namespace Strata {

	struct RendererData
	{
		GraphicsContext* Context = nullptr;
		nvrhi::DeviceHandle Device;

		nvrhi::CommandListHandle CommandList;
		bool CommandListOpen = false;
		uint64_t FrameIndex = 0;

		// Indexed by filter * 2 + wrap.
		std::array<nvrhi::SamplerHandle, 4> Samplers;

		Ref<Texture2D> WhiteTexture;
		Ref<Texture2D> FlatNormalTexture;

		// Presenting an off-screen framebuffer to the back buffer.
		nvrhi::ShaderHandle BlitVertexShader;
		nvrhi::ShaderHandle BlitFragmentShader;
		nvrhi::BindingLayoutHandle BlitBindingLayout;
		std::unordered_map<nvrhi::Format, nvrhi::GraphicsPipelineHandle> BlitPipelines;
		BindingSetCache BlitBindingSets;
	};

	static RendererData* s_Data = nullptr;

	void Renderer::Init(GraphicsContext& context)
	{
		ST_PROFILE_FUNCTION();

		ST_CORE_VERIFY(!s_Data, "The renderer is already initialized");

		s_Data = new RendererData();
		s_Data->Context = &context;
		s_Data->Device = context.GetDevice();
		s_Data->CommandList = s_Data->Device->createCommandList();

		for (const TextureFilter filter : { TextureFilter::Nearest, TextureFilter::Linear })
		{
			for (const TextureWrap wrap : { TextureWrap::Clamp, TextureWrap::Repeat })
			{
				const bool linear = filter == TextureFilter::Linear;
				const nvrhi::SamplerAddressMode addressMode = wrap == TextureWrap::Repeat ? nvrhi::SamplerAddressMode::Repeat : nvrhi::SamplerAddressMode::ClampToEdge;

				nvrhi::SamplerDesc samplerDesc;
				samplerDesc.minFilter = linear;
				samplerDesc.magFilter = linear;
				samplerDesc.mipFilter = false;
				samplerDesc.addressU = addressMode;
				samplerDesc.addressV = addressMode;
				samplerDesc.addressW = addressMode;

				s_Data->Samplers[(size_t)filter * 2 + (size_t)wrap] = s_Data->Device->createSampler(samplerDesc);
			}
		}

		TextureSpecification whiteSpecification;
		whiteSpecification.DebugName = "White";
		whiteSpecification.Filter = TextureFilter::Nearest;
		const uint8_t whitePixel[] = { 255, 255, 255, 255 };
		s_Data->WhiteTexture = Texture2D::Create(whiteSpecification, whitePixel);

		TextureSpecification normalSpecification;
		normalSpecification.DebugName = "FlatNormal";
		normalSpecification.Filter = TextureFilter::Nearest;
		const uint8_t normalPixel[] = { 128, 128, 255, 255 };
		s_Data->FlatNormalTexture = Texture2D::Create(normalSpecification, normalPixel);

		s_Data->BlitVertexShader = LoadShader("Blit.vert", nvrhi::ShaderType::Vertex);
		s_Data->BlitFragmentShader = LoadShader("Blit.frag", nvrhi::ShaderType::Pixel);

		nvrhi::BindingLayoutDesc blitLayoutDesc;
		blitLayoutDesc.visibility = nvrhi::ShaderType::Pixel;
		blitLayoutDesc.bindingOffsets = nvrhi::VulkanBindingOffsets().setShaderResourceOffset(0).setSamplerOffset(0).setConstantBufferOffset(0).setUnorderedAccessViewOffset(0);
		blitLayoutDesc.bindings = {
			nvrhi::BindingLayoutItem::Texture_SRV(0),
			nvrhi::BindingLayoutItem::Sampler(1)
		};
		s_Data->BlitBindingLayout = s_Data->Device->createBindingLayout(blitLayoutDesc);

		Renderer2D::Init();
	}

	void Renderer::Shutdown()
	{
		ST_PROFILE_FUNCTION();

		if (!s_Data)
			return;

		// Let the GPU finish everything that still refers to the resources released below.
		FlushAndWait();

		Renderer2D::Shutdown();

		nvrhi::DeviceHandle device = s_Data->Device;
		delete s_Data;
		s_Data = nullptr;

		device->waitForIdle();
		device->runGarbageCollection();
	}

	bool Renderer::IsInitialized()
	{
		return s_Data != nullptr;
	}

	GraphicsContext& Renderer::GetContext()
	{
		ST_CORE_VERIFY(s_Data, "The renderer is not initialized");
		return *s_Data->Context;
	}

	nvrhi::IDevice* Renderer::GetDevice()
	{
		ST_CORE_VERIFY(s_Data, "The renderer is not initialized");
		return s_Data->Device;
	}

	nvrhi::ICommandList* Renderer::GetCommandList()
	{
		ST_CORE_VERIFY(s_Data, "The renderer is not initialized");

		if (!s_Data->CommandListOpen)
		{
			s_Data->CommandList->open();
			s_Data->CommandListOpen = true;
		}

		return s_Data->CommandList;
	}

	uint64_t Renderer::GetFrameIndex()
	{
		return s_Data ? s_Data->FrameIndex : 0;
	}

	void Renderer::Flush()
	{
		ST_PROFILE_FUNCTION();

		if (!s_Data || !s_Data->CommandListOpen)
			return;

		s_Data->CommandList->close();
		s_Data->CommandListOpen = false;
		s_Data->Device->executeCommandList(s_Data->CommandList);
	}

	void Renderer::FlushAndWait()
	{
		ST_PROFILE_FUNCTION();

		if (!s_Data)
			return;

		Flush();
		s_Data->Device->waitForIdle();
	}

	void Renderer::BeginFrame()
	{
		ST_PROFILE_FUNCTION();

		if (!s_Data)
			return;

		nvrhi::IFramebuffer* backBuffer = s_Data->Context->GetCurrentFramebuffer();
		if (!backBuffer)
			return;

		ClearTexture(backBuffer->getDesc().colorAttachments[0].texture, { 0.0f, 0.0f, 0.0f, 1.0f });
	}

	void Renderer::EndFrame()
	{
		ST_PROFILE_FUNCTION();

		if (!s_Data)
			return;

		Flush();

		s_Data->FrameIndex++;
		s_Data->BlitBindingSets.Collect(s_Data->FrameIndex);
		Renderer2D::OnEndFrame();

		s_Data->Device->runGarbageCollection();
	}

	// Draws source into any nvrhi framebuffer: the window's back buffer or an off-screen target.
	static void BlitToTarget(const Ref<Framebuffer>& source, nvrhi::IFramebuffer* target, ScreenFit fit, const glm::vec4& borderColor)
	{
		const nvrhi::FramebufferInfoEx& targetInfo = target->getFramebufferInfo();
		if (targetInfo.colorFormats.empty() || targetInfo.width == 0 || targetInfo.height == 0)
			return;

		nvrhi::GraphicsPipelineHandle& pipeline = s_Data->BlitPipelines[targetInfo.colorFormats[0]];
		if (!pipeline)
		{
			nvrhi::GraphicsPipelineDesc pipelineDesc;
			pipelineDesc.primType = nvrhi::PrimitiveType::TriangleList;
			pipelineDesc.VS = s_Data->BlitVertexShader;
			pipelineDesc.PS = s_Data->BlitFragmentShader;
			pipelineDesc.bindingLayouts = { s_Data->BlitBindingLayout };
			pipelineDesc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
			pipelineDesc.renderState.depthStencilState.depthTestEnable = false;
			pipelineDesc.renderState.depthStencilState.depthWriteEnable = false;

			pipeline = s_Data->Device->createGraphicsPipeline(pipelineDesc, targetInfo);
			if (!pipeline)
			{
				ST_CORE_ERROR("Could not create the pipeline that copies framebuffers");
				return;
			}
		}

		const BindingSetCache::Key key = { source->GetColorAttachment(), source->GetSampler(), nullptr };
		nvrhi::IBindingSet* bindingSet = s_Data->BlitBindingSets.Find(key, s_Data->FrameIndex);
		if (!bindingSet)
		{
			nvrhi::BindingSetDesc bindingSetDesc;
			bindingSetDesc.bindings = {
				nvrhi::BindingSetItem::Texture_SRV(0, source->GetColorAttachment()),
				nvrhi::BindingSetItem::Sampler(1, source->GetSampler())
			};

			nvrhi::BindingSetHandle created = s_Data->Device->createBindingSet(bindingSetDesc, s_Data->BlitBindingLayout);
			if (!created)
				return;

			s_Data->BlitBindingSets.Insert(key, created, s_Data->FrameIndex);
			bindingSet = created;
		}

		// Destination rectangle inside the target.
		const float targetWidth = (float)targetInfo.width;
		const float targetHeight = (float)targetInfo.height;
		float width = targetWidth;
		float height = targetHeight;
		if (fit == ScreenFit::Letterbox)
		{
			const float scale = std::min(targetWidth / (float)source->GetWidth(), targetHeight / (float)source->GetHeight());
			width = std::round((float)source->GetWidth() * scale);
			height = std::round((float)source->GetHeight() * scale);
		}

		const float left = std::floor((targetWidth - width) * 0.5f);
		const float top = std::floor((targetHeight - height) * 0.5f);

		nvrhi::ICommandList* commandList = Renderer::GetCommandList();
		Renderer::ClearTexture(target->getDesc().colorAttachments[0].texture, { borderColor.r, borderColor.g, borderColor.b, 1.0f });

		nvrhi::GraphicsState state;
		state.pipeline = pipeline;
		state.framebuffer = target;
		state.viewport.addViewportAndScissorRect(nvrhi::Viewport(left, left + width, top, top + height, 0.0f, 1.0f));
		state.bindings = { bindingSet };
		commandList->setGraphicsState(state);

		nvrhi::DrawArguments arguments;
		arguments.vertexCount = 3;
		commandList->draw(arguments);
	}

	void Renderer::PresentToScreen(const Ref<Framebuffer>& source, ScreenFit fit, const glm::vec4& borderColor)
	{
		ST_PROFILE_FUNCTION();

		if (!s_Data || !source || !source->GetHandle())
			return;

		nvrhi::IFramebuffer* target = s_Data->Context->GetCurrentFramebuffer();
		if (!target)
			return;

		BlitToTarget(source, target, fit, borderColor);
	}

	void Renderer::Blit(const Ref<Framebuffer>& source, const Ref<Framebuffer>& target, ScreenFit fit, const glm::vec4& borderColor)
	{
		ST_PROFILE_FUNCTION();

		if (!s_Data)
			return;

		if (!source || !source->GetHandle() || !target || !target->GetHandle())
		{
			ST_CORE_ERROR("Renderer::Blit needs a valid source and target framebuffer");
			return;
		}

		if (source == target)
		{
			ST_CORE_ERROR("Renderer::Blit cannot copy framebuffer '{0}' onto itself", source->GetSpecification().DebugName);
			return;
		}

		BlitToTarget(source, target->GetHandle(), fit, borderColor);
	}

	void Renderer::ClearTexture(nvrhi::ITexture* texture, const glm::vec4& color)
	{
		if (!s_Data || !texture)
			return;

		nvrhi::ICommandList* commandList = GetCommandList();

		// Every other nvrhi command makes the command list hold on to the resources it uses
		// until the GPU is done with them. A clear only tracks the texture's state, through a
		// raw pointer: releasing the texture before the commands were submitted left that
		// pointer dangling. Requesting the state the clear needs anyway adds the reference.
		commandList->setTextureState(texture, nvrhi::AllSubresources, nvrhi::ResourceStates::CopyDest);
		commandList->clearTextureFloat(texture, nvrhi::AllSubresources, nvrhi::Color(color.r, color.g, color.b, color.a));
	}

	nvrhi::ShaderHandle Renderer::LoadShader(const std::string& name, nvrhi::ShaderType type)
	{
		ST_CORE_VERIFY(s_Data, "The renderer is not initialized");

		const std::string resourceName = "Shaders/" + name + ".spv";
		if (!EmbeddedResources::Exists(resourceName))
		{
			ST_CORE_ERROR("Built-in shader '{0}' does not exist", name);
			return nullptr;
		}

		const std::span<const uint8_t> binary = EmbeddedResources::Get(resourceName);

		nvrhi::ShaderDesc shaderDesc;
		shaderDesc.shaderType = type;
		shaderDesc.debugName = name;
		shaderDesc.entryName = "main";

		nvrhi::ShaderHandle shader = s_Data->Device->createShader(shaderDesc, binary.data(), binary.size());
		if (!shader)
			ST_CORE_ERROR("Could not create built-in shader '{0}'", name);

		return shader;
	}

	nvrhi::ISampler* Renderer::GetSampler(TextureFilter filter, TextureWrap wrap)
	{
		ST_CORE_VERIFY(s_Data, "The renderer is not initialized");
		return s_Data->Samplers[(size_t)filter * 2 + (size_t)wrap];
	}

	Ref<Texture2D> Renderer::GetWhiteTexture()
	{
		ST_CORE_VERIFY(s_Data, "The renderer is not initialized");
		return s_Data->WhiteTexture;
	}

	Ref<Texture2D> Renderer::GetFlatNormalTexture()
	{
		ST_CORE_VERIFY(s_Data, "The renderer is not initialized");
		return s_Data->FlatNormalTexture;
	}

}
