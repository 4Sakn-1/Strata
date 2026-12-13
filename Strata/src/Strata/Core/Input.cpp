#include "stpch.h"
#include "Strata/Core/Input.h"

#include "Strata/Core/Assert.h"
#include "Strata/Events/ApplicationEvent.h"
#include "Strata/Events/KeyEvent.h"
#include "Strata/Events/MouseEvent.h"

#include "Strata/Utils/Utf8.h"

#include <bitset>
#include <optional>

namespace Strata {

	namespace {

		struct ButtonStates
		{
			std::array<bool, Gamepad::ButtonCount> JustPressed = {};
			std::array<bool, Gamepad::ButtonCount> JustReleased = {};
		};

		struct InputData
		{
			std::bitset<Key::Count> Keys;
			std::bitset<Key::Count> KeysJustPressed;
			std::bitset<Key::Count> KeysJustReleased;
			// Keys that are down for something other than the keyboard (SetKeyHeld), and those
			// of them that went down and up in this frame.
			std::bitset<Key::Count> HeldKeys;
			std::bitset<Key::Count> HeldKeysJustPressed;
			std::bitset<Key::Count> HeldKeysJustReleased;

			std::bitset<Mouse::Count> MouseButtons;
			std::bitset<Mouse::Count> MouseButtonsJustPressed;
			std::bitset<Mouse::Count> MouseButtonsJustReleased;
			std::bitset<Mouse::Count> HeldMouseButtons;
			std::bitset<Mouse::Count> HeldMouseButtonsJustPressed;
			std::bitset<Mouse::Count> HeldMouseButtonsJustReleased;

			glm::vec2 MousePosition = { 0.0f, 0.0f }; // window space
			glm::vec2 MouseDelta = { 0.0f, 0.0f };    // window space
			glm::vec2 MouseScroll = { 0.0f, 0.0f };
			bool HasMousePosition = false;

			glm::vec2 MouseOffset = { 0.0f, 0.0f };
			glm::vec2 MouseScale = { 1.0f, 1.0f };

			std::string TypedText;

			// What the devices of the gamepads report (SetGamepadState), what is held in place
			// of them (SetGamepadHeld), and what went down and up in this frame, of what the
			// gamepads report and of what is held.
			std::array<GamepadState, Gamepad::MaxGamepads> Gamepads;
			std::array<std::optional<GamepadState>, Gamepad::MaxGamepads> HeldGamepads;
			std::array<ButtonStates, Gamepad::MaxGamepads> GamepadTransitions;
			std::array<ButtonStates, Gamepad::MaxGamepads> HeldGamepadTransitions;
			float GamepadDeadZone = Gamepad::DefaultDeadZone;

			bool Enabled = true;
			bool HeldInputHeard = false;
		};

		InputData s_Data;

		// Whether the queries report @p code: as @p all has it while Input is enabled, and
		// otherwise as @p held has it while what is held is heard.
		template<size_t Count>
		bool IsReported(const std::bitset<Count>& all, const std::bitset<Count>& held, size_t code)
		{
			if (code >= Count)
				return false;
			return s_Data.Enabled ? all[code] : s_Data.HeldInputHeard && held[code];
		}

		bool IsValidGamepad(int gamepad)
		{
			return gamepad >= 0 && gamepad < Gamepad::MaxGamepads;
		}

		// The state that @p gamepad reports: what is held in place of its device, or else what
		// the device reports.
		const GamepadState& GetReportedGamepad(int gamepad)
		{
			const std::optional<GamepadState>& held = s_Data.HeldGamepads[gamepad];
			return held ? *held : s_Data.Gamepads[gamepad];
		}

		// The state of @p gamepad that the queries report: the one that it reports while Input
		// is enabled, and otherwise what is held in its place while what is held is heard.
		// Null when they report nothing.
		const GamepadState* GetHeardGamepad(int gamepad)
		{
			if (s_Data.Enabled)
				return &GetReportedGamepad(gamepad);
			const std::optional<GamepadState>& held = s_Data.HeldGamepads[gamepad];
			return s_Data.HeldInputHeard && held ? &*held : nullptr;
		}

		// What went down and up on @p gamepad in this frame as the queries report it, like
		// GetHeardGamepad: what is held is heard going up as well.
		const ButtonStates* GetHeardTransitions(int gamepad)
		{
			if (s_Data.Enabled)
				return &s_Data.GamepadTransitions[gamepad];
			return s_Data.HeldInputHeard ? &s_Data.HeldGamepadTransitions[gamepad] : nullptr;
		}

		// Whether @p button is down in @p state, which it is only on a gamepad that is connected.
		bool IsDown(const GamepadState& state, size_t button)
		{
			return state.Connected && state.Buttons[button];
		}

