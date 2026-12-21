#include "stpch.h"
#include "Strata/Renderer/Renderer2D.h"

#include "Strata/Renderer/BindingSetCache.h"
#include "Strata/Renderer/Renderer.h"

#include <glm/gtc/matrix_transform.hpp>

#include <numeric>

namespace Strata {

	namespace {

		// Must match the MODE_* constants in Renderer2D.frag.
		enum class DrawMode
		{
			Sprite = 0, Circle = 1, Text = 2
		};

		struct QuadVertex
		{
			glm::vec3 Position;
			glm::vec4 Color;
			glm::vec2 TexCoord;
			glm::vec2 LocalPosition;
			glm::vec4 Tangent;
			glm::vec4 Params;
		};

		// Must match the Light struct in SceneData.glsl (std140).
		struct LightData
		{
			glm::vec4 PositionRadius;
			glm::vec4 ColorFalloff;
			glm::vec4 DirectionType;
			glm::vec4 SpotAngles;
		};

		// Must match the SceneData uniform block in SceneData.glsl (std140).
		struct SceneData
		{
			glm::mat4 ViewProjection = glm::mat4(1.0f);
			glm::vec4 AmbientColor = { 1.0f, 1.0f, 1.0f, 1.0f };
			glm::ivec4 LightCount = { 0, 0, 0, 0 };
			LightData Lights[Renderer2D::MaxLights] = {};
		};

		struct TexturePair
		{
			Ref<Texture2D> Albedo;
			Ref<Texture2D> Normal;
		};

		struct TexturePairKey
		{
			const Texture2D* Albedo = nullptr;
			const Texture2D* Normal = nullptr;

			bool operator==(const TexturePairKey& other) const { return Albedo == other.Albedo && Normal == other.Normal; }
		};

		struct TexturePairKeyHash
		{
			size_t operator()(const TexturePairKey& key) const
			{
				return std::hash<const void*>()(key.Albedo) * 31 + std::hash<const void*>()(key.Normal);
			}
		};

		// One submitted quad, waiting to be sorted.
		struct QuadCommand
		{
			int32_t Layer = 0;
			int32_t Order = 0;
			float Depth = 0.0f;
			uint32_t TextureIndex = 0;
			QuadVertex Vertices[4];
		};

		// Consecutive quads (after sorting) that share their textures.
		struct Batch
		{
			uint32_t TextureIndex = 0;
			uint32_t FirstQuad = 0;
			uint32_t QuadCount = 0;
		};

		struct Renderer2DData
		{
			nvrhi::ShaderHandle VertexShader;
			nvrhi::ShaderHandle FragmentShader;
			nvrhi::InputLayoutHandle InputLayout;
			nvrhi::BindingLayoutHandle SceneBindingLayout;
			nvrhi::BindingLayoutHandle TextureBindingLayout;
			nvrhi::GraphicsPipelineHandle Pipeline;

			nvrhi::BufferHandle SceneBuffer;
			nvrhi::BindingSetHandle SceneBindingSet;

			nvrhi::BufferHandle VertexBuffer;
			nvrhi::BufferHandle IndexBuffer;
			uint32_t QuadCapacity = 0;

			BindingSetCache TextureBindingSets;

			// The scene being recorded.
			bool SceneActive = false;
			Ref<Framebuffer> Target;
			SceneData Scene;
			int32_t SortingLayer = 0;
			int32_t SortingOrder = 0;
			std::vector<QuadCommand> Commands;
			std::vector<TexturePair> Textures;
			std::unordered_map<TexturePairKey, uint32_t, TexturePairKeyHash> TextureLookup;

			// Scratch memory reused between scenes.
			std::vector<uint32_t> SortedCommands;
			std::vector<QuadVertex> Vertices;
			std::vector<Batch> Batches;

			Renderer2D::Statistics Stats;
		};

		Renderer2DData* s_Data = nullptr;

		// Unit quad corners: bottom-left, bottom-right, top-right, top-left.
		constexpr glm::vec4 c_QuadVertexPositions[4] = {
			{ -0.5f, -0.5f, 0.0f, 1.0f },
			{  0.5f, -0.5f, 0.0f, 1.0f },
			{  0.5f,  0.5f, 0.0f, 1.0f },
			{ -0.5f,  0.5f, 0.0f, 1.0f }
		};

