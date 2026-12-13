#include "stpch.h"
#include "Strata/Core/Window.h"

#include "Platform/GLFW/GlfwWindow.h"

namespace Strata {

	Scope<Window> Window::Create(const WindowProps& props)
	{
		// GLFW backs the window on every supported desktop platform.
		Scope<GlfwWindow> window = CreateScope<GlfwWindow>();
		if (!window->Init(props))
			return nullptr;

		return window;
	}

}