		// Adds to @p transitions the buttons that go down and up from @p before to @p after.
		void AddTransitions(ButtonStates& transitions, const GamepadState& before, const GamepadState& after)
		{
			for (size_t button = 0; button < Gamepad::ButtonCount; button++)
			{
				const bool wasDown = IsDown(before, button);
				const bool isDown = IsDown(after, button);
				if (isDown && !wasDown)
					transitions.JustPressed[button] = true;
				else if (!isDown && wasDown)
					transitions.JustReleased[button] = true;
			}
		}

		// Lets go of what the devices hold down, as after a loss of focus. What something else
		// holds stays down.
		void ReleaseEverything()
		{
			const std::bitset<Key::Count> keys = s_Data.Keys & ~s_Data.HeldKeys;
			s_Data.KeysJustReleased |= keys;
			s_Data.Keys &= s_Data.HeldKeys;

			const std::bitset<Mouse::Count> buttons = s_Data.MouseButtons & ~s_Data.HeldMouseButtons;
			s_Data.MouseButtonsJustReleased |= buttons;
			s_Data.MouseButtons &= s_Data.HeldMouseButtons;
		}

		// Presses or lets go of @p code in @p down, which counts as for events.
		template<size_t Count>
		void SetDown(std::bitset<Count>& down, std::bitset<Count>& justPressed, std::bitset<Count>& justReleased, size_t code, bool pressed)
		{
			if (pressed && !down[code])
				justPressed[code] = true;
			if (!pressed && down[code])
				justReleased[code] = true;
			down[code] = pressed;
		}

	}

	bool Input::IsKeyPressed(KeyCode key)
	{
		return IsReported(s_Data.Keys, s_Data.HeldKeys, key);
	}

	bool Input::IsKeyJustPressed(KeyCode key)
	{
		return IsReported(s_Data.KeysJustPressed, s_Data.HeldKeysJustPressed, key);
	}

	bool Input::IsKeyJustReleased(KeyCode key)
	{
		return IsReported(s_Data.KeysJustReleased, s_Data.HeldKeysJustReleased, key);
	}

	bool Input::IsMouseButtonPressed(MouseCode button)
	{
		return IsReported(s_Data.MouseButtons, s_Data.HeldMouseButtons, button);
	}

	bool Input::IsMouseButtonJustPressed(MouseCode button)
	{
		return IsReported(s_Data.MouseButtonsJustPressed, s_Data.HeldMouseButtonsJustPressed, button);
	}

	bool Input::IsMouseButtonJustReleased(MouseCode button)
	{
		return IsReported(s_Data.MouseButtonsJustReleased, s_Data.HeldMouseButtonsJustReleased, button);
	}

	glm::vec2 Input::GetMousePosition()
	{
		return (s_Data.MousePosition - s_Data.MouseOffset) * s_Data.MouseScale;
	}

	float Input::GetMouseX()
	{
		return GetMousePosition().x;
	}

	float Input::GetMouseY()
	{
		return GetMousePosition().y;
	}

	glm::vec2 Input::GetMouseDelta()
	{
		if (!s_Data.Enabled)
			return { 0.0f, 0.0f };

		return s_Data.MouseDelta * s_Data.MouseScale;
	}

	glm::vec2 Input::GetMouseScroll()
	{
		if (!s_Data.Enabled)
			return { 0.0f, 0.0f };

		return s_Data.MouseScroll;
	}

	const std::string& Input::GetTypedText()
	{
		static const std::string s_Empty;
		return s_Data.Enabled ? s_Data.TypedText : s_Empty;
	}

	bool Input::IsGamepadConnected(int gamepad)
	{
		return IsValidGamepad(gamepad) && GetReportedGamepad(gamepad).Connected;
	}

	std::string Input::GetGamepadName(int gamepad)
	{
		if (!IsGamepadConnected(gamepad))
			return std::string();
		return GetReportedGamepad(gamepad).Name;
	}

	bool Input::IsGamepadButtonPressed(GamepadButtonCode button, int gamepad)
	{
		if (!IsValidGamepad(gamepad) || button >= Gamepad::ButtonCount)
			return false;

		const GamepadState* state = GetHeardGamepad(gamepad);
		return state && IsDown(*state, button);
	}

	bool Input::IsGamepadButtonJustPressed(GamepadButtonCode button, int gamepad)
	{
		if (!IsValidGamepad(gamepad) || button >= Gamepad::ButtonCount)
			return false;

		const ButtonStates* transitions = GetHeardTransitions(gamepad);
		return transitions && transitions->JustPressed[button];
	}

	bool Input::IsGamepadButtonJustReleased(GamepadButtonCode button, int gamepad)
	{
		if (!IsValidGamepad(gamepad) || button >= Gamepad::ButtonCount)
			return false;

		const ButtonStates* transitions = GetHeardTransitions(gamepad);
		return transitions && transitions->JustReleased[button];
	}

