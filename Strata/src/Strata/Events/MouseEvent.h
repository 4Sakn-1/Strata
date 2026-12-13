#pragma once

#include "Strata/Events/Event.h"
#include "Strata/Core/MouseCodes.h"

#include <sstream>

namespace Strata {

	/// The cursor moved. Coordinates are in pixels relative to the window's top-left corner.
	class MouseMovedEvent : public Event
	{
	public:
		/// A move to @p x and @p y, in pixels of the window.
		MouseMovedEvent(const float x, const float y)
			: m_MouseX(x), m_MouseY(y) {}

		/// The distance from the left edge of the window, in pixels.
		float GetX() const { return m_MouseX; }
		/// The distance from the top edge of the window, in pixels.
		float GetY() const { return m_MouseY; }

		std::string ToString() const override
		{
			std::stringstream ss;
			ss << "MouseMovedEvent: " << m_MouseX << ", " << m_MouseY;
			return ss.str();
		}

		EVENT_CLASS_TYPE(MouseMoved)
		EVENT_CLASS_CATEGORY(EventCategoryMouse | EventCategoryInput)
	private:
		float m_MouseX, m_MouseY;
	};

	/// The scroll wheel or trackpad was used.
	class MouseScrolledEvent : public Event
	{
	public:
		/// A scroll by @p xOffset and @p yOffset.
		MouseScrolledEvent(const float xOffset, const float yOffset)
			: m_XOffset(xOffset), m_YOffset(yOffset) {}

		/// Horizontal scrolling, in the steps the system reports.
		float GetXOffset() const { return m_XOffset; }
		/// Vertical scrolling, positive upwards: a notch of a wheel is a step of 1.
		float GetYOffset() const { return m_YOffset; }

		std::string ToString() const override
		{
			std::stringstream ss;
			ss << "MouseScrolledEvent: " << GetXOffset() << ", " << GetYOffset();
			return ss.str();
		}

		EVENT_CLASS_TYPE(MouseScrolled)
		EVENT_CLASS_CATEGORY(EventCategoryMouse | EventCategoryInput)
	private:
		float m_XOffset, m_YOffset;
	};

	/// Base class of mouse button events.
	class MouseButtonEvent : public Event
	{
	public:
		/// The button that went down or up.
		MouseCode GetMouseButton() const { return m_Button; }

		EVENT_CLASS_CATEGORY(EventCategoryMouse | EventCategoryInput | EventCategoryMouseButton)
	protected:
		/// For the derived events, about @p button.
		MouseButtonEvent(const MouseCode button)
			: m_Button(button) {}

		MouseCode m_Button;
	};

	/// A mouse button went down.
	class MouseButtonPressedEvent : public MouseButtonEvent
	{
	public:
		/// A press of @p button.
		MouseButtonPressedEvent(const MouseCode button)
			: MouseButtonEvent(button) {}

		std::string ToString() const override
		{
			std::stringstream ss;
			ss << "MouseButtonPressedEvent: " << m_Button;
			return ss.str();
		}

		EVENT_CLASS_TYPE(MouseButtonPressed)
	};

	/// A mouse button was released.
	class MouseButtonReleasedEvent : public MouseButtonEvent
	{
	public:
		/// A release of @p button.
		MouseButtonReleasedEvent(const MouseCode button)
			: MouseButtonEvent(button) {}

		std::string ToString() const override
		{
			std::stringstream ss;
			ss << "MouseButtonReleasedEvent: " << m_Button;
			return ss.str();
		}

		EVENT_CLASS_TYPE(MouseButtonReleased)
	};

}
