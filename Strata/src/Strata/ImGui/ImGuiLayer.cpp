#include "stpch.h"
#include "Strata/ImGui/ImGuiLayer.h"

#include "Strata/Core/Application.h"
#include "Strata/Core/Assert.h"
#include "Strata/Core/EmbeddedResources.h"
#include "Strata/Core/FileSystem.h"
#include "Strata/Events/ApplicationEvent.h"
#include "Strata/Events/KeyEvent.h"
#include "Strata/Events/MouseEvent.h"
#include "Strata/ImGui/ImGuiRenderer.h"
#include "Strata/Renderer/Framebuffer.h"
#include "Strata/Renderer/Renderer.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <span>

namespace Strata {

	namespace {

		// ImGui needs time to pass, also in frames that take none.
		constexpr float c_MinDeltaTime = 1.0e-5f;

		void ReportImGuiFailure(const char* expression, const char* file, int line)
		{
			Assert::ReportFailure(true, expression, file, line);
		}

		ImGuiKey ToImGuiKey(KeyCode key)
		{
			if (key >= Key::D0 && key <= Key::D9)
				return (ImGuiKey)(ImGuiKey_0 + (key - Key::D0));
			if (key >= Key::A && key <= Key::Z)
				return (ImGuiKey)(ImGuiKey_A + (key - Key::A));
			if (key >= Key::F1 && key <= Key::F24)
				return (ImGuiKey)(ImGuiKey_F1 + (key - Key::F1));
			// The keys of the keypad, from 0 to the equals sign, are in the same order in both.
			if (key >= Key::KP0 && key <= Key::KPEqual)
				return (ImGuiKey)(ImGuiKey_Keypad0 + (key - Key::KP0));

			switch (key)
			{
				case Key::Space:        return ImGuiKey_Space;
				case Key::Apostrophe:   return ImGuiKey_Apostrophe;
				case Key::Comma:        return ImGuiKey_Comma;
				case Key::Minus:        return ImGuiKey_Minus;
				case Key::Period:       return ImGuiKey_Period;
				case Key::Slash:        return ImGuiKey_Slash;
				case Key::Semicolon:    return ImGuiKey_Semicolon;
				case Key::Equal:        return ImGuiKey_Equal;
				case Key::LeftBracket:  return ImGuiKey_LeftBracket;
				case Key::Backslash:    return ImGuiKey_Backslash;
				case Key::RightBracket: return ImGuiKey_RightBracket;
				case Key::GraveAccent:  return ImGuiKey_GraveAccent;
				// The keys that keyboards outside of the US have next to the left shift.
				case Key::World1:       return ImGuiKey_Oem102;
				case Key::World2:       return ImGuiKey_Oem102;
				case Key::Escape:       return ImGuiKey_Escape;
				case Key::Enter:        return ImGuiKey_Enter;
				case Key::Tab:          return ImGuiKey_Tab;
				case Key::Backspace:    return ImGuiKey_Backspace;
				case Key::Insert:       return ImGuiKey_Insert;
				case Key::Delete:       return ImGuiKey_Delete;
				case Key::Right:        return ImGuiKey_RightArrow;
				case Key::Left:         return ImGuiKey_LeftArrow;
				case Key::Down:         return ImGuiKey_DownArrow;
				case Key::Up:           return ImGuiKey_UpArrow;
				case Key::PageUp:       return ImGuiKey_PageUp;
				case Key::PageDown:     return ImGuiKey_PageDown;
				case Key::Home:         return ImGuiKey_Home;
				case Key::End:          return ImGuiKey_End;
				case Key::CapsLock:     return ImGuiKey_CapsLock;
				case Key::ScrollLock:   return ImGuiKey_ScrollLock;
				case Key::NumLock:      return ImGuiKey_NumLock;
				case Key::PrintScreen:  return ImGuiKey_PrintScreen;
				case Key::Pause:        return ImGuiKey_Pause;
				case Key::LeftShift:    return ImGuiKey_LeftShift;
				case Key::LeftControl:  return ImGuiKey_LeftCtrl;
				case Key::LeftAlt:      return ImGuiKey_LeftAlt;
				case Key::LeftSuper:    return ImGuiKey_LeftSuper;
				case Key::RightShift:   return ImGuiKey_RightShift;
				case Key::RightControl: return ImGuiKey_RightCtrl;
				case Key::RightAlt:     return ImGuiKey_RightAlt;
				case Key::RightSuper:   return ImGuiKey_RightSuper;
				case Key::Menu:         return ImGuiKey_Menu;
				default:                return ImGuiKey_None;
			}
		}

