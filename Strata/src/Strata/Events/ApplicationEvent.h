#pragma once

#include "Strata/Events/Event.h"

#include <filesystem>
#include <sstream>
#include <utility>
#include <vector>

namespace Strata {

	/// The drawable area of the window changed size. Dimensions are in pixels.
	class WindowResizeEvent : public Event
	{
	public:
		/// A new size of @p width by @p height pixels.
		WindowResizeEvent(unsigned int width, unsigned int height)
			: m_Width(width), m_Height(height) {}

		/// The new width in pixels; 0 while the window is minimized.
		unsigned int GetWidth() const { return m_Width; }
		/// The new height in pixels; 0 while the window is minimized.
		unsigned int GetHeight() const { return m_Height; }

		std::string ToString() const override
		{
			std::stringstream ss;
			ss << "WindowResizeEvent: " << m_Width << ", " << m_Height;
			return ss.str();
		}

		EVENT_CLASS_TYPE(WindowResize)
		EVENT_CLASS_CATEGORY(EventCategoryApplication)
	private:
		unsigned int m_Width, m_Height;
	};

	/// The user asked to close the window.
	class WindowCloseEvent : public Event
	{
	public:
		WindowCloseEvent() = default;

		EVENT_CLASS_TYPE(WindowClose)
		EVENT_CLASS_CATEGORY(EventCategoryApplication)
	};

	/// Files or directories of the computer were dropped on the window, such as from the file
	/// manager of the system.
	class WindowDropEvent : public Event
	{
	public:
		/// A drop of @p paths, which arrived together.
		explicit WindowDropEvent(std::vector<std::filesystem::path> paths)
			: m_Paths(std::move(paths)) {}

		/// The files and directories that were dropped, in the order the system gave them.
		const std::vector<std::filesystem::path>& GetPaths() const { return m_Paths; }

		std::string ToString() const override
		{
			std::stringstream ss;
			ss << "WindowDropEvent: " << m_Paths.size() << " paths";
			return ss.str();
		}

		EVENT_CLASS_TYPE(WindowDrop)
		EVENT_CLASS_CATEGORY(EventCategoryApplication)
	private:
		std::vector<std::filesystem::path> m_Paths;
	};

	/// The window gained input focus.
	class WindowFocusEvent : public Event
	{
	public:
		WindowFocusEvent() = default;

		EVENT_CLASS_TYPE(WindowFocus)
		EVENT_CLASS_CATEGORY(EventCategoryApplication)
	};

	/// The window lost input focus.
	class WindowLostFocusEvent : public Event
	{
	public:
		WindowLostFocusEvent() = default;

		EVENT_CLASS_TYPE(WindowLostFocus)
		EVENT_CLASS_CATEGORY(EventCategoryApplication)
	};

}