	float Input::GetGamepadAxis(GamepadAxisCode axis, int gamepad)
	{
		if (!IsValidGamepad(gamepad) || axis >= Gamepad::AxisCount)
			return 0.0f;

		const bool isTrigger = axis == Gamepad::AxisLeftTrigger || axis == Gamepad::AxisRightTrigger;
		const GamepadState* state = GetHeardGamepad(gamepad);
		if (!state || !state->Connected)
			return isTrigger ? -1.0f : 0.0f;

		if (isTrigger)
			return glm::clamp(state->Axes[axis], -1.0f, 1.0f);

		// The dead zone is a circle around the middle of the stick, and the stick reports how far
		// it is from there to the rim, which keeps its direction.
		const bool isX = axis == Gamepad::AxisLeftX || axis == Gamepad::AxisRightX;
		const GamepadAxisCode first = isX ? axis : (GamepadAxisCode)(axis - 1);
		const glm::vec2 stick(state->Axes[first], state->Axes[first + 1]);
		const float distance = glm::length(stick);
		if (!(distance >= s_Data.GamepadDeadZone) || distance == 0.0f)
			return 0.0f;

		const float reach = glm::min((distance - s_Data.GamepadDeadZone) / (1.0f - s_Data.GamepadDeadZone), 1.0f);
		const float value = (isX ? stick.x : stick.y) / distance * reach;
		return glm::clamp(value, -1.0f, 1.0f);
	}

	void Input::OnEvent(Event& e)
	{
		switch (e.GetEventType())
		{
			case EventType::KeyPressed:
			{
				const KeyPressedEvent& event = static_cast<KeyPressedEvent&>(e);
				const KeyCode key = event.GetKeyCode();
				if (key >= Key::Count)
					break;

				// Operating system key repeat must not look like a fresh press.
				if (!s_Data.Keys[key])
					s_Data.KeysJustPressed[key] = true;
				s_Data.Keys[key] = true;
				break;
			}
			case EventType::KeyReleased:
			{
				const KeyCode key = static_cast<KeyReleasedEvent&>(e).GetKeyCode();
				if (key >= Key::Count)
					break;

				if (s_Data.Keys[key])
					s_Data.KeysJustReleased[key] = true;
				s_Data.Keys[key] = false;
				SetDown(s_Data.HeldKeys, s_Data.HeldKeysJustPressed, s_Data.HeldKeysJustReleased, key, false);
				break;
			}
			case EventType::KeyTyped:
			{
				Utf8::Append(s_Data.TypedText, static_cast<KeyTypedEvent&>(e).GetCodepoint());
				break;
			}
			case EventType::MouseButtonPressed:
			{
				const MouseCode button = static_cast<MouseButtonPressedEvent&>(e).GetMouseButton();
				if (button >= Mouse::Count)
					break;

				if (!s_Data.MouseButtons[button])
					s_Data.MouseButtonsJustPressed[button] = true;
				s_Data.MouseButtons[button] = true;
				break;
			}
			case EventType::MouseButtonReleased:
			{
				const MouseCode button = static_cast<MouseButtonReleasedEvent&>(e).GetMouseButton();
				if (button >= Mouse::Count)
					break;

				if (s_Data.MouseButtons[button])
					s_Data.MouseButtonsJustReleased[button] = true;
				s_Data.MouseButtons[button] = false;
				SetDown(s_Data.HeldMouseButtons, s_Data.HeldMouseButtonsJustPressed, s_Data.HeldMouseButtonsJustReleased, button, false);
				break;
			}
			case EventType::MouseMoved:
			{
				const MouseMovedEvent& event = static_cast<MouseMovedEvent&>(e);
				const glm::vec2 position = { event.GetX(), event.GetY() };

				// The first position only establishes a reference; it is not a movement.
				if (s_Data.HasMousePosition)
					s_Data.MouseDelta += position - s_Data.MousePosition;
				s_Data.MousePosition = position;
				s_Data.HasMousePosition = true;
				break;
			}
			case EventType::MouseScrolled:
			{
				const MouseScrolledEvent& event = static_cast<MouseScrolledEvent&>(e);
				s_Data.MouseScroll += glm::vec2(event.GetXOffset(), event.GetYOffset());
				break;
			}
			case EventType::WindowLostFocus:
			{
				// Key-up events are not delivered to an unfocused window; avoid stuck keys. Keys
				// that something else holds go up when it lets go of them.
				ReleaseEverything();
				break;
			}
			case EventType::None:
			case EventType::WindowClose:
			case EventType::WindowResize:
			case EventType::WindowFocus:
			case EventType::WindowMoved:
			case EventType::WindowDrop:
				break;
		}
	}

