#include "stpch.h"
#include "Platform/GLFW/GlfwWindow.h"

#include "Strata/Core/FileSystem.h"
#include "Strata/Core/Input.h"

#include "Strata/Events/ApplicationEvent.h"
#include "Strata/Events/MouseEvent.h"
#include "Strata/Events/KeyEvent.h"

#include <GLFW/glfw3.h>

namespace Strata {

	static uint8_t s_GLFWWindowCount = 0;

	// The error that the call in progress expects and handles, which is no error to report: a
	// clipboard without text, or a cursor shape that the system does not have.
	static thread_local int s_ExpectedGLFWError = GLFW_NO_ERROR;

	static void GLFWErrorCallback(int error, const char* description)
	{
		if (error == s_ExpectedGLFWError)
			return;

		ST_CORE_ERROR("GLFW Error ({0}): {1}", error, description);
	}

	static int ToGlfwCursorShape(CursorShape shape)
	{
		switch (shape)
		{
			case CursorShape::Arrow:      return GLFW_ARROW_CURSOR;
			case CursorShape::TextInput:  return GLFW_IBEAM_CURSOR;
			case CursorShape::ResizeAll:  return GLFW_RESIZE_ALL_CURSOR;
			case CursorShape::ResizeNS:   return GLFW_RESIZE_NS_CURSOR;
			case CursorShape::ResizeEW:   return GLFW_RESIZE_EW_CURSOR;
			case CursorShape::ResizeNESW: return GLFW_RESIZE_NESW_CURSOR;
			case CursorShape::ResizeNWSE: return GLFW_RESIZE_NWSE_CURSOR;
			case CursorShape::Hand:       return GLFW_POINTING_HAND_CURSOR;
			case CursorShape::NotAllowed: return GLFW_NOT_ALLOWED_CURSOR;
		}

		ST_CORE_ASSERT(false, "Unknown cursor shape");
		return GLFW_ARROW_CURSOR;
	}

	GlfwWindow::~GlfwWindow()
	{
		ST_PROFILE_FUNCTION();

		Shutdown();
	}

	bool GlfwWindow::Init(const WindowProps& props)
	{
		ST_PROFILE_FUNCTION();

		ST_CORE_ASSERT(!m_Window, "The window has already been created");

		m_Data.Title = props.Title;
		m_Data.WindowedWidth = (int)props.Width;
		m_Data.WindowedHeight = (int)props.Height;

		ST_CORE_INFO("Creating window {0} ({1}, {2})", props.Title, props.Width, props.Height);

		if (s_GLFWWindowCount == 0)
		{
			ST_PROFILE_SCOPE("glfwInit");
			glfwSetErrorCallback(GLFWErrorCallback);
			if (!glfwInit())
			{
				ST_CORE_ERROR("Could not initialize GLFW. Is a display available?");
				return false;
			}
		}

		{
			ST_PROFILE_SCOPE("glfwCreateWindow");

			// Rendering goes through Vulkan; GLFW must not create an OpenGL context.
			glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
			glfwWindowHint(GLFW_RESIZABLE, props.Resizable ? GLFW_TRUE : GLFW_FALSE);
			glfwWindowHint(GLFW_VISIBLE, props.Visible ? GLFW_TRUE : GLFW_FALSE);

			m_Window = glfwCreateWindow((int)props.Width, (int)props.Height, m_Data.Title.c_str(), nullptr, nullptr);
			if (!m_Window)
			{
				ST_CORE_ERROR("Could not create the window '{0}'", props.Title);
				if (s_GLFWWindowCount == 0)
					glfwTerminate();
				return false;
			}

			++s_GLFWWindowCount;
		}

		glfwSetWindowUserPointer(m_Window, &m_Data);

		int framebufferWidth = 0, framebufferHeight = 0;
		glfwGetFramebufferSize(m_Window, &framebufferWidth, &framebufferHeight);
		m_Data.Width = (uint32_t)framebufferWidth;
		m_Data.Height = (uint32_t)framebufferHeight;

		int windowWidth = 0, windowHeight = 0;
		glfwGetWindowSize(m_Window, &windowWidth, &windowHeight);
		if (windowWidth > 0 && windowHeight > 0)
		{
			m_Data.PixelScaleX = (float)framebufferWidth / (float)windowWidth;
			m_Data.PixelScaleY = (float)framebufferHeight / (float)windowHeight;
		}

		// Set GLFW callbacks
		glfwSetFramebufferSizeCallback(m_Window, [](GLFWwindow* window, int width, int height)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
			data.Width = (uint32_t)width;
			data.Height = (uint32_t)height;

			int logicalWidth = 0, logicalHeight = 0;
			glfwGetWindowSize(window, &logicalWidth, &logicalHeight);
			if (logicalWidth > 0 && logicalHeight > 0)
			{
				data.PixelScaleX = (float)width / (float)logicalWidth;
				data.PixelScaleY = (float)height / (float)logicalHeight;
			}

			if (!data.EventCallback)
				return;

			WindowResizeEvent event((unsigned int)width, (unsigned int)height);
			data.EventCallback(event);
		});