		CursorShape ToCursorShape(ImGuiMouseCursor cursor)
		{
			switch (cursor)
			{
				case ImGuiMouseCursor_TextInput:  return CursorShape::TextInput;
				case ImGuiMouseCursor_ResizeAll:  return CursorShape::ResizeAll;
				case ImGuiMouseCursor_ResizeNS:   return CursorShape::ResizeNS;
				case ImGuiMouseCursor_ResizeEW:   return CursorShape::ResizeEW;
				case ImGuiMouseCursor_ResizeNESW: return CursorShape::ResizeNESW;
				case ImGuiMouseCursor_ResizeNWSE: return CursorShape::ResizeNWSE;
				case ImGuiMouseCursor_Hand:       return CursorShape::Hand;
				case ImGuiMouseCursor_NotAllowed: return CursorShape::NotAllowed;
				// The arrow for the rest: no cursor, and those of waiting, which windows lack.
				default:                          return CursorShape::Arrow;
			}
		}

	}

	ImGuiLayer::ImGuiLayer(const ImGuiLayerSpecification& specification)
		: Layer("ImGui"), m_Specification(specification)
	{
	}

	ImGuiLayer::~ImGuiLayer()
	{
		ST_CORE_ASSERT(!m_Context, "An ImGuiLayer was destroyed while it was attached");
	}

	void ImGuiLayer::OnAttach()
	{
		ST_PROFILE_FUNCTION();

		Application& application = Application::Get();
		if (!application.HasGraphicsContext())
			return;

		// ImGui checks how it is used where the engine checks its asserts.
		SetImGuiAssertionHandler(ReportImGuiFailure);

		IMGUI_CHECKVERSION();
		m_Context = ImGui::CreateContext();
		ImGui::SetCurrentContext(m_Context);
		if (m_Specification.RecordItems)
			m_ItemRecorder = CreateScope<ImGuiItemRecorder>(*m_Context);

		ImGuiIO& io = ImGui::GetIO();
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
		if (m_Specification.EnableDocking)
			io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
		// The layer keeps the settings itself, under UTF-8 paths on every system, and ImGui
		// writes no log files.
		io.IniFilename = nullptr;
		io.LogFilename = nullptr;
		io.BackendPlatformName = "Strata";
		if (application.HasWindow())
			io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;

		ImGuiPlatformIO& platformIO = ImGui::GetPlatformIO();
		platformIO.Platform_ClipboardUserData = this;
		platformIO.Platform_GetClipboardTextFn = GetClipboardText;
		platformIO.Platform_SetClipboardTextFn = SetClipboardText;

		// The embedded font lasts as long as the program, and the atlas only reads it.
		const std::span<const uint8_t> font = EmbeddedResources::Get("Fonts/Roboto-Medium.ttf");
		ST_CORE_ASSERT(!font.empty(), "The default font is not embedded");
		ImFontConfig fontConfig;
		fontConfig.FontDataOwnedByAtlas = false;
		io.Fonts->AddFontFromMemoryTTF((void*)font.data(), (int)font.size(), FontSize, &fontConfig);

		ImGuiStyle& style = ImGui::GetStyle();
		ImGui::StyleColorsDark(&style);
		style.FontSizeBase = FontSize;
		m_BaseStyle = style;
		UpdateContentScale(application);

		LoadSettings();

		m_Renderer = CreateScope<ImGuiRenderer>();

		const glm::uvec2 size = application.GetDrawingSize();
		FramebufferSpecification framebufferSpecification;
		framebufferSpecification.Width = size.x;
		framebufferSpecification.Height = size.y;
		framebufferSpecification.DebugName = "ImGui";
		// Without a framebuffer, which has said why, the user interface is not seen.
		m_Framebuffer = Framebuffer::Create(framebufferSpecification);
	}

	void ImGuiLayer::OnDetach()
	{
		ST_PROFILE_FUNCTION();

		if (!m_Context)
			return;

		ImGui::SetCurrentContext(m_Context);
		SaveSettings();

		m_Renderer.reset();
		m_Framebuffer.reset();
		m_ItemRecorder.reset();

		Application& application = Application::Get();
		if (application.HasWindow())
			application.GetWindow().SetCursorShape(CursorShape::Arrow);

		ImGui::DestroyContext(m_Context);
		m_Context = nullptr;
		m_ModifiersDown.fill(false);
		m_ClipboardText.clear();
		m_ContentScale = 0.0f;
	}

