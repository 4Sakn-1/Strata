#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Events/Event.h"

#include <functional>
#include <string>

namespace Strata {

	/// How the mouse cursor behaves while it is over the window.
	enum class CursorMode
	{
		Normal = 0, ///< Visible and free to leave the window.
		Hidden,     ///< Invisible while over the window, otherwise unrestricted.
		Locked      ///< Invisible and confined to the window; only movement deltas are meaningful.
	};

	/// The shapes the mouse cursor takes over a window.
	enum class CursorShape
	{
		Arrow = 0,
		TextInput,  ///< The beam over text that can be edited.
		ResizeAll,  ///< Arrows in every direction.
		ResizeNS,   ///< Arrows up and down.
		ResizeEW,   ///< Arrows left and right.
		ResizeNESW, ///< Arrows to the top right and the bottom left.
		ResizeNWSE, ///< Arrows to the top left and the bottom right.
		Hand,       ///< The pointing hand over links.
		NotAllowed  ///< A crossed circle over what cannot be used.
	};

	/// Properties a window is created with.
	struct WindowProps
	{
		std::string Title;
		uint32_t Width;
		uint32_t Height;
		bool Resizable = true;
		bool Fullscreen = false;
		/// Hidden windows behave like visible ones but never appear on screen. Used by tests.
		bool Visible = true;

		/// Properties of a window titled @p title whose drawable area is @p width by @p height.
		WindowProps(const std::string& title = "Strata Engine", uint32_t width = 1600, uint32_t height = 900)
			: Title(title), Width(width), Height(height)
		{
		}
	};

	/// Interface representing a desktop system based Window
	///
	/// The window only deals with the operating system: it produces events and owns the native
	/// handle. Presentation is the job of the GraphicsContext created for it.
	class Window
	{
	public:
		using EventCallbackFn = std::function<void(Event&)>;

		virtual ~Window() = default;

		/// Processes pending operating system events, invoking the event callback for each.
		virtual void OnUpdate() = 0;

		/// Width of the drawable area in pixels (not screen coordinates).
		virtual uint32_t GetWidth() const = 0;
		/// Height of the drawable area in pixels (not screen coordinates).
		virtual uint32_t GetHeight() const = 0;
		/// Asks for a new size of the drawable area in pixels. The system may adjust it; the
		/// size that was actually applied arrives as a WindowResizeEvent. Ignored in fullscreen.
		virtual void SetSize(uint32_t width, uint32_t height) = 0;

		// Window attributes
		/// Sets the function that OnUpdate calls with every event of the window. The application
		/// sets Application::OnEvent; a window without a callback drops its events.
		virtual void SetEventCallback(const EventCallbackFn& callback) = 0;
		/// Sets the text of the title bar, in UTF-8.
		virtual void SetTitle(const std::string& title) = 0;
		/// The text of the title bar, as SetTitle or the properties gave it.
		virtual const std::string& GetTitle() const = 0;
		/// Covers the primary monitor at its current video mode, or goes back to the position and
		/// size the window had before. Logs a warning and stays windowed when the monitor reports
		/// no video mode.
		virtual void SetFullscreen(bool fullscreen) = 0;
		/// Whether the window covers the monitor (SetFullscreen).
		virtual bool IsFullscreen() const = 0;
		/// Sets how the cursor behaves while it is over the window.
		virtual void SetCursorMode(CursorMode mode) = 0;
		/// The mode SetCursorMode set last; CursorMode::Normal at first.
		virtual CursorMode GetCursorMode() const = 0;
		/// Gives the mouse cursor @p shape while it is visible over the window. Shapes that the
		/// system does not have show as the arrow.
		virtual void SetCursorShape(CursorShape shape) = 0;
		/// The shape SetCursorShape gave last, also when the system shows the arrow for it;
		/// CursorShape::Arrow at first.
		virtual CursorShape GetCursorShape() const = 0;

		/// The text on the clipboard of the system, in UTF-8. Empty when the clipboard holds
		/// something else or nothing.
		virtual std::string GetClipboardText() const = 0;
		/// Puts @p text, in UTF-8, onto the clipboard of the system.
		virtual void SetClipboardText(const std::string& text) = 0;
		/// How much larger than at 96 pixels per inch things have to be drawn on the monitor
		/// the window is on to look the size the system intends: 1.5 for 144 pixels per inch,
		/// for example. User interfaces scale their sizes by it.
		virtual float GetContentScale() const = 0;

		/// The underlying GLFWwindow*.
		virtual void* GetNativeWindow() const = 0;

		/// Creates a window. Returns null when the system cannot create one (for example when
		/// no display is available); the reason is written to the log.
		static Scope<Window> Create(const WindowProps& props = WindowProps());
	};

}