		// Texture coordinates of the corners. Row 0 of an image is its top, so V runs downwards.
		constexpr glm::vec2 c_QuadTexCoords[4] = {
			{ 0.0f, 1.0f },
			{ 1.0f, 1.0f },
			{ 1.0f, 0.0f },
			{ 0.0f, 0.0f }
		};

		constexpr uint32_t c_MinQuadCapacity = 1024;
		constexpr float c_Epsilon = 1e-6f;
		// The least a spot light fades over, in radians. The shader fades with smoothstep(),
		// which is undefined where the cone does not fade at all.
		constexpr float c_MinSpotFade = 0.001f;

		glm::vec4 Premultiply(const glm::vec4& color)
		{
			return { color.r * color.a, color.g * color.a, color.b * color.a, color.a };
		}

		glm::vec2 SafeNormalize(const glm::vec2& vector, const glm::vec2& fallback)
		{
			const float length = glm::length(vector);
			return length > c_Epsilon ? vector / length : fallback;
		}

		uint32_t GetTextureIndex(const Ref<Texture2D>& albedo, const Ref<Texture2D>& normal)
		{
			// A texture without a GPU texture, such as a PixelTexture made without a renderer,
			// is drawn as none.
			const Ref<Texture2D>& resolvedAlbedo = albedo && albedo->GetHandle() ? albedo : Renderer::GetWhiteTexture();
			const Ref<Texture2D>& resolvedNormal = normal && normal->GetHandle() ? normal : Renderer::GetFlatNormalTexture();

			// Runs of quads with the same textures are the common case.
			if (!s_Data->Textures.empty())
			{
				const TexturePair& last = s_Data->Textures.back();
				if (last.Albedo == resolvedAlbedo && last.Normal == resolvedNormal)
					return (uint32_t)s_Data->Textures.size() - 1;
			}

			const TexturePairKey key = { resolvedAlbedo.get(), resolvedNormal.get() };
			auto it = s_Data->TextureLookup.find(key);
			if (it != s_Data->TextureLookup.end())
				return it->second;

			const uint32_t index = (uint32_t)s_Data->Textures.size();
			s_Data->Textures.push_back({ resolvedAlbedo, resolvedNormal });
			s_Data->TextureLookup[key] = index;
			return index;
		}

		struct QuadDescription
		{
			glm::vec3 Positions[4];
			glm::vec2 TexCoords[4] = { c_QuadTexCoords[0], c_QuadTexCoords[1], c_QuadTexCoords[2], c_QuadTexCoords[3] };
			glm::vec2 LocalPositions[4] = { { -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } };
			glm::vec4 Color = { 1.0f, 1.0f, 1.0f, 1.0f }; // premultiplied
			glm::vec4 Tangent = { 1.0f, 0.0f, 0.0f, 1.0f };
			DrawMode Mode = DrawMode::Sprite;
			bool Lit = false;
			float Parameter0 = 0.0f;
			float Parameter1 = 0.0f;
			float Depth = 0.0f;
			Ref<Texture2D> Albedo;
			Ref<Texture2D> Normal;
		};

		void SubmitQuad(const QuadDescription& quad)
		{
			QuadCommand& command = s_Data->Commands.emplace_back();
			command.Layer = s_Data->SortingLayer;
			command.Order = s_Data->SortingOrder;
			command.Depth = quad.Depth;
			command.TextureIndex = GetTextureIndex(quad.Albedo, quad.Normal);

			const glm::vec4 params = { (float)quad.Mode, quad.Lit ? 1.0f : 0.0f, quad.Parameter0, quad.Parameter1 };
			for (size_t i = 0; i < 4; i++)
			{
				QuadVertex& vertex = command.Vertices[i];
				vertex.Position = quad.Positions[i];
				vertex.Color = quad.Color;
				vertex.TexCoord = quad.TexCoords[i];
				vertex.LocalPosition = quad.LocalPositions[i];
				vertex.Tangent = quad.Tangent;
				vertex.Params = params;
			}
		}

		// Draw calls outside of a scene (or after a BeginScene that failed) are ignored.
		bool CanSubmit()
		{
			return s_Data && s_Data->SceneActive;
		}