	void ImGuiLayer::OnUpdate(Timestep timestep)
	{
		ST_PROFILE_FUNCTION();

		if (!m_Context)
			return;

		ImGui::SetCurrentContext(m_Context);
		Application& application = Application::Get();

		const glm::uvec2 size = application.GetDrawingSize();
		ImGuiIO& io = ImGui::GetIO();
		io.DisplaySize = ImVec2((float)size.x, (float)size.y);
		io.DeltaTime = std::max(timestep.GetSeconds(), c_MinDeltaTime);
		UpdateContentScale(application);

		if (m_ItemRecorder)
			m_ItemRecorder->BeginFrame();
		ImGui::NewFrame();
		for (Layer* layer : application.GetLayerStack())
			layer->OnImGuiRender();
		ImGui::Render();
		if (m_ItemRecorder)
			m_ItemRecorder->EndFrame();

		UpdateMouseCursor(application);
		if (io.WantSaveIniSettings)
			SaveSettings();

		if (!m_Framebuffer)
			return;

		m_Framebuffer->Resize(size.x, size.y);
		m_Framebuffer->Clear();
		m_Renderer->Render(*ImGui::GetDrawData(), m_Framebuffer);
		Renderer::PresentToScreen(m_Framebuffer, ScreenFit::Stretch);
	}

	std::span<const ImGuiItem> ImGuiLayer::GetItems() const
	{
		if (!m_ItemRecorder)
			return {};

		return m_ItemRecorder->GetItems();
	}

	const ImGuiItem* ImGuiLayer::FindItem(std::string_view text, std::string_view window) const
	{
		if (!m_ItemRecorder)
			return nullptr;

		return m_ItemRecorder->FindItem(text, window);
	}

	void ImGuiLayer::OnEvent(Event& event)
	{
		if (!m_Context)
			return;

		ImGui::SetCurrentContext(m_Context);
		ImGuiIO& io = ImGui::GetIO();
		const bool mouse = !(io.ConfigFlags & ImGuiConfigFlags_NoMouse);

		EventDispatcher dispatcher(event);
		dispatcher.Dispatch<MouseMovedEvent>([&io, mouse](MouseMovedEvent& e)
		{
			if (mouse)
			{
				io.AddMouseSourceEvent(ImGuiMouseSource_Mouse);
				io.AddMousePosEvent(e.GetX(), e.GetY());
			}
			return false;
		});
		dispatcher.Dispatch<MouseButtonPressedEvent>([&io, mouse](MouseButtonPressedEvent& e)
		{
			if (mouse && e.GetMouseButton() < ImGuiMouseButton_COUNT)
				io.AddMouseButtonEvent(e.GetMouseButton(), true);
			return false;
		});
		dispatcher.Dispatch<MouseButtonReleasedEvent>([&io, mouse](MouseButtonReleasedEvent& e)
		{
			if (mouse && e.GetMouseButton() < ImGuiMouseButton_COUNT)
				io.AddMouseButtonEvent(e.GetMouseButton(), false);
			return false;
		});
		dispatcher.Dispatch<MouseScrolledEvent>([&io, mouse](MouseScrolledEvent& e)
		{
			if (mouse)
				io.AddMouseWheelEvent(e.GetXOffset(), e.GetYOffset());
			return false;
		});
		dispatcher.Dispatch<KeyPressedEvent>([this](KeyPressedEvent& e)
		{
			OnKeyEvent(e.GetKeyCode(), true);
			return false;
		});
		dispatcher.Dispatch<KeyReleasedEvent>([this](KeyReleasedEvent& e)
		{
			OnKeyEvent(e.GetKeyCode(), false);
			return false;
		});
		dispatcher.Dispatch<KeyTypedEvent>([&io](KeyTypedEvent& e)
		{
			io.AddInputCharacter(e.GetCodepoint());
			return false;
		});
		dispatcher.Dispatch<WindowFocusEvent>([&io](WindowFocusEvent&)
		{
			io.AddFocusEvent(true);
			return false;
		});
		dispatcher.Dispatch<WindowLostFocusEvent>([this, &io](WindowLostFocusEvent&)
		{
			// Keys released elsewhere are not heard of: ImGui lets go of all of them.
			io.AddFocusEvent(false);
			m_ModifiersDown.fill(false);
			return false;
		});

		const EventType type = event.GetEventType();
		if (!m_BlockEvents || type == EventType::KeyReleased || type == EventType::MouseButtonReleased)
			return;

		if ((event.IsInCategory(EventCategoryMouse) && io.WantCaptureMouse) || (event.IsInCategory(EventCategoryKeyboard) && io.WantCaptureKeyboard))
			event.Handled = true;
	}

