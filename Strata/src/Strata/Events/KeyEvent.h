#pragma once

#include "Strata/Events/Event.h"
#include "Strata/Core/KeyCodes.h"

#include <sstream>

namespace Strata {

	/// Base class of keyboard events that refer to a physical key.
	class KeyEvent : public Event
	{
	public:
		/// The physical key, named as on a US layout whatever the layout of the keyboard.
		KeyCode GetKeyCode() const { return m_KeyCode; }

		EVENT_CLASS_CATEGORY(EventCategoryKeyboard | EventCategoryInput)
	protected:
		/// For the derived events, about the key @p keycode.
		KeyEvent(const KeyCode keycode)
			: m_KeyCode(keycode) {}

		KeyCode m_KeyCode;
	};

	/// A key went down, or is being auto-repeated by the operating system.
	class KeyPressedEvent : public KeyEvent
	{
	public:
		/// A press of @p keycode, or with @p isRepeat a repetition of it while it is held.
		KeyPressedEvent(const KeyCode keycode, bool isRepeat = false)
			: KeyEvent(keycode), m_IsRepeat(isRepeat) {}

		/// True when the system repeats the press of a key that is held, rather than the key going
		/// down.
		bool IsRepeat() const { return m_IsRepeat; }

		std::string ToString() const override
		{
			std::stringstream ss;
			ss << "KeyPressedEvent: " << m_KeyCode << " (repeat = " << m_IsRepeat << ")";
			return ss.str();
		}

		EVENT_CLASS_TYPE(KeyPressed)
	private:
		bool m_IsRepeat;
	};

	/// A key was released.
	class KeyReleasedEvent : public KeyEvent
	{
	public:
		/// A release of @p keycode.
		KeyReleasedEvent(const KeyCode keycode)
			: KeyEvent(keycode) {}

		std::string ToString() const override
		{
			std::stringstream ss;
			ss << "KeyReleasedEvent: " << m_KeyCode;
			return ss.str();
		}

		EVENT_CLASS_TYPE(KeyReleased)
	};

	/// Text input: a Unicode code point produced by the keyboard layout.
	class KeyTypedEvent : public Event
	{
	public:
		/// Text input of the character @p codepoint.
		KeyTypedEvent(const uint32_t codepoint)
			: m_Codepoint(codepoint) {}

		/// The Unicode code point of the typed character, which Input::GetTypedText gives as UTF-8.
		uint32_t GetCodepoint() const { return m_Codepoint; }

		std::string ToString() const override
		{
			std::stringstream ss;
			ss << "KeyTypedEvent: " << m_Codepoint;
			return ss.str();
		}

		EVENT_CLASS_TYPE(KeyTyped)
		EVENT_CLASS_CATEGORY(EventCategoryKeyboard | EventCategoryInput)
	private:
		uint32_t m_Codepoint;
	};

}
