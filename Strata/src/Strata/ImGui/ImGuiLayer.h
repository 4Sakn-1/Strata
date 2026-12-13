#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Core/KeyCodes.h"
#include "Strata/Core/Layer.h"
#include "Strata/ImGui/ImGuiItemRecorder.h"

#include <imgui.h>

#include <array>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

namespace Strata {

	class Application;
	class Framebuffer;
	class ImGuiRenderer;
	class Texture2D;

	/// Configures an ImGuiLayer.
	struct ImGuiLayerSpecification
	{
		/// The file that keeps the arrangement of the windows from one run to the next, read when
		/// the layer is attached and written when it changes and when the layer is detached.
		/// Empty keeps it nowhere.
		std::filesystem::path SettingsPath;
		/// Lets windows dock into each other and into dock spaces.
		bool EnableDocking = true;
		/// Keeps the items of the user interface of every frame (GetItems), which tests and
		/// tools that drive the interface find their way with. Off at first, as it takes time
		/// for every item.
		bool RecordItems = false;
	};

	/// Runs Dear ImGui in an Application: the user interfaces of tools, such as the editor.
	///
	/// Push it as an overlay. Every frame, after the layers below it have updated, it calls
	/// OnImGuiRender of every layer, bottom to top, draws the user interface into a framebuffer
	/// the size of the window and presents that, which covers what layers presented before.
	/// It hands ImGui the events of the window and gives it the clipboard and the cursor shapes
	/// of the window; without a window, the clipboard is the layer's own. Sizes are scaled by
	/// the content scale of the window. ImGui cannot hide the cursor. While the flag
	/// ImGuiConfigFlags_NoMouse of ImGui is set, the layer hands ImGui nothing of the mouse:
	/// ImGui would still take the focus from its windows on a click.
	///
	/// Without graphics the layer does nothing, as there is nothing to draw with. Games do not
	/// use it, and the runtime does not link it.
	class ImGuiLayer : public Layer
	{
	public:
		/// The size of the default font, in pixels at a content scale of 1.
		static constexpr float FontSize = 16.0f;

		/// Keeps @p specification. ImGui is set up when the layer is attached.
		explicit ImGuiLayer(const ImGuiLayerSpecification& specification = ImGuiLayerSpecification());
		~ImGuiLayer() override;

		void OnAttach() override;
		void OnDetach() override;
		void OnUpdate(Timestep timestep) override;
		void OnEvent(Event& event) override;

		/// Whether the events that ImGui wants go no further down the layer stack: those of
		/// the mouse while ImGui wants the mouse, those of the keyboard while it wants the
		/// keyboard. On at first. Releases of keys and mouse buttons always go on, so that no
		/// layer below misses the end of a press that it saw.
		void SetBlockEvents(bool block) { m_BlockEvents = block; }
		/// Whether the layer keeps the events that ImGui wants from the layers below (see SetBlockEvents).
		bool GetBlockEvents() const { return m_BlockEvents; }

		/// An identifier for ImGui::Image that shows @p texture in the frame that is being put
		/// together. See ImGuiRenderer::GetTextureID. Only while the layer is attached with
		/// graphics.
		ImTextureID GetTextureID(const Ref<Texture2D>& texture);
		/// The same for the color attachment of @p framebuffer.
		ImTextureID GetTextureID(const Ref<Framebuffer>& framebuffer);

		/// What the user interface is drawn into, which holds the last frame. Null when the
		/// layer is not attached, without graphics, and when it could not be made.
		const Ref<Framebuffer>& GetFramebuffer() const { return m_Framebuffer; }
		/// The ImGui context of the layer, which is current while layers draw their user
		/// interfaces. Null when the layer is not attached and without graphics.
		ImGuiContext* GetContext() const { return m_Context; }

		/// Whether the layer records the items of its frames, as it does while it is attached
		/// with graphics when its specification asks it to (see ImGuiLayerSpecification::RecordItems).
		bool IsRecordingItems() const { return m_ItemRecorder != nullptr; }
		/// The items of the user interface of the last frame, when the specification asks
		/// for them to be recorded (see ImGuiItemRecorder). None otherwise, and while the layer
		/// is not attached or has no graphics.
		std::span<const ImGuiItem> GetItems() const;
		/// The item of the last frame that ImGuiItemRecorder::FindItem finds, or null.
		const ImGuiItem* FindItem(std::string_view text, std::string_view window = {}) const;
	private:
		static const char* GetClipboardText(ImGuiContext* context);
		static void SetClipboardText(ImGuiContext* context, const char* text);

		void SetUpStyle(float contentScale);
		void UpdateContentScale(Application& application);
		void UpdateMouseCursor(Application& application);
		void OnKeyEvent(KeyCode key, bool down);
		void LoadSettings();
		void SaveSettings();
	private:
		ImGuiLayerSpecification m_Specification;
		ImGuiContext* m_Context = nullptr;
		Scope<ImGuiItemRecorder> m_ItemRecorder;
		Scope<ImGuiRenderer> m_Renderer;
		Ref<Framebuffer> m_Framebuffer;

		bool m_BlockEvents = true;
		// The modifier keys that are down, from LeftShift to RightSuper.
		std::array<bool, Key::RightSuper - Key::LeftShift + 1> m_ModifiersDown = {};
		// What the clipboard held when ImGui last asked, or all it holds without a window.
		std::string m_ClipboardText;

		// The style before it is scaled, and the content scale it is scaled by.
		ImGuiStyle m_BaseStyle;
		float m_ContentScale = 0.0f;
	};

}
