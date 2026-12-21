#include "stpch.h"
#include "Strata/ImGui/ImGuiRenderer.h"

#include "Strata/Renderer/Framebuffer.h"
#include "Strata/Renderer/Renderer.h"
#include "Strata/Renderer/Texture.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <iterator>

namespace Strata {

	namespace {

		// Maps the coordinates of ImGui to clip space (see ImGui.vert).
		struct TransformData
		{
			glm::vec2 Scale;
			glm::vec2 Translation;
		};

		// What the draw callbacks of ImGui change while Render goes through the draw lists.
		struct RenderState
		{
			// Null samples every texture the way it says.
			nvrhi::ISampler* Sampler = nullptr;
		};

		constexpr size_t c_MinVertexCapacity = 4096;
		constexpr size_t c_MinIndexCapacity = 8192;

		// The identifiers of GetTextureID have the highest bit set, the frame they belong to in
		// the bits above the lowest 32 and their index in those. ImGui's textures count from 1.
		constexpr ImTextureID c_FrameTextureFlag = (ImTextureID)1 << 63;
		constexpr uint32_t c_FrameMask = 0x7FFFFFFF;

		RenderState& GetRenderState()
		{
			void* state = ImGui::GetPlatformIO().Renderer_RenderState;
			ST_CORE_VERIFY(state, "The draw callbacks of ImGuiRenderer work only while it draws");
			return *(RenderState*)state;
		}

		void ResetRenderState(const ImDrawList*, const ImDrawCmd*)
		{
			GetRenderState().Sampler = nullptr;
		}

		void SetSamplerLinear(const ImDrawList*, const ImDrawCmd*)
		{
			GetRenderState().Sampler = Renderer::GetSampler(TextureFilter::Linear, TextureWrap::Clamp);
		}

		void SetSamplerNearest(const ImDrawList*, const ImDrawCmd*)
		{
			GetRenderState().Sampler = Renderer::GetSampler(TextureFilter::Nearest, TextureWrap::Clamp);
		}

		// Points the draw callbacks at the state of a Render while it draws.
		class ScopedRenderState
		{
		public:
			explicit ScopedRenderState(RenderState& state) { ImGui::GetPlatformIO().Renderer_RenderState = &state; }
			~ScopedRenderState() { ImGui::GetPlatformIO().Renderer_RenderState = nullptr; }

			ScopedRenderState(const ScopedRenderState&) = delete;
			ScopedRenderState& operator=(const ScopedRenderState&) = delete;
		};

		// The texels of a region of an ImGui texture in the format of the engine: RGBA8 with
		// premultiplied alpha.
		std::vector<uint8_t> ConvertPixels(ImTextureData& texture, int x, int y, int width, int height)
		{
			std::vector<uint8_t> pixels((size_t)width * height * 4);
			uint8_t* destination = pixels.data();
			for (int row = 0; row < height; row++)
			{
				const uint8_t* source = (const uint8_t*)texture.GetPixelsAt(x, y + row);
				for (int column = 0; column < width; column++, destination += 4)
				{
					if (texture.Format == ImTextureFormat_Alpha8)
					{
						// White, as far as the texel covers it.
						const uint8_t alpha = source[column];
						destination[0] = destination[1] = destination[2] = destination[3] = alpha;
						continue;
					}

					// Rounded division by 255, as Image::PremultiplyAlpha does it.
					const uint8_t* texel = source + (size_t)column * 4;
					const uint32_t alpha = texel[3];
					for (int channel = 0; channel < 3; channel++)
						destination[channel] = (uint8_t)((texel[channel] * alpha + 127) / 255);
					destination[3] = (uint8_t)alpha;
				}
			}
			return pixels;
		}

	}

