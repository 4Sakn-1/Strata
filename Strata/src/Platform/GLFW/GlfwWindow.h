#pragma once

#include "Strata/Core/GamepadSlots.h"
#include "Strata/Core/Window.h"

#include <array>

struct GLFWcursor;
struct GLFWwindow;

namespace Strata {

	/// Window implementation for Windows, macOS and Linux built on GLFW.
	class GlfwWindow : public Window
	{
	public:
		GlfwWindow() = default;
		/// Destroys the window and its cursors. The last window to go terminates GLFW.
		virtual ~GlfwWindow();

		/// Creates the native window. Returns false when the system cannot create one.
		bool Init(const WindowProps& props);

		void OnUpdate() override;

		uint32_t GetWidth() const override { return m_Data.Width; }
		uint32_t GetHeight() const override { return m_Data.Height; }
		void SetSize(uint32_t width, uint32_t height) override;

		// Window attributes
		void SetEventCallback(const EventCallbackFn& callback) override { m_Data.EventCallback = callback; }
		void SetTitle(const std::string& title) override;
		const std::string& GetTitle() const override { return m_Data.Title; }
		void SetFullscreen(bool fullscreen) override;
		bool IsFullscreen() const override { return m_Data.Fullscreen; }
		void SetCursorMode(CursorMode mode) override;
		CursorMode GetCursorMode() const override { return m_Data.Cursor; }
		void SetCursorShape(CursorShape shape) override;
		CursorShape GetCursorShape() const override { return m_CursorShape; }

		std::string GetClipboardText() const override;
		void SetClipboardText(const std::string& text) override;
		float GetContentScale() const override;

		void* GetNativeWindow() const override { return m_Window; }
	private:
		void Shutdown();
		void PollGamepads();
	private:
		GLFWwindow* m_Window = nullptr;

		// The cursors of the shapes, made when they are first used. Null shows the arrow.
		std::array<GLFWcursor*, (size_t)CursorShape::NotAllowed + 1> m_Cursors = {};
		CursorShape m_CursorShape = CursorShape::Arrow;

		/// The state that the callbacks of GLFW reach through the user pointer of the window.
		struct WindowData
		{
			std::string Title;
			uint32_t Width = 0, Height = 0;
			bool Fullscreen = false;
			CursorMode Cursor = CursorMode::Normal;

			// Scale from screen coordinates to pixels (differs from 1 on high-DPI displays).
			float PixelScaleX = 1.0f, PixelScaleY = 1.0f;

			// Windowed placement restored when leaving fullscreen.
			int WindowedX = 0, WindowedY = 0, WindowedWidth = 0, WindowedHeight = 0;

			EventCallbackFn EventCallback;
		};

		WindowData m_Data;
		GamepadSlots m_GamepadSlots;
	};

}