		void EnsureBufferCapacity(uint32_t quadCount)
		{
			if (quadCount <= s_Data->QuadCapacity)
				return;

			uint32_t capacity = std::max(s_Data->QuadCapacity, c_MinQuadCapacity);
			while (capacity < quadCount)
				capacity *= 2;

			nvrhi::IDevice* device = Renderer::GetDevice();

			nvrhi::BufferDesc vertexBufferDesc;
			vertexBufferDesc.byteSize = (uint64_t)capacity * 4 * sizeof(QuadVertex);
			vertexBufferDesc.isVertexBuffer = true;
			vertexBufferDesc.debugName = "Renderer2D vertices";
			vertexBufferDesc.enableAutomaticStateTracking(nvrhi::ResourceStates::VertexBuffer);
			s_Data->VertexBuffer = device->createBuffer(vertexBufferDesc);

			nvrhi::BufferDesc indexBufferDesc;
			indexBufferDesc.byteSize = (uint64_t)capacity * 6 * sizeof(uint32_t);
			indexBufferDesc.isIndexBuffer = true;
			indexBufferDesc.debugName = "Renderer2D indices";
			indexBufferDesc.enableAutomaticStateTracking(nvrhi::ResourceStates::IndexBuffer);
			s_Data->IndexBuffer = device->createBuffer(indexBufferDesc);

			// Every quad uses the same index pattern: two triangles over its four vertices.
			std::vector<uint32_t> indices((size_t)capacity * 6);
			uint32_t offset = 0;
			for (size_t i = 0; i < indices.size(); i += 6)
			{
				indices[i + 0] = offset + 0;
				indices[i + 1] = offset + 1;
				indices[i + 2] = offset + 2;

				indices[i + 3] = offset + 2;
				indices[i + 4] = offset + 3;
				indices[i + 5] = offset + 0;

				offset += 4;
			}

			Renderer::GetCommandList()->writeBuffer(s_Data->IndexBuffer, indices.data(), indices.size() * sizeof(uint32_t));
			s_Data->QuadCapacity = capacity;
		}

		nvrhi::IBindingSet* GetTextureBindingSet(const TexturePair& textures)
		{
			nvrhi::ISampler* sampler = textures.Albedo->GetSampler();
			const BindingSetCache::Key key = { textures.Albedo->GetHandle(), textures.Normal->GetHandle(), sampler };

			const uint64_t frame = Renderer::GetFrameIndex();
			if (nvrhi::IBindingSet* cached = s_Data->TextureBindingSets.Find(key, frame))
				return cached;

			nvrhi::BindingSetDesc bindingSetDesc;
			bindingSetDesc.bindings = {
				nvrhi::BindingSetItem::Texture_SRV(0, textures.Albedo->GetHandle()),
				nvrhi::BindingSetItem::Texture_SRV(1, textures.Normal->GetHandle()),
				nvrhi::BindingSetItem::Sampler(2, sampler)
			};

			nvrhi::BindingSetHandle bindingSet = Renderer::GetDevice()->createBindingSet(bindingSetDesc, s_Data->TextureBindingLayout);
			if (!bindingSet)
				return nullptr;

			s_Data->TextureBindingSets.Insert(key, bindingSet, frame);
			return bindingSet;
		}

		// Picks the lights that can affect what the camera sees and converts them for the shader.
		void SetupLights(const SceneLighting& lighting)
		{
			SceneData& scene = s_Data->Scene;
			scene.AmbientColor = glm::vec4(glm::max(lighting.AmbientColor, glm::vec3(0.0f)), 1.0f);
			scene.LightCount = { 0, 0, 0, 0 };

			if (lighting.Lights.empty())
				return;

			// World-space circle around everything the camera can see.
			const glm::mat4 inverseViewProjection = glm::inverse(scene.ViewProjection);
			const glm::vec2 viewCenter = glm::vec2(inverseViewProjection * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
			const glm::vec2 viewCorner = glm::vec2(inverseViewProjection * glm::vec4(1.0f, 1.0f, 0.0f, 1.0f));
			const float viewRadius = glm::length(viewCorner - viewCenter);

			struct Candidate
			{
				const Light* Source = nullptr;
				float Distance = 0.0f;
			};

			std::vector<Candidate> candidates;
			candidates.reserve(lighting.Lights.size());
			for (const Light& light : lighting.Lights)
			{
				if (light.Intensity <= 0.0f)
					continue;

				if (light.Type == LightType::Directional)
				{
					// Reaches everything; always the most relevant.
					candidates.push_back({ &light, -1.0f });
					continue;
				}

				if (light.Radius <= 0.0f)
					continue;

				const float distance = glm::length(glm::vec2(light.Position) - viewCenter);
				if (distance > viewRadius + light.Radius)
					continue;

				candidates.push_back({ &light, distance });
			}

			if (candidates.size() > Renderer2D::MaxLights)
			{
				std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.Distance < b.Distance; });
				candidates.resize(Renderer2D::MaxLights);
			}