	ImGuiRenderer::ImGuiRenderer()
		: m_Context(ImGui::GetCurrentContext())
	{
		ST_PROFILE_FUNCTION();

		ST_CORE_VERIFY(m_Context, "An ImGuiRenderer needs a current ImGui context");
		ST_CORE_VERIFY(Renderer::IsInitialized(), "An ImGuiRenderer needs an initialized Renderer");
		ST_CORE_VERIFY(!ImGui::GetIO().BackendRendererName, "The ImGui context has a renderer already");

		CreatePipeline();

		ImGuiIO& io = ImGui::GetIO();
		io.BackendRendererName = "Strata";
		// Meshes of more than 65536 vertices with 16-bit indices, and textures that are made
		// and updated when ImGui needs them.
		io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;

		ImGuiPlatformIO& platformIO = ImGui::GetPlatformIO();
		platformIO.Renderer_TextureMaxWidth = MaxTextureSize;
		platformIO.Renderer_TextureMaxHeight = MaxTextureSize;
		platformIO.DrawCallback_ResetRenderState = ResetRenderState;
		platformIO.DrawCallback_SetSamplerLinear = SetSamplerLinear;
		platformIO.DrawCallback_SetSamplerNearest = SetSamplerNearest;
	}

	ImGuiRenderer::~ImGuiRenderer()
	{
		ST_PROFILE_FUNCTION();

		ImGuiContext* current = ImGui::GetCurrentContext();
		ImGui::SetCurrentContext(m_Context);

		// ImGui asks for them again when a renderer takes the context over.
		for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
			if (m_Textures.contains(texture->GetTexID()))
				DestroyTexture(*texture);

		ImGuiIO& io = ImGui::GetIO();
		io.BackendRendererName = nullptr;
		io.BackendFlags &= ~(ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures);

		ImGuiPlatformIO& platformIO = ImGui::GetPlatformIO();
		platformIO.Renderer_TextureMaxWidth = 0;
		platformIO.Renderer_TextureMaxHeight = 0;
		platformIO.DrawCallback_ResetRenderState = nullptr;
		platformIO.DrawCallback_SetSamplerLinear = nullptr;
		platformIO.DrawCallback_SetSamplerNearest = nullptr;

		ImGui::SetCurrentContext(current);
	}

	void ImGuiRenderer::Render(ImDrawData& drawData, const Ref<Framebuffer>& target)
	{
		ST_PROFILE_FUNCTION();

		ST_CORE_VERIFY(target, "ImGuiRenderer::Render needs a framebuffer to draw into");
		ST_CORE_VERIFY(ImGui::GetCurrentContext() == m_Context, "ImGuiRenderer::Render draws the context of the renderer, which has to be current");

		if (drawData.Textures)
			for (ImTextureData* texture : *drawData.Textures)
				if (texture->Status != ImTextureStatus_OK)
					UpdateTexture(*texture);

		if (target->GetHandle() && drawData.TotalVtxCount > 0 && drawData.DisplaySize.x > 0.0f && drawData.DisplaySize.y > 0.0f)
			DrawLists(drawData, *target);

		// The identifiers of this frame hold no longer.
		m_FrameTextures.clear();
		m_Frame = (m_Frame + 1) & c_FrameMask;
		m_TextureBindingSets.Collect(Renderer::GetFrameIndex());
	}

	ImTextureID ImGuiRenderer::GetTextureID(const Ref<Texture2D>& texture)
	{
		ST_CORE_VERIFY(texture, "ImGuiRenderer::GetTextureID needs a texture");
		texture->UploadChanges();
		return AddFrameTexture({ texture->GetHandle(), texture->GetSampler() });
	}

	ImTextureID ImGuiRenderer::GetTextureID(const Ref<Framebuffer>& framebuffer)
	{
		ST_CORE_VERIFY(framebuffer, "ImGuiRenderer::GetTextureID needs a framebuffer");
		return AddFrameTexture({ framebuffer->GetColorAttachment(), framebuffer->GetSampler() });
	}