	ImTextureID ImGuiLayer::GetTextureID(const Ref<Texture2D>& texture)
	{
		ST_CORE_VERIFY(m_Renderer, "ImGuiLayer::GetTextureID needs the layer to be attached with graphics");
		return m_Renderer->GetTextureID(texture);
	}

	ImTextureID ImGuiLayer::GetTextureID(const Ref<Framebuffer>& framebuffer)
	{
		ST_CORE_VERIFY(m_Renderer, "ImGuiLayer::GetTextureID needs the layer to be attached with graphics");
		return m_Renderer->GetTextureID(framebuffer);
	}

	const char* ImGuiLayer::GetClipboardText(ImGuiContext*)
	{
		ImGuiLayer& layer = *(ImGuiLayer*)ImGui::GetPlatformIO().Platform_ClipboardUserData;

		Application& application = Application::Get();
		if (application.HasWindow())
			layer.m_ClipboardText = application.GetWindow().GetClipboardText();

		return layer.m_ClipboardText.c_str();
	}

	void ImGuiLayer::SetClipboardText(ImGuiContext*, const char* text)
	{
		ImGuiLayer& layer = *(ImGuiLayer*)ImGui::GetPlatformIO().Platform_ClipboardUserData;
		layer.m_ClipboardText = text;

		Application& application = Application::Get();
		if (application.HasWindow())
			application.GetWindow().SetClipboardText(layer.m_ClipboardText);
	}

	void ImGuiLayer::SetUpStyle(float contentScale)
	{
		// Colors that layers have changed stay as they are.
		ImGuiStyle& style = ImGui::GetStyle();
		ImVec4 colors[ImGuiCol_COUNT];
		std::copy(std::begin(style.Colors), std::end(style.Colors), colors);

		style = m_BaseStyle;
		std::copy(std::begin(colors), std::end(colors), style.Colors);
		style.ScaleAllSizes(contentScale);
		style.FontScaleDpi = contentScale;
		m_ContentScale = contentScale;
	}

	void ImGuiLayer::UpdateContentScale(Application& application)
	{
		const float contentScale = application.HasWindow() ? application.GetWindow().GetContentScale() : 1.0f;
		if (contentScale != m_ContentScale)
			SetUpStyle(contentScale);
	}

	void ImGuiLayer::UpdateMouseCursor(Application& application)
	{
		if (!application.HasWindow() || (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange))
			return;

		// A game may have hidden or captured the cursor.
		Window& window = application.GetWindow();
		if (window.GetCursorMode() == CursorMode::Normal)
			window.SetCursorShape(ToCursorShape(ImGui::GetMouseCursor()));
	}

	void ImGuiLayer::OnKeyEvent(KeyCode key, bool down)
	{
		ImGuiIO& io = ImGui::GetIO();

		if (key >= Key::LeftShift && key <= Key::RightSuper)
		{
			m_ModifiersDown[key - Key::LeftShift] = down;

			// Shift, control, alt and super on the left, then on the right.
			auto isDown = [this](KeyCode left)
			{
				const size_t index = left - Key::LeftShift;
				return m_ModifiersDown[index] || m_ModifiersDown[index + 4];
			};
			io.AddKeyEvent(ImGuiMod_Shift, isDown(Key::LeftShift));
			io.AddKeyEvent(ImGuiMod_Ctrl, isDown(Key::LeftControl));
			io.AddKeyEvent(ImGuiMod_Alt, isDown(Key::LeftAlt));
			io.AddKeyEvent(ImGuiMod_Super, isDown(Key::LeftSuper));
		}

		const ImGuiKey imguiKey = ToImGuiKey(key);
		if (imguiKey != ImGuiKey_None)
			io.AddKeyEvent(imguiKey, down);
	}

	void ImGuiLayer::LoadSettings()
	{
		const std::filesystem::path& path = m_Specification.SettingsPath;
		if (path.empty() || !FileSystem::Exists(path))
			return;

		const std::optional<std::string> settings = FileSystem::ReadFileText(path);
		if (!settings)
		{
			ST_CORE_WARN("Could not read the arrangement of the windows from '{0}'", path);
			return;
		}

		ImGui::LoadIniSettingsFromMemory(settings->data(), settings->size());
	}

	void ImGuiLayer::SaveSettings()
	{
		ImGui::GetIO().WantSaveIniSettings = false;
		if (m_Specification.SettingsPath.empty())
			return;

		// FileSystem says why when it cannot write the file.
		size_t size = 0;
		const char* settings = ImGui::SaveIniSettingsToMemory(&size);
		FileSystem::WriteFileText(m_Specification.SettingsPath, std::string_view(settings, size));
	}

}
