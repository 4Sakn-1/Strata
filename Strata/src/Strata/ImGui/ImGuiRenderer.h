#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Renderer/BindingSetCache.h"

#include <imgui.h>
#include <nvrhi/nvrhi.h>

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace Strata {

	class Framebuffer;
	class Texture2D;

	/// Draws what Dear ImGui puts together into a framebuffer: the renderer backend of an
	/// ImGui context.
	///
	/// It makes, updates and destroys the textures that ImGui asks for (see ImTextureData), and
	/// shows textures and framebuffers of the engine through identifiers that hold for one
	/// frame (see GetTextureID). Colors and textures are blended premultiplied, like everything
	/// the renderer draws. The draw callbacks of ImGuiPlatformIO that reset the render state and
	/// choose linear or nearest sampling are supported; other callbacks are called and may not
	/// draw. The ImGuiLayer owns one, and it needs an initialized Renderer.
	class ImGuiRenderer
	{
	public:
		/// The largest size of a texture that ImGui may ask for: what every Vulkan device makes.
		static constexpr int MaxTextureSize = 4096;

		/// Becomes the renderer of the ImGui context that is current, which must have none yet.
		ImGuiRenderer();
		/// Destroys the textures it made and leaves its context without a renderer. The
		/// context must still exist; it need not be current.
		~ImGuiRenderer();

		ImGuiRenderer(const ImGuiRenderer&) = delete;
		ImGuiRenderer& operator=(const ImGuiRenderer&) = delete;

		/// Makes, updates and destroys the textures that @p drawData asks for, then draws it over
		/// what @p target holds, which is as large as the display of @p drawData times its
		/// framebuffer scale. @p drawData comes from the context of the renderer, which has to be
		/// current. The identifiers of GetTextureID hold no longer afterwards.
		void Render(ImDrawData& drawData, const Ref<Framebuffer>& target);

		/// An identifier for ImGui::Image and the draw lists of ImGui that shows @p texture,
		/// sampled as the texture says, until the next Render. A texture that could not be made
		/// shows nothing. Drawing with the identifier after that Render is a mistake that Render
		/// stops at.
		ImTextureID GetTextureID(const Ref<Texture2D>& texture);
		/// The same for the color attachment that @p framebuffer has at the time of the call.
		ImTextureID GetTextureID(const Ref<Framebuffer>& framebuffer);
	private:
		// What a draw command samples. A texture that could not be made has no handle.
		struct TextureBinding
		{
			nvrhi::TextureHandle Texture;
			nvrhi::SamplerHandle Sampler;
		};

		/// Makes the shaders, binding layouts and pipeline that every frame draws with. The renderer
		/// cannot work without them and stops when they cannot be made.
		void CreatePipeline();
		/// Makes, updates or destroys @p texture, as its status asks.
		void UpdateTexture(ImTextureData& texture);
		/// Makes the GPU texture that ImGui asks for and gives it an identifier. One that cannot be
		/// made is logged once and keeps its identifier, and what uses it is not drawn.
		void CreateTexture(ImTextureData& texture);
		/// Copies the rectangle of @p texture that ImGui changed to the GPU.
		void UpdateTextureRegion(ImTextureData& texture);
		/// Forgets @p texture. Command lists that still use it keep it until the GPU is done with it.
		void DestroyTexture(ImTextureData& texture);
		/// An identifier for @p binding that holds until the next Render.
		ImTextureID AddFrameTexture(TextureBinding binding);
		/// What @p id samples. Null for an identifier that is unknown or belongs to an earlier frame.
		const TextureBinding* FindTexture(ImTextureID id) const;
		/// The binding set that samples @p texture with @p sampler, kept while frames use it. Null
		/// when it cannot be made.
		nvrhi::IBindingSet* GetBindingSet(nvrhi::ITexture* texture, nvrhi::ISampler* sampler);
		/// Grows the vertex and index buffers, doubling them, until they hold @p vertexCount vertices
		/// and @p indexCount indices. Returns false and logs an error when they cannot be made.
		bool EnsureBufferCapacity(size_t vertexCount, size_t indexCount);
		/// Records the draw commands of @p drawData into @p target. A command that names an unknown
		/// texture identifier is a mistake that it stops at before anything is recorded.
		void DrawLists(const ImDrawData& drawData, const Framebuffer& target);
	private:
		ImGuiContext* m_Context = nullptr;

		nvrhi::ShaderHandle m_VertexShader;
		nvrhi::ShaderHandle m_FragmentShader;
		nvrhi::InputLayoutHandle m_InputLayout;
		nvrhi::BindingLayoutHandle m_TransformBindingLayout;
		nvrhi::BindingLayoutHandle m_TextureBindingLayout;
		nvrhi::GraphicsPipelineHandle m_Pipeline;
		nvrhi::BufferHandle m_TransformBuffer;
		nvrhi::BindingSetHandle m_TransformBindingSet;
		BindingSetCache m_TextureBindingSets;

		nvrhi::BufferHandle m_VertexBuffer;
		nvrhi::BufferHandle m_IndexBuffer;
		size_t m_VertexCapacity = 0;
		size_t m_IndexCapacity = 0;
		std::vector<ImDrawVert> m_Vertices;
		std::vector<ImDrawIdx> m_Indices;

		// The textures that ImGui asked for, by the identifiers they were given.
		std::unordered_map<ImTextureID, TextureBinding> m_Textures;
		ImTextureID m_NextTextureID = 1;

		// The textures that GetTextureID gave identifiers for until the next Render, which
		// ends the frame they belong to.
		std::vector<TextureBinding> m_FrameTextures;
		uint32_t m_Frame = 0;
	};

}