	void ImGuiRenderer::CreatePipeline()
	{
		nvrhi::IDevice* device = Renderer::GetDevice();

		m_VertexShader = Renderer::LoadShader("ImGui.vert", nvrhi::ShaderType::Vertex);
		m_FragmentShader = Renderer::LoadShader("ImGui.frag", nvrhi::ShaderType::Pixel);

		auto attribute = [](const char* name, nvrhi::Format format, size_t offset)
		{
			nvrhi::VertexAttributeDesc description;
			description.name = name;
			description.format = format;
			description.offset = (uint32_t)offset;
			description.elementStride = sizeof(ImDrawVert);
			return description;
		};

		// The attribute order defines the shader input locations. ImGui keeps the bytes of a
		// color in the order red, green, blue, alpha.
		const nvrhi::VertexAttributeDesc attributes[] = {
			attribute("a_Position", nvrhi::Format::RG32_FLOAT, offsetof(ImDrawVert, pos)),
			attribute("a_TexCoord", nvrhi::Format::RG32_FLOAT, offsetof(ImDrawVert, uv)),
			attribute("a_Color", nvrhi::Format::RGBA8_UNORM, offsetof(ImDrawVert, col))
		};
		m_InputLayout = device->createInputLayout(attributes, (uint32_t)std::size(attributes));

		// Binding numbers in the shaders are the slots below; no per-type offsets.
		const nvrhi::VulkanBindingOffsets bindingOffsets = nvrhi::VulkanBindingOffsets()
			.setShaderResourceOffset(0).setSamplerOffset(0).setConstantBufferOffset(0).setUnorderedAccessViewOffset(0);

		// Set 0: the transform.
		nvrhi::BindingLayoutDesc transformLayoutDesc;
		transformLayoutDesc.visibility = nvrhi::ShaderType::Vertex;
		transformLayoutDesc.bindingOffsets = bindingOffsets;
		transformLayoutDesc.bindings = { nvrhi::BindingLayoutItem::ConstantBuffer(0) };
		m_TransformBindingLayout = device->createBindingLayout(transformLayoutDesc);

		// Set 1: the texture of a draw command.
		nvrhi::BindingLayoutDesc textureLayoutDesc;
		textureLayoutDesc.visibility = nvrhi::ShaderType::Pixel;
		textureLayoutDesc.bindingOffsets = bindingOffsets;
		textureLayoutDesc.bindings = {
			nvrhi::BindingLayoutItem::Texture_SRV(0),
			nvrhi::BindingLayoutItem::Sampler(1)
		};
		m_TextureBindingLayout = device->createBindingLayout(textureLayoutDesc);

		nvrhi::BufferDesc transformBufferDesc;
		transformBufferDesc.byteSize = sizeof(TransformData);
		transformBufferDesc.isConstantBuffer = true;
		transformBufferDesc.debugName = "ImGui transform";
		transformBufferDesc.enableAutomaticStateTracking(nvrhi::ResourceStates::ConstantBuffer);
		m_TransformBuffer = device->createBuffer(transformBufferDesc);

		nvrhi::BindingSetDesc transformBindingSetDesc;
		transformBindingSetDesc.bindings = { nvrhi::BindingSetItem::ConstantBuffer(0, m_TransformBuffer) };
		m_TransformBindingSet = device->createBindingSet(transformBindingSetDesc, m_TransformBindingLayout);

		// Premultiplied alpha blending.
		nvrhi::BlendState::RenderTarget blendTarget;
		blendTarget.blendEnable = true;
		blendTarget.srcBlend = nvrhi::BlendFactor::One;
		blendTarget.destBlend = nvrhi::BlendFactor::InvSrcAlpha;
		blendTarget.blendOp = nvrhi::BlendOp::Add;
		blendTarget.srcBlendAlpha = nvrhi::BlendFactor::One;
		blendTarget.destBlendAlpha = nvrhi::BlendFactor::InvSrcAlpha;
		blendTarget.blendOpAlpha = nvrhi::BlendOp::Add;

		nvrhi::GraphicsPipelineDesc pipelineDesc;
		pipelineDesc.primType = nvrhi::PrimitiveType::TriangleList;
		pipelineDesc.inputLayout = m_InputLayout;
		pipelineDesc.VS = m_VertexShader;
		pipelineDesc.PS = m_FragmentShader;
		pipelineDesc.bindingLayouts = { m_TransformBindingLayout, m_TextureBindingLayout };
		pipelineDesc.renderState.blendState.targets[0] = blendTarget;
		pipelineDesc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
		// Every draw command is clipped to its rectangle.
		pipelineDesc.renderState.rasterState.scissorEnable = true;
		pipelineDesc.renderState.depthStencilState.depthTestEnable = false;
		pipelineDesc.renderState.depthStencilState.depthWriteEnable = false;

		// Every Framebuffer has a single RGBA8 color attachment.
		const nvrhi::FramebufferInfo framebufferInfo = nvrhi::FramebufferInfo().addColorFormat(nvrhi::Format::RGBA8_UNORM);
		m_Pipeline = device->createGraphicsPipeline(pipelineDesc, framebufferInfo);

		ST_CORE_VERIFY(m_Pipeline && m_TransformBindingSet, "ImGuiRenderer could not create its GPU resources");
	}