		glfwSetWindowCloseCallback(m_Window, [](GLFWwindow* window)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
			if (!data.EventCallback)
				return;

			WindowCloseEvent event;
			data.EventCallback(event);
		});

		glfwSetDropCallback(m_Window, [](GLFWwindow* window, int count, const char** paths)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
			if (!data.EventCallback || count <= 0)
				return;

			// GLFW hands over the paths in UTF-8 on every platform.
			std::vector<std::filesystem::path> dropped;
			dropped.reserve((size_t)count);
			for (int i = 0; i < count; i++)
				dropped.push_back(FileSystem::ToPath(paths[i]));

			WindowDropEvent event(std::move(dropped));
			data.EventCallback(event);
		});

		glfwSetWindowFocusCallback(m_Window, [](GLFWwindow* window, int focused)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
			if (!data.EventCallback)
				return;

			if (focused)
			{
				WindowFocusEvent event;
				data.EventCallback(event);
			}
			else
			{
				WindowLostFocusEvent event;
				data.EventCallback(event);
			}
		});

		glfwSetKeyCallback(m_Window, [](GLFWwindow* window, int key, int scancode, int action, int mods)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
			if (!data.EventCallback || key < 0)
				return;

			switch (action)
			{
				case GLFW_PRESS:
				{
					KeyPressedEvent event((KeyCode)key, false);
					data.EventCallback(event);
					break;
				}
				case GLFW_RELEASE:
				{
					KeyReleasedEvent event((KeyCode)key);
					data.EventCallback(event);
					break;
				}
				case GLFW_REPEAT:
				{
					KeyPressedEvent event((KeyCode)key, true);
					data.EventCallback(event);
					break;
				}
			}
		});

		glfwSetCharCallback(m_Window, [](GLFWwindow* window, unsigned int codepoint)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
			if (!data.EventCallback)
				return;

			KeyTypedEvent event((uint32_t)codepoint);
			data.EventCallback(event);
		});

		glfwSetMouseButtonCallback(m_Window, [](GLFWwindow* window, int button, int action, int mods)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
			if (!data.EventCallback || button < 0)
				return;

			switch (action)
			{
				case GLFW_PRESS:
				{
					MouseButtonPressedEvent event((MouseCode)button);
					data.EventCallback(event);
					break;
				}
				case GLFW_RELEASE:
				{
					MouseButtonReleasedEvent event((MouseCode)button);
					data.EventCallback(event);
					break;
				}
			}
		});

		glfwSetScrollCallback(m_Window, [](GLFWwindow* window, double xOffset, double yOffset)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
			if (!data.EventCallback)
				return;

			MouseScrolledEvent event((float)xOffset, (float)yOffset);
			data.EventCallback(event);
		});

		glfwSetCursorPosCallback(m_Window, [](GLFWwindow* window, double xPos, double yPos)
		{
			WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
			if (!data.EventCallback)
				return;

			// GLFW reports screen coordinates; the engine works in pixels.
			MouseMovedEvent event((float)xPos * data.PixelScaleX, (float)yPos * data.PixelScaleY);
			data.EventCallback(event);
		});

		if (props.Fullscreen)
			SetFullscreen(true);

		return true;
	}

	void GlfwWindow::Shutdown()
	{
		ST_PROFILE_FUNCTION();

		if (!m_Window)
			return;

		for (GLFWcursor*& cursor : m_Cursors)
		{
			if (cursor)
				glfwDestroyCursor(cursor);
			cursor = nullptr;
		}

		glfwDestroyWindow(m_Window);
		m_Window = nullptr;
		--s_GLFWWindowCount;

		if (s_GLFWWindowCount == 0)
		{
			glfwTerminate();
		}
	}

	void GlfwWindow::OnUpdate()
	{
		ST_PROFILE_FUNCTION();

		glfwPollEvents();
		PollGamepads();
	}

	void GlfwWindow::SetSize(uint32_t width, uint32_t height)
	{
		if (!m_Window || m_Data.Fullscreen || width == 0 || height == 0)
			return;

		// GLFW sizes windows in screen coordinates, which are larger than pixels on high-DPI displays.
		const int windowWidth = std::max(1, (int)std::lround((float)width / m_Data.PixelScaleX));
		const int windowHeight = std::max(1, (int)std::lround((float)height / m_Data.PixelScaleY));
		glfwSetWindowSize(m_Window, windowWidth, windowHeight);
	}

	void GlfwWindow::SetTitle(const std::string& title)
	{
		m_Data.Title = title;
		if (m_Window)
			glfwSetWindowTitle(m_Window, title.c_str());
	}

	void GlfwWindow::SetFullscreen(bool fullscreen)
	{
		if (!m_Window || m_Data.Fullscreen == fullscreen)
			return;

		if (fullscreen)
		{
			GLFWmonitor* monitor = glfwGetPrimaryMonitor();
			const GLFWvidmode* mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
			if (!mode)
			{
				ST_CORE_WARN("Cannot enter fullscreen: no monitor video mode available");
				return;
			}

			// Wayland gives programs no position of their windows, and GLFW reports asking for
			// one as an error. The compositor places the window when it comes back.
			if (glfwGetPlatform() != GLFW_PLATFORM_WAYLAND)
				glfwGetWindowPos(m_Window, &m_Data.WindowedX, &m_Data.WindowedY);
			glfwGetWindowSize(m_Window, &m_Data.WindowedWidth, &m_Data.WindowedHeight);
			glfwSetWindowMonitor(m_Window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
		}
		else
		{
			glfwSetWindowMonitor(m_Window, nullptr, m_Data.WindowedX, m_Data.WindowedY, m_Data.WindowedWidth, m_Data.WindowedHeight, GLFW_DONT_CARE);
		}

		m_Data.Fullscreen = fullscreen;
	}

	void GlfwWindow::SetCursorMode(CursorMode mode)
	{
		// GLFW puts a cursor that it lets go of back where it was locked, and reports that as
		// a move, whose distance the mouse never went.
		if (m_Data.Cursor == CursorMode::Locked && mode != CursorMode::Locked)
			Input::RestartMousePosition();

		m_Data.Cursor = mode;
		if (!m_Window)
			return;

		switch (mode)
		{
			case CursorMode::Normal: glfwSetInputMode(m_Window, GLFW_CURSOR, GLFW_CURSOR_NORMAL); break;
			case CursorMode::Hidden: glfwSetInputMode(m_Window, GLFW_CURSOR, GLFW_CURSOR_HIDDEN); break;
			case CursorMode::Locked: glfwSetInputMode(m_Window, GLFW_CURSOR, GLFW_CURSOR_DISABLED); break;
		}
	}

	void GlfwWindow::SetCursorShape(CursorShape shape)
	{
		if (shape == m_CursorShape)
			return;

		m_CursorShape = shape;

		GLFWcursor*& cursor = m_Cursors[(size_t)shape];
		if (!cursor && shape != CursorShape::Arrow)
		{
			s_ExpectedGLFWError = GLFW_CURSOR_UNAVAILABLE;
			cursor = glfwCreateStandardCursor(ToGlfwCursorShape(shape));
			s_ExpectedGLFWError = GLFW_NO_ERROR;
		}

		glfwSetCursor(m_Window, cursor);
	}

	std::string GlfwWindow::GetClipboardText() const
	{
		s_ExpectedGLFWError = GLFW_FORMAT_UNAVAILABLE;
		const char* text = glfwGetClipboardString(m_Window);
		s_ExpectedGLFWError = GLFW_NO_ERROR;

		return text ? std::string(text) : std::string();
	}

	void GlfwWindow::SetClipboardText(const std::string& text)
	{
		glfwSetClipboardString(m_Window, text.c_str());
	}

	float GlfwWindow::GetContentScale() const
	{
		float scaleX = 1.0f, scaleY = 1.0f;
		glfwGetWindowContentScale(m_Window, &scaleX, &scaleY);
		return scaleX > 0.0f ? scaleX : 1.0f;
	}

	void GlfwWindow::PollGamepads()
	{
		std::vector<int> devices;
		for (int joystick = GLFW_JOYSTICK_1; joystick <= GLFW_JOYSTICK_LAST; joystick++)
		{
			// Joysticks that GLFW has no gamepad mapping for take no number of a gamepad.
			if (glfwJoystickIsGamepad(joystick))
				devices.push_back(joystick);
		}
		m_GamepadSlots.Update(devices);

		for (int gamepad = 0; gamepad < Gamepad::MaxGamepads; gamepad++)
		{
			const int joystick = m_GamepadSlots.GetDevice(gamepad);

			GamepadState state;
			GLFWgamepadstate glfwState;
			if (joystick != GamepadSlots::NoDevice && glfwGetGamepadState(joystick, &glfwState))
			{
				state.Connected = true;
				if (const char* name = glfwGetGamepadName(joystick))
					state.Name = name;
				for (int button = 0; button < Gamepad::ButtonCount; button++)
					state.Buttons[button] = glfwState.buttons[button] == GLFW_PRESS;
				for (int axis = 0; axis < Gamepad::AxisCount; axis++)
					state.Axes[axis] = glfwState.axes[axis];
			}

			Input::SetGamepadState(gamepad, state);
		}
	}

}