			for (const Candidate& candidate : candidates)
			{
				const Light& light = *candidate.Source;
				LightData& data = scene.Lights[scene.LightCount.x++];

				data.PositionRadius = glm::vec4(light.Position, light.Radius);
				data.ColorFalloff = glm::vec4(glm::max(light.Color, glm::vec3(0.0f)) * light.Intensity, std::max(light.Falloff, 0.01f));

				// A cone of half a turn has the light at full strength in every direction, the one
				// straight behind it included. A cone fades out at its outer angle, which cannot
				// be more than half a turn either; a point light shines like that.
				const bool shinesAllAround = light.Type == LightType::Spot && light.InnerAngle >= glm::pi<float>();
				const LightType type = shinesAllAround ? LightType::Point : light.Type;

				glm::vec3 direction = { 0.0f, 0.0f, 0.0f };
				if (type == LightType::Spot)
				{
					direction = glm::vec3(SafeNormalize(glm::vec2(light.Direction), { 0.0f, -1.0f }), 0.0f);
				}
				else if (type == LightType::Directional)
				{
					const float length = glm::length(light.Direction);
					direction = length > c_Epsilon ? light.Direction / length : glm::vec3(0.0f, 0.0f, -1.0f);
				}
				data.DirectionType = glm::vec4(direction, (float)type);

				// Neither angle is more than half a turn, and the outer one leaves room for the
				// fade: a cone with a hard edge fades over the least angle there is.
				const float innerAngle = glm::clamp(light.InnerAngle, 0.0f, glm::pi<float>() - c_MinSpotFade);
				const float outerAngle = glm::clamp(light.OuterAngle, innerAngle + c_MinSpotFade, glm::pi<float>());
				data.SpotAngles = glm::vec4(std::cos(innerAngle), std::cos(outerAngle), 0.0f, 0.0f);
			}
		}

	}

	void Renderer2D::Init()
	{
		ST_PROFILE_FUNCTION();

		ST_CORE_VERIFY(!s_Data, "Renderer2D is already initialized");
		s_Data = new Renderer2DData();

		nvrhi::IDevice* device = Renderer::GetDevice();

		s_Data->VertexShader = Renderer::LoadShader("Renderer2D.vert", nvrhi::ShaderType::Vertex);
		s_Data->FragmentShader = Renderer::LoadShader("Renderer2D.frag", nvrhi::ShaderType::Pixel);

		auto attribute = [](const char* name, nvrhi::Format format, size_t offset)
		{
			nvrhi::VertexAttributeDesc description;
			description.name = name;
			description.format = format;
			description.offset = (uint32_t)offset;
			description.elementStride = sizeof(QuadVertex);
			return description;
		};

		// The attribute order defines the shader input locations.
		const nvrhi::VertexAttributeDesc attributes[] = {
			attribute("a_Position", nvrhi::Format::RGB32_FLOAT, offsetof(QuadVertex, Position)),
			attribute("a_Color", nvrhi::Format::RGBA32_FLOAT, offsetof(QuadVertex, Color)),
			attribute("a_TexCoord", nvrhi::Format::RG32_FLOAT, offsetof(QuadVertex, TexCoord)),
			attribute("a_LocalPosition", nvrhi::Format::RG32_FLOAT, offsetof(QuadVertex, LocalPosition)),
			attribute("a_Tangent", nvrhi::Format::RGBA32_FLOAT, offsetof(QuadVertex, Tangent)),
			attribute("a_Params", nvrhi::Format::RGBA32_FLOAT, offsetof(QuadVertex, Params))
		};
		s_Data->InputLayout = device->createInputLayout(attributes, (uint32_t)std::size(attributes));

		// Binding numbers in the shaders are the slots below; no per-type offsets.
		const nvrhi::VulkanBindingOffsets bindingOffsets = nvrhi::VulkanBindingOffsets()
			.setShaderResourceOffset(0).setSamplerOffset(0).setConstantBufferOffset(0).setUnorderedAccessViewOffset(0);

		// Set 0: per-scene constants.
		nvrhi::BindingLayoutDesc sceneLayoutDesc;
		sceneLayoutDesc.visibility = nvrhi::ShaderType::Vertex | nvrhi::ShaderType::Pixel;
		sceneLayoutDesc.bindingOffsets = bindingOffsets;
		sceneLayoutDesc.bindings = { nvrhi::BindingLayoutItem::ConstantBuffer(0) };
		s_Data->SceneBindingLayout = device->createBindingLayout(sceneLayoutDesc);

		// Set 1: the textures of a batch.
		nvrhi::BindingLayoutDesc textureLayoutDesc;
		textureLayoutDesc.visibility = nvrhi::ShaderType::Pixel;
		textureLayoutDesc.bindingOffsets = bindingOffsets;
		textureLayoutDesc.bindings = {
			nvrhi::BindingLayoutItem::Texture_SRV(0),
			nvrhi::BindingLayoutItem::Texture_SRV(1),
			nvrhi::BindingLayoutItem::Sampler(2)
		};
		s_Data->TextureBindingLayout = device->createBindingLayout(textureLayoutDesc);

		nvrhi::BufferDesc sceneBufferDesc;
		sceneBufferDesc.byteSize = sizeof(SceneData);
		sceneBufferDesc.isConstantBuffer = true;
		sceneBufferDesc.debugName = "Renderer2D scene data";
		sceneBufferDesc.enableAutomaticStateTracking(nvrhi::ResourceStates::ConstantBuffer);
		s_Data->SceneBuffer = device->createBuffer(sceneBufferDesc);

		nvrhi::BindingSetDesc sceneBindingSetDesc;
		sceneBindingSetDesc.bindings = { nvrhi::BindingSetItem::ConstantBuffer(0, s_Data->SceneBuffer) };
		s_Data->SceneBindingSet = device->createBindingSet(sceneBindingSetDesc, s_Data->SceneBindingLayout);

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
		pipelineDesc.inputLayout = s_Data->InputLayout;
		pipelineDesc.VS = s_Data->VertexShader;
		pipelineDesc.PS = s_Data->FragmentShader;
		pipelineDesc.bindingLayouts = { s_Data->SceneBindingLayout, s_Data->TextureBindingLayout };
		pipelineDesc.renderState.blendState.targets[0] = blendTarget;
		// Flipped and mirrored sprites change winding; draw order replaces the depth test.
		pipelineDesc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
		pipelineDesc.renderState.depthStencilState.depthTestEnable = false;
		pipelineDesc.renderState.depthStencilState.depthWriteEnable = false;

		// Every Framebuffer has a single RGBA8 color attachment.
		const nvrhi::FramebufferInfo framebufferInfo = nvrhi::FramebufferInfo().addColorFormat(nvrhi::Format::RGBA8_UNORM);
		s_Data->Pipeline = device->createGraphicsPipeline(pipelineDesc, framebufferInfo);

		ST_CORE_VERIFY(s_Data->Pipeline && s_Data->SceneBindingSet, "Renderer2D could not create its GPU resources");
	}

	void Renderer2D::Shutdown()
	{
		ST_PROFILE_FUNCTION();

		Font::ReleaseDefault();

		delete s_Data;
		s_Data = nullptr;
	}

	void Renderer2D::OnEndFrame()
	{
		if (!s_Data)
			return;

		s_Data->TextureBindingSets.Collect(Renderer::GetFrameIndex());
	}

	void Renderer2D::BeginScene(const Ref<Framebuffer>& target, const glm::mat4& viewProjection, const SceneLighting& lighting)
	{
		ST_PROFILE_FUNCTION();

		ST_CORE_VERIFY(s_Data, "Renderer2D is not initialized");
		ST_CORE_VERIFY(!s_Data->SceneActive, "Renderer2D::BeginScene called twice without EndScene");

		if (!target || !target->GetHandle())
		{
			ST_CORE_ERROR("Renderer2D::BeginScene needs a valid target framebuffer");
			return;
		}

		s_Data->SceneActive = true;
		s_Data->Target = target;
		s_Data->Scene.ViewProjection = viewProjection;
		s_Data->SortingLayer = 0;
		s_Data->SortingOrder = 0;

		SetupLights(lighting);
	}

	void Renderer2D::BeginScene(const Ref<Framebuffer>& target, const Camera& camera, const glm::mat4& transform, const SceneLighting& lighting)
	{
		BeginScene(target, camera.GetProjection() * glm::inverse(transform), lighting);
	}

	void Renderer2D::EndScene()
	{
		ST_PROFILE_FUNCTION();

		if (!s_Data || !s_Data->SceneActive)
			return;

		Flush();

		s_Data->SceneActive = false;
		s_Data->Target = nullptr;
		s_Data->Commands.clear();
		s_Data->Textures.clear();
		s_Data->TextureLookup.clear();
	}

	void Renderer2D::Flush()
	{
		ST_PROFILE_FUNCTION();

		const uint32_t quadCount = (uint32_t)s_Data->Commands.size();
		if (quadCount == 0)
			return;

		// Back to front. The sort is stable, so equal keys keep their submission order.
		std::vector<uint32_t>& order = s_Data->SortedCommands;
		order.resize(quadCount);
		std::iota(order.begin(), order.end(), 0u);
		std::stable_sort(order.begin(), order.end(), [](uint32_t a, uint32_t b)
		{
			const QuadCommand& left = s_Data->Commands[a];
			const QuadCommand& right = s_Data->Commands[b];
			if (left.Layer != right.Layer)
				return left.Layer < right.Layer;
			if (left.Order != right.Order)
				return left.Order < right.Order;
			return left.Depth < right.Depth;
		});

		std::vector<QuadVertex>& vertices = s_Data->Vertices;
		std::vector<Batch>& batches = s_Data->Batches;
		vertices.resize((size_t)quadCount * 4);
		batches.clear();

		for (uint32_t i = 0; i < quadCount; i++)
		{
			const QuadCommand& command = s_Data->Commands[order[i]];
			std::memcpy(&vertices[(size_t)i * 4], command.Vertices, sizeof(command.Vertices));

			if (batches.empty() || batches.back().TextureIndex != command.TextureIndex)
				batches.push_back({ command.TextureIndex, i, 1 });
			else
				batches.back().QuadCount++;
		}

		// Copies into textures, such as the changes of a PixelTexture, come before the draws
		// that sample them.
		for (const TexturePair& textures : s_Data->Textures)
		{
			textures.Albedo->UploadChanges();
			textures.Normal->UploadChanges();
		}

		EnsureBufferCapacity(quadCount);

		nvrhi::ICommandList* commandList = Renderer::GetCommandList();
		commandList->writeBuffer(s_Data->VertexBuffer, vertices.data(), vertices.size() * sizeof(QuadVertex));
		commandList->writeBuffer(s_Data->SceneBuffer, &s_Data->Scene, sizeof(SceneData));

		nvrhi::GraphicsState state;
		state.pipeline = s_Data->Pipeline;
		state.framebuffer = s_Data->Target->GetHandle();
		state.viewport.addViewportAndScissorRect(nvrhi::Viewport((float)s_Data->Target->GetWidth(), (float)s_Data->Target->GetHeight()));
		state.vertexBuffers = { { s_Data->VertexBuffer, 0, 0 } };
		state.indexBuffer = { s_Data->IndexBuffer, nvrhi::Format::R32_UINT, 0 };

		for (const Batch& batch : batches)
		{
			nvrhi::IBindingSet* textureBindingSet = GetTextureBindingSet(s_Data->Textures[batch.TextureIndex]);
			if (!textureBindingSet)
				continue;

			state.bindings = { s_Data->SceneBindingSet, textureBindingSet };
			commandList->setGraphicsState(state);

			nvrhi::DrawArguments arguments;
			arguments.vertexCount = batch.QuadCount * 6;
			arguments.startIndexLocation = batch.FirstQuad * 6;
			commandList->drawIndexed(arguments);

			s_Data->Stats.DrawCalls++;
		}

		s_Data->Stats.QuadCount += quadCount;
	}

	void Renderer2D::SetSorting(int32_t layer, int32_t order)
	{
		if (!s_Data)
			return;

		s_Data->SortingLayer = layer;
		s_Data->SortingOrder = order;
	}

	void Renderer2D::DrawQuad(const glm::vec2& position, const glm::vec2& size, const glm::vec4& color)
	{
		DrawQuad({ position.x, position.y, 0.0f }, size, color);
	}

	void Renderer2D::DrawQuad(const glm::vec3& position, const glm::vec2& size, const glm::vec4& color)
	{
		ST_PROFILE_FUNCTION();

		const glm::mat4 transform = glm::translate(glm::mat4(1.0f), position)
			* glm::scale(glm::mat4(1.0f), { size.x, size.y, 1.0f });

		DrawQuad(transform, color);
	}

	void Renderer2D::DrawRotatedQuad(const glm::vec3& position, const glm::vec2& size, float rotation, const glm::vec4& color)
	{
		ST_PROFILE_FUNCTION();

		const glm::mat4 transform = glm::translate(glm::mat4(1.0f), position)
			* glm::rotate(glm::mat4(1.0f), rotation, { 0.0f, 0.0f, 1.0f })
			* glm::scale(glm::mat4(1.0f), { size.x, size.y, 1.0f });

		DrawQuad(transform, color);
	}

	void Renderer2D::DrawQuad(const glm::mat4& transform, const glm::vec4& color)
	{
		ST_PROFILE_FUNCTION();

		if (!CanSubmit())
			return;

		QuadDescription quad;
		for (size_t i = 0; i < 4; i++)
			quad.Positions[i] = transform * c_QuadVertexPositions[i];
		quad.Color = Premultiply(color);
		quad.Depth = transform[3].z;

		SubmitQuad(quad);
	}

	void Renderer2D::DrawSprite(const glm::mat4& transform, const SpriteParams& sprite)
	{
		ST_PROFILE_FUNCTION();

		if (!CanSubmit())
			return;

		QuadDescription quad;
		for (size_t i = 0; i < 4; i++)
		{
			quad.Positions[i] = transform * c_QuadVertexPositions[i];

			glm::vec2 texCoord = c_QuadTexCoords[i];
			if (sprite.FlipX)
				texCoord.x = 1.0f - texCoord.x;
			if (sprite.FlipY)
				texCoord.y = 1.0f - texCoord.y;

			quad.TexCoords[i] = sprite.UVMin + (sprite.UVMax - sprite.UVMin) * texCoord * sprite.Tiling;
		}

		// World directions of the texture's U and "up" axes, so normal maps follow rotation,
		// mirroring and flipping.
		const glm::vec2 tangent = SafeNormalize(glm::vec2(transform[0]), { 1.0f, 0.0f }) * (sprite.FlipX ? -1.0f : 1.0f);
		const glm::vec2 bitangent = SafeNormalize(glm::vec2(transform[1]), { 0.0f, 1.0f }) * (sprite.FlipY ? -1.0f : 1.0f);
		quad.Tangent = { tangent.x, tangent.y, bitangent.x, bitangent.y };

		quad.Color = Premultiply(sprite.Color);
		quad.Lit = sprite.Lit;
		quad.Depth = transform[3].z;
		quad.Albedo = sprite.Texture;
		quad.Normal = sprite.NormalMap;

		SubmitQuad(quad);
	}

	void Renderer2D::DrawCircle(const glm::mat4& transform, const glm::vec4& color, float thickness, float fade, bool lit)
	{
		ST_PROFILE_FUNCTION();

		// A ring without width is nothing. The shader would still leave a trace of its edge.
		if (!CanSubmit() || thickness <= 0.0f)
			return;

		QuadDescription quad;
		for (size_t i = 0; i < 4; i++)
			quad.Positions[i] = transform * c_QuadVertexPositions[i];
		quad.Color = Premultiply(color);
		quad.Mode = DrawMode::Circle;
		quad.Lit = lit;
		quad.Parameter0 = std::min(thickness, 1.0f);
		quad.Parameter1 = std::max(fade, 0.0f);
		quad.Depth = transform[3].z;

		SubmitQuad(quad);
	}

	void Renderer2D::DrawLine(const glm::vec3& p0, const glm::vec3& p1, const glm::vec4& color, float thickness)
	{
		ST_PROFILE_FUNCTION();

		if (!CanSubmit() || thickness <= 0.0f)
			return;

		const glm::vec2 direction = glm::vec2(p1) - glm::vec2(p0);
		const float length = glm::length(direction);
		if (length <= c_Epsilon)
			return;

		// A line is a thin quad around the segment.
		const glm::vec2 offset = glm::vec2(-direction.y, direction.x) / length * (thickness * 0.5f);

		QuadDescription quad;
		quad.Positions[0] = { p0.x - offset.x, p0.y - offset.y, p0.z };
		quad.Positions[1] = { p1.x - offset.x, p1.y - offset.y, p1.z };
		quad.Positions[2] = { p1.x + offset.x, p1.y + offset.y, p1.z };
		quad.Positions[3] = { p0.x + offset.x, p0.y + offset.y, p0.z };
		quad.Color = Premultiply(color);
		quad.Depth = p0.z;

		SubmitQuad(quad);
	}

	void Renderer2D::DrawRect(const glm::vec3& position, const glm::vec2& size, const glm::vec4& color, float thickness)
	{
		const glm::mat4 transform = glm::translate(glm::mat4(1.0f), position)
			* glm::scale(glm::mat4(1.0f), { size.x, size.y, 1.0f });

		DrawRect(transform, color, thickness);
	}

	void Renderer2D::DrawRect(const glm::mat4& transform, const glm::vec4& color, float thickness)
	{
		ST_PROFILE_FUNCTION();

		if (!CanSubmit() || thickness <= 0.0f)
			return;

		const float scaleX = glm::length(glm::vec3(transform[0]));
		const float scaleY = glm::length(glm::vec3(transform[1]));
		if (scaleX <= c_Epsilon || scaleY <= c_Epsilon)
			return;

		// The frame is built from four trapezoids between the outer and an inner rectangle so
		// that corners are not drawn twice, which would show with translucent colors.
		const float insetX = std::min(thickness / scaleX, 0.5f);
		const float insetY = std::min(thickness / scaleY, 0.5f);

		glm::vec3 outer[4];
		glm::vec3 inner[4];
		for (size_t i = 0; i < 4; i++)
		{
			const glm::vec4& corner = c_QuadVertexPositions[i];
			outer[i] = transform * corner;
			inner[i] = transform * glm::vec4(corner.x - glm::sign(corner.x) * insetX, corner.y - glm::sign(corner.y) * insetY, 0.0f, 1.0f);
		}

		const glm::vec4 premultiplied = Premultiply(color);
		for (size_t i = 0; i < 4; i++)
		{
			const size_t next = (i + 1) % 4;

			QuadDescription quad;
			quad.Positions[0] = outer[i];
			quad.Positions[1] = outer[next];
			quad.Positions[2] = inner[next];
			quad.Positions[3] = inner[i];
			quad.Color = premultiplied;
			quad.Depth = transform[3].z;

			SubmitQuad(quad);
		}
	}

	void Renderer2D::DrawString(std::string_view string, const Ref<Font>& font, const glm::mat4& transform, const TextParams& textParams)
	{
		ST_PROFILE_FUNCTION();

		if (!CanSubmit() || !font || !font->GetAtlasTexture() || string.empty())
			return;

		TextLayoutParams layoutParams;
		layoutParams.Kerning = textParams.Kerning;
		layoutParams.LineSpacing = textParams.LineSpacing;
		layoutParams.Alignment = textParams.Alignment;
		layoutParams.VerticalAlignment = textParams.VerticalAlignment;

		const TextLayout layout = font->Layout(string, layoutParams);
		const glm::vec4 color = Premultiply(textParams.Color);

		for (const PositionedGlyph& positioned : layout.Glyphs)
		{
			const FontGlyph& glyph = *positioned.Glyph;
			if (glyph.Size.x <= 0.0f || glyph.Size.y <= 0.0f)
				continue;

			const float left = positioned.Position.x + glyph.Offset.x;
			const float top = positioned.Position.y + glyph.Offset.y;
			const float right = left + glyph.Size.x;
			const float bottom = top - glyph.Size.y;

			QuadDescription quad;
			quad.Positions[0] = transform * glm::vec4(left, bottom, 0.0f, 1.0f);
			quad.Positions[1] = transform * glm::vec4(right, bottom, 0.0f, 1.0f);
			quad.Positions[2] = transform * glm::vec4(right, top, 0.0f, 1.0f);
			quad.Positions[3] = transform * glm::vec4(left, top, 0.0f, 1.0f);
			quad.TexCoords[0] = { glyph.UVMin.x, glyph.UVMax.y };
			quad.TexCoords[1] = { glyph.UVMax.x, glyph.UVMax.y };
			quad.TexCoords[2] = { glyph.UVMax.x, glyph.UVMin.y };
			quad.TexCoords[3] = { glyph.UVMin.x, glyph.UVMin.y };
			quad.Color = color;
			quad.Mode = DrawMode::Text;
			quad.Depth = transform[3].z;
			quad.Albedo = font->GetAtlasTexture();

			SubmitQuad(quad);
		}
	}

	void Renderer2D::ResetStats()
	{
		if (s_Data)
			s_Data->Stats = Statistics();
	}

	Renderer2D::Statistics Renderer2D::GetStats()
	{
		return s_Data ? s_Data->Stats : Statistics();
	}

}