	void ImGuiRenderer::UpdateTexture(ImTextureData& texture)
	{
		switch (texture.Status)
		{
			case ImTextureStatus_WantCreate:  CreateTexture(texture); break;
			case ImTextureStatus_WantUpdates: UpdateTextureRegion(texture); break;
			case ImTextureStatus_WantDestroy: DestroyTexture(texture); break;
			case ImTextureStatus_OK:
			case ImTextureStatus_Destroyed:
				break;
		}
	}

	void ImGuiRenderer::CreateTexture(ImTextureData& texture)
	{
		ST_CORE_ASSERT(texture.Width > 0 && texture.Height > 0 && texture.Width <= MaxTextureSize && texture.Height <= MaxTextureSize,
			"ImGui asks for a texture of {0}x{1} pixels", texture.Width, texture.Height);

		TextureBinding binding;
		binding.Sampler = Renderer::GetSampler(TextureFilter::Linear, TextureWrap::Clamp);

		nvrhi::TextureDesc textureDesc;
		textureDesc.width = (uint32_t)texture.Width;
		textureDesc.height = (uint32_t)texture.Height;
		textureDesc.format = nvrhi::Format::RGBA8_UNORM;
		textureDesc.debugName = "ImGui texture";
		textureDesc.isShaderResource = true;
		textureDesc.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource);
		binding.Texture = Renderer::GetDevice()->createTexture(textureDesc);

		if (binding.Texture)
		{
			const std::vector<uint8_t> pixels = ConvertPixels(texture, 0, 0, texture.Width, texture.Height);
			Renderer::GetCommandList()->writeTexture(binding.Texture, 0, 0, pixels.data(), (size_t)texture.Width * 4);
		}
		else
		{
			// What uses the texture is not drawn. ImGui is not asked to try again, which it
			// would do every frame.
			ST_CORE_ERROR("Could not create a texture of {0}x{1} pixels for the user interface", texture.Width, texture.Height);
		}

