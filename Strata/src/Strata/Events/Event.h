#pragma once

#include "Strata/Core/Base.h"

#include <functional>
#include <ostream>
#include <string>

namespace Strata {

	// Events in Strata are blocking: when an event occurs it is dispatched immediately and
	// must be dealt with right then and there. Input state derived from events is exposed
	// through the Input class, which is what gameplay code should normally use.

	/// The concrete class of an event. Every event class names its own with EVENT_CLASS_TYPE.
	enum class EventType
	{
		None = 0,
		WindowClose, WindowResize, WindowFocus, WindowLostFocus, WindowMoved, WindowDrop,
		KeyPressed, KeyReleased, KeyTyped,
		MouseButtonPressed, MouseButtonReleased, MouseMoved, MouseScrolled
	};

	/// Bits that group events. An event can be in several categories at once.
	enum EventCategory
	{
		None = 0,
		EventCategoryApplication    = BIT(0),
		EventCategoryInput          = BIT(1),
		EventCategoryKeyboard       = BIT(2),
		EventCategoryMouse          = BIT(3),
		EventCategoryMouseButton    = BIT(4)
	};

#define EVENT_CLASS_TYPE(type) static EventType GetStaticType() { return EventType::type; }\
								virtual EventType GetEventType() const override { return GetStaticType(); }\
								virtual const char* GetName() const override { return #type; }

#define EVENT_CLASS_CATEGORY(category) virtual int GetCategoryFlags() const override { return category; }

	/// Base class of every window and input event.
	class Event
	{
	public:
		virtual ~Event() = default;

		/// Set by a handler to stop the event from propagating to lower layers.
		bool Handled = false;

		/// The type of the concrete class, which EventDispatcher compares with that of a handler.
		virtual EventType GetEventType() const = 0;
		/// The name of the type, such as "KeyPressed", for messages.
		virtual const char* GetName() const = 0;
		/// The bits of EventCategory that the event has, combined.
		virtual int GetCategoryFlags() const = 0;
		/// A description for messages: the name, followed by the values of events that have any.
		virtual std::string ToString() const { return GetName(); }

		/// Whether the event has the bit @p category among its category flags.
		bool IsInCategory(EventCategory category) const
		{
			return GetCategoryFlags() & category;
		}
	};

	/// Routes an event to a handler based on its concrete type.
	class EventDispatcher
	{
	public:
		/// Prepares to dispatch @p event, which has to outlive the dispatcher.
		EventDispatcher(Event& event)
			: m_Event(event)
		{
		}

		/// Invokes @p func if the event is a @p T. The handler returns true to mark it handled.
		template<typename T, typename F>
		bool Dispatch(const F& func)
		{
			if (m_Event.GetEventType() == T::GetStaticType())
			{
				m_Event.Handled |= func(static_cast<T&>(m_Event));
				return true;
			}
			return false;
		}
	private:
		Event& m_Event;
	};

	inline std::ostream& operator<<(std::ostream& os, const Event& e)
	{
		return os << e.ToString();
	}

}