	void Input::SetGamepadState(int gamepad, const GamepadState& state)
	{
		if (!IsValidGamepad(gamepad))
			return;

		// What is held in place of the device keeps the gamepad as it is.
		if (!s_Data.HeldGamepads[gamepad])
			AddTransitions(s_Data.GamepadTransitions[gamepad], s_Data.Gamepads[gamepad], state);
		s_Data.Gamepads[gamepad] = state;
	}

	void Input::SetGamepadHeld(int gamepad, const std::optional<GamepadState>& state)
	{
		ST_CORE_VERIFY(IsValidGamepad(gamepad), "Input::SetGamepadHeld takes gamepads from 0 to {0}, not {1}", Gamepad::MaxGamepads - 1, gamepad);

		const GamepadState reported = GetReportedGamepad(gamepad);
		const GamepadState held = s_Data.HeldGamepads[gamepad].value_or(GamepadState());
		s_Data.HeldGamepads[gamepad] = state;
		AddTransitions(s_Data.GamepadTransitions[gamepad], reported, GetReportedGamepad(gamepad));
		AddTransitions(s_Data.HeldGamepadTransitions[gamepad], held, state.value_or(GamepadState()));
	}

	void Input::TransitionFrame()
	{
		s_Data.KeysJustPressed.reset();
		s_Data.KeysJustReleased.reset();
		s_Data.HeldKeysJustPressed.reset();
		s_Data.HeldKeysJustReleased.reset();
		s_Data.MouseButtonsJustPressed.reset();
		s_Data.MouseButtonsJustReleased.reset();
		s_Data.HeldMouseButtonsJustPressed.reset();
		s_Data.HeldMouseButtonsJustReleased.reset();
		s_Data.MouseDelta = { 0.0f, 0.0f };
		s_Data.MouseScroll = { 0.0f, 0.0f };
		s_Data.TypedText.clear();

		for (ButtonStates& transitions : s_Data.GamepadTransitions)
			transitions = ButtonStates();
		for (ButtonStates& transitions : s_Data.HeldGamepadTransitions)
			transitions = ButtonStates();
	}

	void Input::SetKeyHeld(KeyCode key, bool held)
	{
		ST_CORE_VERIFY(key < Key::Count, "Input::SetKeyHeld takes keys below Key::Count, not {0}", key);
		SetDown(s_Data.Keys, s_Data.KeysJustPressed, s_Data.KeysJustReleased, key, held);
		SetDown(s_Data.HeldKeys, s_Data.HeldKeysJustPressed, s_Data.HeldKeysJustReleased, key, held);
	}

	void Input::SetMouseButtonHeld(MouseCode button, bool held)
	{
		ST_CORE_VERIFY(button < Mouse::Count, "Input::SetMouseButtonHeld takes buttons below Mouse::Count, not {0}", button);
		SetDown(s_Data.MouseButtons, s_Data.MouseButtonsJustPressed, s_Data.MouseButtonsJustReleased, button, held);
		SetDown(s_Data.HeldMouseButtons, s_Data.HeldMouseButtonsJustPressed, s_Data.HeldMouseButtonsJustReleased, button, held);
	}

	void Input::RestartMousePosition()
	{
		s_Data.HasMousePosition = false;
	}

	void Input::Reset()
	{
		const glm::vec2 offset = s_Data.MouseOffset;
		const glm::vec2 scale = s_Data.MouseScale;
		const float deadZone = s_Data.GamepadDeadZone;

		s_Data = InputData();
		s_Data.MouseOffset = offset;
		s_Data.MouseScale = scale;
		s_Data.GamepadDeadZone = deadZone;
	}

	void Input::SetMouseTransform(const glm::vec2& offset, const glm::vec2& scale)
	{
		s_Data.MouseOffset = offset;
		s_Data.MouseScale = scale;
	}

	void Input::SetMouseTransformKeepingPosition(const glm::vec2& offset, const glm::vec2& scale)
	{
		ST_CORE_VERIFY(scale.x != 0.0f && scale.y != 0.0f, "Input::SetMouseTransformKeepingPosition takes a scale without zeros, not ({0}, {1})", scale.x, scale.y);

		// A cursor that has not moved yet keeps no position for its first move to start from.
		const glm::vec2 position = GetMousePosition();
		SetMouseTransform(offset, scale);
		s_Data.MousePosition = position / scale + offset;
	}

	void Input::SetEnabled(bool enabled)
	{
		s_Data.Enabled = enabled;
	}

	bool Input::IsEnabled()
	{
		return s_Data.Enabled;
	}

	void Input::SetHeldInputHeard(bool heard)
	{
		s_Data.HeldInputHeard = heard;
	}

	bool Input::IsHeldInputHeard()
	{
		return s_Data.HeldInputHeard;
	}

	void Input::SetGamepadDeadZone(float deadZone)
	{
		s_Data.GamepadDeadZone = glm::clamp(deadZone, 0.0f, 0.95f);
	}

}