		const ImTextureID id = m_NextTextureID++;
		m_Textures.emplace(id, std::move(binding));
		texture.SetTexID(id);
		texture.SetStatus(ImTextureStatus_OK);
	}

	void ImGuiRenderer::UpdateTextureRegion(ImTextureData& texture)
	{
		const auto it = m_Textures.find(texture.GetTexID());
		ST_CORE_ASSERT(it != m_Textures.end(), "ImGui updates a texture it did not ask for");

		// UpdateRect holds every rectangle that ImGui updates.
		const ImTextureRect& region = texture.UpdateRect;
		if (it != m_Textures.end() && it->second.Texture && region.w > 0 && region.h > 0)
		{
			// nvrhi writes whole textures only: the region goes through a texture of its own.
			nvrhi::TextureDesc stagingDesc;
			stagingDesc.width = region.w;
			stagingDesc.height = region.h;
			stagingDesc.format = nvrhi::Format::RGBA8_UNORM;
			stagingDesc.debugName = "ImGui texture update";
			stagingDesc.enableAutomaticStateTracking(nvrhi::ResourceStates::CopySource);

			const nvrhi::TextureHandle staging = Renderer::GetDevice()->createTexture(stagingDesc);
			if (staging)
			{
				const std::vector<uint8_t> pixels = ConvertPixels(texture, region.x, region.y, region.w, region.h);

				nvrhi::ICommandList* commandList = Renderer::GetCommandList();
				commandList->writeTexture(staging, 0, 0, pixels.data(), (size_t)region.w * 4);
				commandList->copyTexture(it->second.Texture, nvrhi::TextureSlice().setOrigin(region.x, region.y).setWidth(region.w).setHeight(region.h),
					staging, nvrhi::TextureSlice().setWidth(region.w).setHeight(region.h));
			}
			else
				ST_CORE_ERROR("Could not update a texture of {0}x{1} pixels for the user interface", texture.Width, texture.Height);
		}

		texture.SetStatus(ImTextureStatus_OK);
	}

	void ImGuiRenderer::DestroyTexture(ImTextureData& texture)
	{
		// Command lists hold on to what they use, so the GPU may still draw with it.
		m_Textures.erase(texture.GetTexID());
		texture.SetTexID(ImTextureID_Invalid);
		texture.SetStatus(ImTextureStatus_Destroyed);
	}

	ImTextureID ImGuiRenderer::AddFrameTexture(TextureBinding binding)
	{
		const ImTextureID index = (ImTextureID)m_FrameTextures.size();
		m_FrameTextures.push_back(std::move(binding));
		return c_FrameTextureFlag | ((ImTextureID)m_Frame << 32) | index;
	}

	const ImGuiRenderer::TextureBinding* ImGuiRenderer::FindTexture(ImTextureID id) const
	{
		if (id & c_FrameTextureFlag)
		{
			const uint32_t frame = (uint32_t)(id >> 32) & c_FrameMask;
			const size_t index = (size_t)(id & 0xFFFFFFFF);
			if (frame != m_Frame || index >= m_FrameTextures.size())
				return nullptr;

			return &m_FrameTextures[index];
		}

		const auto it = m_Textures.find(id);
		return it != m_Textures.end() ? &it->second : nullptr;
	}

	nvrhi::IBindingSet* ImGuiRenderer::GetBindingSet(nvrhi::ITexture* texture, nvrhi::ISampler* sampler)
	{
		const BindingSetCache::Key key = { texture, sampler, nullptr };

		const uint64_t frame = Renderer::GetFrameIndex();
		if (nvrhi::IBindingSet* cached = m_TextureBindingSets.Find(key, frame))
			return cached;

		nvrhi::BindingSetDesc bindingSetDesc;
		bindingSetDesc.bindings = {
			nvrhi::BindingSetItem::Texture_SRV(0, texture),
			nvrhi::BindingSetItem::Sampler(1, sampler)
		};

		const nvrhi::BindingSetHandle bindingSet = Renderer::GetDevice()->createBindingSet(bindingSetDesc, m_TextureBindingLayout);
		if (!bindingSet)
			return nullptr;

		m_TextureBindingSets.Insert(key, bindingSet, frame);
		return bindingSet;
	}

	bool ImGuiRenderer::EnsureBufferCapacity(size_t vertexCount, size_t indexCount)
	{
		nvrhi::IDevice* device = Renderer::GetDevice();

		if (vertexCount > m_VertexCapacity)
		{
			size_t capacity = std::max(m_VertexCapacity, c_MinVertexCapacity);
			while (capacity < vertexCount)
				capacity *= 2;

			nvrhi::BufferDesc bufferDesc;
			bufferDesc.byteSize = (uint64_t)capacity * sizeof(ImDrawVert);
			bufferDesc.isVertexBuffer = true;
			bufferDesc.debugName = "ImGui vertices";
			bufferDesc.enableAutomaticStateTracking(nvrhi::ResourceStates::VertexBuffer);
			m_VertexBuffer = device->createBuffer(bufferDesc);
			m_VertexCapacity = m_VertexBuffer ? capacity : 0;
		}

		if (indexCount > m_IndexCapacity)
		{
			size_t capacity = std::max(m_IndexCapacity, c_MinIndexCapacity);
			while (capacity < indexCount)
				capacity *= 2;

			nvrhi::BufferDesc bufferDesc;
			bufferDesc.byteSize = (uint64_t)capacity * sizeof(ImDrawIdx);
			bufferDesc.isIndexBuffer = true;
			bufferDesc.debugName = "ImGui indices";
			bufferDesc.enableAutomaticStateTracking(nvrhi::ResourceStates::IndexBuffer);
			m_IndexBuffer = device->createBuffer(bufferDesc);
			m_IndexCapacity = m_IndexBuffer ? capacity : 0;
		}

		if (!m_VertexBuffer || !m_IndexBuffer)
		{
			ST_CORE_ERROR("Could not create the buffers that the user interface is drawn from");
			return false;
		}

		return true;
	}

	void ImGuiRenderer::DrawLists(const ImDrawData& drawData, const Framebuffer& target)
	{
		// Nothing is recorded before every texture is known.
		for (const ImDrawList* list : drawData.CmdLists)
			for (const ImDrawCmd& command : list->CmdBuffer)
				ST_CORE_VERIFY(command.UserCallback || FindTexture(command.GetTexID()),
					"The user interface draws with a texture identifier that is unknown or belongs to an earlier frame");

		m_Vertices.clear();
		m_Indices.clear();
		for (const ImDrawList* list : drawData.CmdLists)
		{
			m_Vertices.insert(m_Vertices.end(), list->VtxBuffer.begin(), list->VtxBuffer.end());
			m_Indices.insert(m_Indices.end(), list->IdxBuffer.begin(), list->IdxBuffer.end());
		}

		if (m_Indices.empty() || !EnsureBufferCapacity(m_Vertices.size(), m_Indices.size()))
			return;

		nvrhi::ICommandList* commandList = Renderer::GetCommandList();
		commandList->writeBuffer(m_VertexBuffer, m_Vertices.data(), m_Vertices.size() * sizeof(ImDrawVert));
		commandList->writeBuffer(m_IndexBuffer, m_Indices.data(), m_Indices.size() * sizeof(ImDrawIdx));

		// The coordinates of ImGui run from the top left corner of the display, with y down.
		const ImVec2 displayPosition = drawData.DisplayPos;
		const ImVec2 displaySize = drawData.DisplaySize;
		TransformData transform;
		transform.Scale = { 2.0f / displaySize.x, -2.0f / displaySize.y };
		transform.Translation = { -1.0f - displayPosition.x * transform.Scale.x, 1.0f - displayPosition.y * transform.Scale.y };
		commandList->writeBuffer(m_TransformBuffer, &transform, sizeof(TransformData));

		nvrhi::GraphicsState state;
		state.pipeline = m_Pipeline;
		state.framebuffer = target.GetHandle();
		state.vertexBuffers = { { m_VertexBuffer, 0, 0 } };
		state.indexBuffer = { m_IndexBuffer, sizeof(ImDrawIdx) == 2 ? nvrhi::Format::R16_UINT : nvrhi::Format::R32_UINT, 0 };

		const float width = (float)target.GetWidth();
		const float height = (float)target.GetHeight();
		const ImVec2 clipScale = drawData.FramebufferScale;

		RenderState renderState;
		const ScopedRenderState scopedRenderState(renderState);

		nvrhi::IBindingSet* currentBindingSet = nullptr;
		nvrhi::Rect currentScissor;
		uint32_t indexOffset = 0;
		uint32_t vertexOffset = 0;
		for (const ImDrawList* list : drawData.CmdLists)
		{
			for (const ImDrawCmd& command : list->CmdBuffer)
			{
				if (command.UserCallback)
				{
					command.UserCallback(list, &command);
					// The callback may have changed what the commands that follow draw with.
					currentBindingSet = nullptr;
					continue;
				}

				// The clip rectangle in pixels of the target, inside of it.
				const float minX = std::max((command.ClipRect.x - displayPosition.x) * clipScale.x, 0.0f);
				const float minY = std::max((command.ClipRect.y - displayPosition.y) * clipScale.y, 0.0f);
				const float maxX = std::min((command.ClipRect.z - displayPosition.x) * clipScale.x, width);
				const float maxY = std::min((command.ClipRect.w - displayPosition.y) * clipScale.y, height);
				if (command.ElemCount == 0 || maxX <= minX || maxY <= minY)
					continue;

				const TextureBinding& binding = *FindTexture(command.GetTexID());
				if (!binding.Texture)
					continue;

				nvrhi::IBindingSet* bindingSet = GetBindingSet(binding.Texture, renderState.Sampler ? renderState.Sampler : binding.Sampler.Get());
				if (!bindingSet)
					continue;

				const nvrhi::Rect scissor((int)minX, (int)maxX, (int)minY, (int)maxY);
				if (bindingSet != currentBindingSet || scissor != currentScissor)
				{
					state.bindings = { m_TransformBindingSet, bindingSet };
					state.viewport = nvrhi::ViewportState().addViewport(nvrhi::Viewport(width, height)).addScissorRect(scissor);
					commandList->setGraphicsState(state);

					currentBindingSet = bindingSet;
					currentScissor = scissor;
				}

				nvrhi::DrawArguments arguments;
				arguments.vertexCount = command.ElemCount;
				arguments.startIndexLocation = indexOffset + command.IdxOffset;
				arguments.startVertexLocation = vertexOffset + command.VtxOffset;
				commandList->drawIndexed(arguments);
			}

			indexOffset += (uint32_t)list->IdxBuffer.Size;
			vertexOffset += (uint32_t)list->VtxBuffer.Size;
		}
	}

}
