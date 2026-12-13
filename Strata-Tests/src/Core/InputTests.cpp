#include "Core/InputTestUtils.h"
#include "TestUtils.h"

#include <Strata/Core/Input.h>
#include <Strata/Events/ApplicationEvent.h>
#include <Strata/Events/KeyEvent.h>
#include <Strata/Events/MouseEvent.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <limits>

using namespace Strata;
using namespace Strata::Tests;
using Catch::Matchers::WithinAbs;

TEST_CASE_METHOD(InputFixture, "Input tracks key state across frames", "[core][input]")
{
	CHECK_FALSE(Input::IsKeyPressed(Key::W));

	Send<KeyPressedEvent>(Key::W);
	CHECK(Input::IsKeyPressed(Key::W));
	CHECK(Input::IsKeyJustPressed(Key::W));
	CHECK_FALSE(Input::IsKeyJustReleased(Key::W));
	CHECK_FALSE(Input::IsKeyPressed(Key::S));

	Input::TransitionFrame();
	CHECK(Input::IsKeyPressed(Key::W));
	CHECK_FALSE(Input::IsKeyJustPressed(Key::W));

	// Operating system key repeat is not a new press.
	Send<KeyPressedEvent>(Key::W, true);
	CHECK(Input::IsKeyPressed(Key::W));
	CHECK_FALSE(Input::IsKeyJustPressed(Key::W));

	Send<KeyReleasedEvent>(Key::W);
	CHECK_FALSE(Input::IsKeyPressed(Key::W));
	CHECK(Input::IsKeyJustReleased(Key::W));

	Input::TransitionFrame();
	CHECK_FALSE(Input::IsKeyJustReleased(Key::W));
}

TEST_CASE_METHOD(InputFixture, "Input reports a press and release within one frame", "[core][input]")
{
	Send<KeyPressedEvent>(Key::Space);
	Send<KeyReleasedEvent>(Key::Space);

	CHECK_FALSE(Input::IsKeyPressed(Key::Space));
	CHECK(Input::IsKeyJustPressed(Key::Space));
	CHECK(Input::IsKeyJustReleased(Key::Space));
}

TEST_CASE_METHOD(InputFixture, "Input ignores out-of-range codes", "[core][input]")
{
	Send<KeyPressedEvent>((KeyCode)60000);
	Send<MouseButtonPressedEvent>((MouseCode)200);

	CHECK_FALSE(Input::IsKeyPressed((KeyCode)60000));
	CHECK_FALSE(Input::IsMouseButtonPressed((MouseCode)200));
	CHECK_FALSE(Input::IsGamepadButtonPressed((GamepadButtonCode)99));
	CHECK(Input::GetGamepadAxis((GamepadAxisCode)99) == 0.0f);
	CHECK_FALSE(Input::IsGamepadConnected(-1));
	CHECK_FALSE(Input::IsGamepadConnected(Gamepad::MaxGamepads));

	// A release without a matching press is not a transition.
	Send<KeyReleasedEvent>(Key::A);
	CHECK_FALSE(Input::IsKeyJustReleased(Key::A));
}

TEST_CASE_METHOD(InputFixture, "Input tracks mouse buttons", "[core][input]")
{
	Send<MouseButtonPressedEvent>(Mouse::ButtonLeft);
	CHECK(Input::IsMouseButtonPressed(Mouse::ButtonLeft));
	CHECK(Input::IsMouseButtonJustPressed(Mouse::ButtonLeft));
	CHECK_FALSE(Input::IsMouseButtonPressed(Mouse::ButtonRight));

	Input::TransitionFrame();
	CHECK(Input::IsMouseButtonPressed(Mouse::ButtonLeft));
	CHECK_FALSE(Input::IsMouseButtonJustPressed(Mouse::ButtonLeft));

	Send<MouseButtonReleasedEvent>(Mouse::ButtonLeft);
	CHECK_FALSE(Input::IsMouseButtonPressed(Mouse::ButtonLeft));
	CHECK(Input::IsMouseButtonJustReleased(Mouse::ButtonLeft));
}

TEST_CASE_METHOD(InputFixture, "Input tracks mouse position, delta and scroll", "[core][input]")
{
	// The first position establishes a reference and is not reported as movement.
	Send<MouseMovedEvent>(100.0f, 50.0f);
	CHECK(Input::GetMousePosition() == glm::vec2(100.0f, 50.0f));
	CHECK(Input::GetMouseDelta() == glm::vec2(0.0f, 0.0f));

	Send<MouseMovedEvent>(110.0f, 45.0f);
	Send<MouseMovedEvent>(115.0f, 40.0f);
	CHECK(Input::GetMouseX() == 115.0f);
	CHECK(Input::GetMouseY() == 40.0f);
	CHECK(Input::GetMouseDelta() == glm::vec2(15.0f, -10.0f));

	Send<MouseScrolledEvent>(0.0f, 1.0f);
	Send<MouseScrolledEvent>(0.5f, 2.0f);
	CHECK(Input::GetMouseScroll() == glm::vec2(0.5f, 3.0f));

	Input::TransitionFrame();
	CHECK(Input::GetMousePosition() == glm::vec2(115.0f, 40.0f));
	CHECK(Input::GetMouseDelta() == glm::vec2(0.0f, 0.0f));
	CHECK(Input::GetMouseScroll() == glm::vec2(0.0f, 0.0f));
}

TEST_CASE_METHOD(InputFixture, "Input takes the position after a restart for no movement", "[core][input]")
{
	Send<MouseMovedEvent>(100.0f, 50.0f);
	Send<MouseMovedEvent>(110.0f, 50.0f);
	CHECK(Input::GetMouseDelta() == glm::vec2(10.0f, 0.0f));

	Input::RestartMousePosition();
	CHECK(Input::GetMousePosition() == glm::vec2(110.0f, 50.0f));
	Send<MouseMovedEvent>(900.0f, 700.0f);
	CHECK(Input::GetMousePosition() == glm::vec2(900.0f, 700.0f));
	CHECK(Input::GetMouseDelta() == glm::vec2(10.0f, 0.0f));

	Send<MouseMovedEvent>(905.0f, 690.0f);
	CHECK(Input::GetMouseDelta() == glm::vec2(15.0f, -10.0f));
}

TEST_CASE_METHOD(InputFixture, "Input maps the cursor into viewport space", "[core][input]")
{
	// A 400x300 viewport shown at 800x600 with its corner at (100, 50).
	Input::SetMouseTransform({ 100.0f, 50.0f }, { 0.5f, 0.5f });

	Send<MouseMovedEvent>(100.0f, 50.0f);
	CHECK(Input::GetMousePosition() == glm::vec2(0.0f, 0.0f));

	Send<MouseMovedEvent>(900.0f, 650.0f);
	CHECK(Input::GetMousePosition() == glm::vec2(400.0f, 300.0f));
	CHECK(Input::GetMouseDelta() == glm::vec2(400.0f, 300.0f));
}

TEST_CASE_METHOD(InputFixture, "Input can change the viewport around a cursor that stays where it is in it", "[core][input]")
{
	// A cursor that has not moved yet stays where it is too, and its first move is still no
	// motion.
	Input::SetMouseTransformKeepingPosition({ 30.0f, 40.0f }, { 1.0f, 1.0f });
	CHECK(Input::GetMousePosition() == glm::vec2(0.0f, 0.0f));
	CHECK(Input::GetMouseDelta() == glm::vec2(0.0f, 0.0f));
	Send<MouseMovedEvent>(130.0f, 90.0f);
	CHECK(Input::GetMousePosition() == glm::vec2(100.0f, 50.0f));
	CHECK(Input::GetMouseDelta() == glm::vec2(0.0f, 0.0f));
	Input::TransitionFrame();

	// The cursor stays at (100, 50) of the viewport, and its position in the window moves
	// along without being a motion.
	Input::SetMouseTransformKeepingPosition({ 200.0f, 100.0f }, { 0.5f, 0.5f });
	CHECK(Input::GetMousePosition() == glm::vec2(100.0f, 50.0f));
	CHECK(Input::GetMouseDelta() == glm::vec2(0.0f, 0.0f));
	Input::SetMouseTransform({ 0.0f, 0.0f }, { 1.0f, 1.0f });
	CHECK(Input::GetMousePosition() == glm::vec2(400.0f, 200.0f));

	// Moves after it are motions of the new viewport.
	Input::SetMouseTransform({ 200.0f, 100.0f }, { 0.5f, 0.5f });
	Send<MouseMovedEvent>(410.0f, 200.0f);
	CHECK(Input::GetMousePosition() == glm::vec2(105.0f, 50.0f));
	CHECK(Input::GetMouseDelta() == glm::vec2(5.0f, 0.0f));

	CHECK_THROWS_AS(Input::SetMouseTransformKeepingPosition({ 0.0f, 0.0f }, { 0.0f, 1.0f }), Tests::AssertionException);
	CHECK_THROWS_AS(Input::SetMouseTransformKeepingPosition({ 0.0f, 0.0f }, { 1.0f, 0.0f }), Tests::AssertionException);
}

TEST_CASE_METHOD(InputFixture, "Input collects typed text as UTF-8", "[core][input]")
{
	Send<KeyTypedEvent>((uint32_t)'H');
	Send<KeyTypedEvent>((uint32_t)'i');
	Send<KeyTypedEvent>(0xE9u);     // U+00E9, two bytes
	Send<KeyTypedEvent>(0x20ACu);   // U+20AC, three bytes
	Send<KeyTypedEvent>(0x1F600u);  // U+1F600, four bytes

	CHECK(Input::GetTypedText() == "Hi\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80");

	Input::TransitionFrame();
	CHECK(Input::GetTypedText().empty());
}

TEST_CASE_METHOD(InputFixture, "Input releases everything when focus is lost", "[core][input]")
{
	Send<KeyPressedEvent>(Key::A);
	Send<KeyPressedEvent>(Key::LeftShift);
	Send<MouseButtonPressedEvent>(Mouse::ButtonLeft);
	Input::TransitionFrame();

	Send<WindowLostFocusEvent>();

	CHECK_FALSE(Input::IsKeyPressed(Key::A));
	CHECK_FALSE(Input::IsKeyPressed(Key::LeftShift));
	CHECK_FALSE(Input::IsMouseButtonPressed(Mouse::ButtonLeft));
	CHECK(Input::IsKeyJustReleased(Key::A));
	CHECK(Input::IsKeyJustReleased(Key::LeftShift));
	CHECK(Input::IsMouseButtonJustReleased(Mouse::ButtonLeft));
}

TEST_CASE_METHOD(InputFixture, "Input keeps what is held for something other than the devices when focus is lost", "[core][input]")
{
	// Holding presses as an event does, and only once.
	Input::SetKeyHeld(Key::Space, true);
	Input::SetMouseButtonHeld(Mouse::ButtonRight, true);
	CHECK(Input::IsKeyJustPressed(Key::Space));
	CHECK(Input::IsMouseButtonJustPressed(Mouse::ButtonRight));
	Send<KeyPressedEvent>(Key::A);
	Send<MouseButtonPressedEvent>(Mouse::ButtonLeft);
	Input::TransitionFrame();
	Input::SetKeyHeld(Key::Space, true);
	CHECK_FALSE(Input::IsKeyJustPressed(Key::Space));

	// A loss of focus lets go of the devices only.
	Send<WindowLostFocusEvent>();
	CHECK_FALSE(Input::IsKeyPressed(Key::A));
	CHECK_FALSE(Input::IsMouseButtonPressed(Mouse::ButtonLeft));
	CHECK(Input::IsKeyPressed(Key::Space));
	CHECK(Input::IsMouseButtonPressed(Mouse::ButtonRight));
	CHECK_FALSE(Input::IsKeyJustReleased(Key::Space));
	CHECK_FALSE(Input::IsMouseButtonJustReleased(Mouse::ButtonRight));
	Input::TransitionFrame();

	// Letting go releases, as does a release of the devices, after which the key goes with
	// the focus as any other.
	Input::SetKeyHeld(Key::Space, false);
	CHECK_FALSE(Input::IsKeyPressed(Key::Space));
	CHECK(Input::IsKeyJustReleased(Key::Space));
	Send<MouseButtonReleasedEvent>(Mouse::ButtonRight);
	CHECK_FALSE(Input::IsMouseButtonPressed(Mouse::ButtonRight));
	Send<MouseButtonPressedEvent>(Mouse::ButtonRight);
	Input::TransitionFrame();
	Send<WindowLostFocusEvent>();
	CHECK_FALSE(Input::IsMouseButtonPressed(Mouse::ButtonRight));
	CHECK(Input::IsMouseButtonJustReleased(Mouse::ButtonRight));

	// Holding nothing lets go of nothing, and Reset forgets what was held.
	Input::TransitionFrame();
	Input::SetKeyHeld(Key::Space, false);
	CHECK_FALSE(Input::IsKeyJustReleased(Key::Space));
	Input::SetKeyHeld(Key::Space, true);
	Input::Reset();
	Send<KeyPressedEvent>(Key::Space);
	Send<WindowLostFocusEvent>();
	CHECK_FALSE(Input::IsKeyPressed(Key::Space));

	CHECK_THROWS_AS(Input::SetKeyHeld((KeyCode)Key::Count, true), Tests::AssertionException);
	CHECK_THROWS_AS(Input::SetMouseButtonHeld((MouseCode)Mouse::Count, true), Tests::AssertionException);
}

TEST_CASE_METHOD(InputFixture, "Input can report what is held while it is disabled", "[core][input]")
{
	CHECK_FALSE(Input::IsHeldInputHeard());

	// Disabled, Input reports nothing, what is held included.
	Input::SetEnabled(false);
	Input::SetKeyHeld(Key::Space, true);
	Input::SetMouseButtonHeld(Mouse::ButtonRight, true);
	Send<KeyPressedEvent>(Key::A);
	Send<MouseButtonPressedEvent>(Mouse::ButtonLeft);
	CHECK_FALSE(Input::IsKeyPressed(Key::Space));
	CHECK_FALSE(Input::IsKeyJustPressed(Key::Space));
	CHECK_FALSE(Input::IsMouseButtonPressed(Mouse::ButtonRight));

	// Heard, what is held goes down, stays down and goes up, and nothing of the devices is.
	Input::SetHeldInputHeard(true);
	CHECK(Input::IsHeldInputHeard());
	CHECK(Input::IsKeyPressed(Key::Space));
	CHECK(Input::IsKeyJustPressed(Key::Space));
	CHECK(Input::IsMouseButtonPressed(Mouse::ButtonRight));
	CHECK(Input::IsMouseButtonJustPressed(Mouse::ButtonRight));
	CHECK_FALSE(Input::IsKeyPressed(Key::A));
	CHECK_FALSE(Input::IsKeyJustPressed(Key::A));
	CHECK_FALSE(Input::IsMouseButtonPressed(Mouse::ButtonLeft));
	CHECK_FALSE(Input::IsMouseButtonJustPressed(Mouse::ButtonLeft));
	Input::TransitionFrame();
	CHECK(Input::IsKeyPressed(Key::Space));
	CHECK_FALSE(Input::IsKeyJustPressed(Key::Space));

	Input::SetKeyHeld(Key::Space, false);
	Send<KeyReleasedEvent>(Key::A);
	CHECK_FALSE(Input::IsKeyPressed(Key::Space));
	CHECK(Input::IsKeyJustReleased(Key::Space));
	CHECK_FALSE(Input::IsKeyJustReleased(Key::A));

	// A release of the devices lets go of what is held, which is heard too.
	Send<MouseButtonReleasedEvent>(Mouse::ButtonRight);
	CHECK_FALSE(Input::IsMouseButtonPressed(Mouse::ButtonRight));
	CHECK(Input::IsMouseButtonJustReleased(Mouse::ButtonRight));
	Input::TransitionFrame();
	CHECK_FALSE(Input::IsKeyJustReleased(Key::Space));
	CHECK_FALSE(Input::IsMouseButtonJustReleased(Mouse::ButtonRight));

	// Enabled, Input reports everything, as ever.
	Send<KeyPressedEvent>(Key::B);
	Input::SetEnabled(true);
	CHECK(Input::IsKeyPressed(Key::B));
	CHECK(Input::IsMouseButtonPressed(Mouse::ButtonLeft));

	Input::Reset();
	CHECK_FALSE(Input::IsHeldInputHeard());
}

TEST_CASE_METHOD(InputFixture, "Input can be disabled without losing state", "[core][input]")
{
	Send<KeyPressedEvent>(Key::D);
	Send<MouseButtonPressedEvent>(Mouse::ButtonLeft);
	Send<MouseMovedEvent>(10.0f, 10.0f);
	Send<MouseMovedEvent>(20.0f, 10.0f);
	Send<MouseScrolledEvent>(0.0f, 1.0f);
	Send<KeyTypedEvent>((uint32_t)'x');

	Input::SetEnabled(false);
	CHECK_FALSE(Input::IsEnabled());
	CHECK_FALSE(Input::IsKeyPressed(Key::D));
	CHECK_FALSE(Input::IsKeyJustPressed(Key::D));
	CHECK_FALSE(Input::IsMouseButtonPressed(Mouse::ButtonLeft));
	CHECK(Input::GetMouseDelta() == glm::vec2(0.0f, 0.0f));
	CHECK(Input::GetMouseScroll() == glm::vec2(0.0f, 0.0f));
	CHECK(Input::GetTypedText().empty());

	// Events keep being tracked while disabled.
	Send<KeyPressedEvent>(Key::E);

	Input::SetEnabled(true);
	CHECK(Input::IsKeyPressed(Key::D));
	CHECK(Input::IsKeyPressed(Key::E));
	CHECK(Input::IsMouseButtonPressed(Mouse::ButtonLeft));
}

TEST_CASE_METHOD(InputFixture, "Input tracks gamepads", "[core][input]")
{
	CHECK_FALSE(Input::IsGamepadConnected(0));
	CHECK(Input::GetGamepadAxis(Gamepad::AxisLeftX) == 0.0f);
	// Triggers rest at -1, also when no gamepad is connected.
	CHECK(Input::GetGamepadAxis(Gamepad::AxisLeftTrigger) == -1.0f);

	CHECK(Input::GetGamepadName(0).empty());

	GamepadState state;
	state.Connected = true;
	state.Name = "Pad \xC3\xA9";
	state.Buttons[Gamepad::ButtonA] = true;
	state.Axes[Gamepad::AxisLeftX] = 1.0f;
	state.Axes[Gamepad::AxisRightTrigger] = 0.02f; // triggers have no dead zone
	state.Axes[Gamepad::AxisRightX] = 3.0f;        // out-of-range values are clamped
	Input::SetGamepadState(0, state);

	CHECK(Input::IsGamepadConnected(0));
	CHECK(Input::GetGamepadName(0) == "Pad \xC3\xA9");
	CHECK_FALSE(Input::IsGamepadConnected(1));
	CHECK(Input::GetGamepadName(1).empty());
	CHECK(Input::GetGamepadName(-1).empty());
	CHECK(Input::GetGamepadName(Gamepad::MaxGamepads).empty());
	CHECK(Input::IsGamepadButtonPressed(Gamepad::ButtonA));
	CHECK(Input::IsGamepadButtonJustPressed(Gamepad::ButtonA));
	CHECK_FALSE(Input::IsGamepadButtonPressed(Gamepad::ButtonB));
	CHECK_FALSE(Input::IsGamepadButtonPressed(Gamepad::ButtonA, 1));
	CHECK(Input::GetGamepadAxis(Gamepad::AxisLeftX) == 1.0f);
	CHECK(Input::GetGamepadAxis(Gamepad::AxisLeftY) == 0.0f);
	CHECK_THAT(Input::GetGamepadAxis(Gamepad::AxisRightTrigger), WithinAbs(0.02f, 1e-6f));
	CHECK(Input::GetGamepadAxis(Gamepad::AxisRightX) == 1.0f);

	Input::TransitionFrame();
	Input::SetGamepadState(0, state);
	CHECK(Input::IsGamepadButtonPressed(Gamepad::ButtonA));
	CHECK_FALSE(Input::IsGamepadButtonJustPressed(Gamepad::ButtonA));

	state.Buttons[Gamepad::ButtonA] = false;
	Input::SetGamepadState(0, state);
	CHECK_FALSE(Input::IsGamepadButtonPressed(Gamepad::ButtonA));
	CHECK(Input::IsGamepadButtonJustReleased(Gamepad::ButtonA));

	// Unplugging a gamepad releases its buttons.
	Input::TransitionFrame();
	state.Buttons[Gamepad::ButtonX] = true;
	Input::SetGamepadState(0, state);
	Input::TransitionFrame();
	Input::SetGamepadState(0, GamepadState());
	CHECK_FALSE(Input::IsGamepadConnected(0));
	CHECK(Input::GetGamepadName(0).empty());
	CHECK_FALSE(Input::IsGamepadButtonPressed(Gamepad::ButtonX));
	CHECK(Input::IsGamepadButtonJustReleased(Gamepad::ButtonX));

	// Invalid gamepad indices are ignored.
	Input::SetGamepadState(-1, state);
	Input::SetGamepadState(Gamepad::MaxGamepads, state);
}

TEST_CASE_METHOD(InputFixture, "Sticks report how far they are beyond their dead zone, in their direction", "[core][input]")
{
	// A stick at (x, y) is d = |(x, y)| from its middle. Inside the dead zone z it reports 0 on
	// both axes; beyond it, (x, y) / d * min((d - z) / (1 - z), 1).
	constexpr float z = Gamepad::DefaultDeadZone;
	GamepadState state;
	state.Connected = true;
	const auto stick = [&](float x, float y)
	{
		state.Axes[Gamepad::AxisLeftX] = x;
		state.Axes[Gamepad::AxisLeftY] = y;
		Input::SetGamepadState(0, state);
		return glm::vec2(Input::GetGamepadAxis(Gamepad::AxisLeftX), Input::GetGamepadAxis(Gamepad::AxisLeftY));
	};

	// Within the circle of the dead zone, also diagonally where each axis alone is short of it.
	CHECK(stick(0.1f, 0.1f) == glm::vec2(0.0f));
	CHECK(stick(0.0f, -0.149f) == glm::vec2(0.0f));

	// Just beyond it the stick moves on from 0, not from the dead zone.
	glm::vec2 value = stick(0.16f, 0.0f);
	CHECK_THAT(value.x, WithinAbs((0.16f - z) / (1.0f - z), 1e-6f));
	CHECK(value.y == 0.0f);

	// Halfway out, (0.3, 0.4) is 0.5 from the middle: it keeps its direction (0.6, 0.8).
	value = stick(0.3f, 0.4f);
	const float reach = (0.5f - z) / (1.0f - z);
	CHECK_THAT(value.x, WithinAbs(0.6f * reach, 1e-6f));
	CHECK_THAT(value.y, WithinAbs(0.8f * reach, 1e-6f));

	// At the rim it reports where it is; beyond the rim, as a square gate lets sticks go in
	// the corners, it reports no more than 1 from the middle.
	value = stick(0.6f, -0.8f);
	CHECK_THAT(value.x, WithinAbs(0.6f, 1e-6f));
	CHECK_THAT(value.y, WithinAbs(-0.8f, 1e-6f));
	value = stick(1.0f, 1.0f);
	CHECK_THAT(value.x, WithinAbs(0.70710678f, 1e-6f));
	CHECK_THAT(value.y, WithinAbs(0.70710678f, 1e-6f));
	CHECK(stick(-1.0f, 0.0f) == glm::vec2(-1.0f, 0.0f));

	// Values that are not numbers report the middle.
	CHECK(stick(std::numeric_limits<float>::quiet_NaN(), 0.5f) == glm::vec2(0.0f));

	// The other stick goes its own way.
	stick(1.0f, 0.0f);
	state.Axes[Gamepad::AxisRightX] = 0.0f;
	state.Axes[Gamepad::AxisRightY] = 0.1f;
	Input::SetGamepadState(0, state);
	CHECK(Input::GetGamepadAxis(Gamepad::AxisRightY) == 0.0f);
	CHECK(Input::GetGamepadAxis(Gamepad::AxisLeftX) == 1.0f);

	// The dead zone can change, and is kept from 0 to 0.95.
	Input::SetGamepadDeadZone(0.01f);
	value = stick(0.05f, 0.0f);
	CHECK_THAT(value.x, WithinAbs((0.05f - 0.01f) / (1.0f - 0.01f), 1e-6f));
	Input::SetGamepadDeadZone(0.0f);
	CHECK_THAT(stick(0.05f, 0.0f).x, WithinAbs(0.05f, 1e-6f));
	Input::SetGamepadDeadZone(2.0f);
	CHECK(stick(0.94f, 0.0f) == glm::vec2(0.0f));
	CHECK_THAT(stick(0.975f, 0.0f).x, WithinAbs((0.975f - 0.95f) / (1.0f - 0.95f), 1e-4f));
}

TEST_CASE_METHOD(InputFixture, "Input reports what is held in place of a gamepad", "[core][input]")
{
	// The device of the first gamepad holds A down.
	GamepadState device;
	device.Connected = true;
	device.Buttons[Gamepad::ButtonA] = true;
	Input::SetGamepadState(0, device);
	Input::TransitionFrame();

	// Held in its place, B goes down and A up, and the axes are those that are held.
	GamepadState held;
	held.Connected = true;
	held.Buttons[Gamepad::ButtonB] = true;
	held.Axes[Gamepad::AxisLeftX] = -1.0f;
	held.Axes[Gamepad::AxisRightTrigger] = 1.0f;
	Input::SetGamepadHeld(0, held);
	CHECK(Input::IsGamepadConnected(0));
	CHECK(Input::IsGamepadButtonPressed(Gamepad::ButtonB));
	CHECK(Input::IsGamepadButtonJustPressed(Gamepad::ButtonB));
	CHECK_FALSE(Input::IsGamepadButtonPressed(Gamepad::ButtonA));
	CHECK(Input::IsGamepadButtonJustReleased(Gamepad::ButtonA));
	CHECK(Input::GetGamepadAxis(Gamepad::AxisLeftX) == -1.0f);
	CHECK(Input::GetGamepadAxis(Gamepad::AxisRightTrigger) == 1.0f);
	Input::TransitionFrame();

	// What the device reports meanwhile is not heard.
	device.Buttons[Gamepad::ButtonX] = true;
	device.Axes[Gamepad::AxisLeftX] = 1.0f;
	Input::SetGamepadState(0, device);
	CHECK_FALSE(Input::IsGamepadButtonPressed(Gamepad::ButtonX));
	CHECK_FALSE(Input::IsGamepadButtonJustPressed(Gamepad::ButtonX));
	CHECK(Input::GetGamepadAxis(Gamepad::AxisLeftX) == -1.0f);

	// Another state that is held moves the buttons as a device does.
	held.Buttons[Gamepad::ButtonB] = false;
	held.Buttons[Gamepad::ButtonY] = true;
	Input::SetGamepadHeld(0, held);
	CHECK(Input::IsGamepadButtonJustReleased(Gamepad::ButtonB));
	CHECK(Input::IsGamepadButtonJustPressed(Gamepad::ButtonY));
	Input::TransitionFrame();

	// Let go of, the gamepad reports its device again.
	Input::SetGamepadHeld(0, std::nullopt);
	CHECK(Input::IsGamepadButtonPressed(Gamepad::ButtonA));
	CHECK(Input::IsGamepadButtonJustPressed(Gamepad::ButtonA));
	CHECK(Input::IsGamepadButtonPressed(Gamepad::ButtonX));
	CHECK(Input::IsGamepadButtonJustReleased(Gamepad::ButtonY));
	CHECK(Input::GetGamepadAxis(Gamepad::AxisLeftX) == 1.0f);
	CHECK(Input::GetGamepadAxis(Gamepad::AxisRightTrigger) == -1.0f);

	// A gamepad without a device is connected while something holds it, and not afterwards.
	Input::TransitionFrame();
	GamepadState second;
	second.Connected = true;
	second.Buttons[Gamepad::ButtonStart] = true;
	Input::SetGamepadHeld(1, second);
	CHECK(Input::IsGamepadConnected(1));
	CHECK(Input::IsGamepadButtonJustPressed(Gamepad::ButtonStart, 1));
	Input::TransitionFrame();
	Input::SetGamepadHeld(1, std::nullopt);
	CHECK_FALSE(Input::IsGamepadConnected(1));
	CHECK_FALSE(Input::IsGamepadButtonPressed(Gamepad::ButtonStart, 1));
	CHECK(Input::IsGamepadButtonJustReleased(Gamepad::ButtonStart, 1));

	// Reset forgets what is held.
	Input::SetGamepadHeld(2, second);
	Input::Reset();
	CHECK_FALSE(Input::IsGamepadConnected(2));

	CHECK_THROWS_AS(Input::SetGamepadHeld(-1, second), Tests::AssertionException);
	CHECK_THROWS_AS(Input::SetGamepadHeld(Gamepad::MaxGamepads, std::nullopt), Tests::AssertionException);
}

TEST_CASE_METHOD(InputFixture, "Input can report the gamepads that are held while it is disabled", "[core][input]")
{
	GamepadState device;
	device.Connected = true;
	device.Buttons[Gamepad::ButtonA] = true;
	device.Axes[Gamepad::AxisLeftY] = 1.0f;
	Input::SetGamepadState(1, device);

	GamepadState held;
	held.Connected = true;
	held.Buttons[Gamepad::ButtonB] = true;
	held.Axes[Gamepad::AxisLeftX] = 1.0f;

	// Disabled, Input reports the buttons and the axes of no gamepad, what is held included.
	// Whether gamepads are connected is no input, and is reported all the same.
	Input::SetEnabled(false);
	Input::SetGamepadHeld(0, held);
	CHECK_FALSE(Input::IsGamepadButtonPressed(Gamepad::ButtonB));
	CHECK_FALSE(Input::IsGamepadButtonJustPressed(Gamepad::ButtonB));
	CHECK(Input::GetGamepadAxis(Gamepad::AxisLeftX) == 0.0f);
	CHECK(Input::IsGamepadConnected(0));
	CHECK(Input::IsGamepadConnected(1));

	// Heard, what is held goes down, stays down and goes up, and nothing of the devices is.
	Input::SetHeldInputHeard(true);
	CHECK(Input::IsGamepadButtonPressed(Gamepad::ButtonB));
	CHECK(Input::IsGamepadButtonJustPressed(Gamepad::ButtonB));
	CHECK(Input::GetGamepadAxis(Gamepad::AxisLeftX) == 1.0f);
	CHECK(Input::GetGamepadAxis(Gamepad::AxisLeftTrigger) == -1.0f);
	CHECK_FALSE(Input::IsGamepadButtonPressed(Gamepad::ButtonA, 1));
	CHECK_FALSE(Input::IsGamepadButtonJustPressed(Gamepad::ButtonA, 1));
	CHECK(Input::GetGamepadAxis(Gamepad::AxisLeftY, 1) == 0.0f);
	Input::TransitionFrame();
	CHECK(Input::IsGamepadButtonPressed(Gamepad::ButtonB));
	CHECK_FALSE(Input::IsGamepadButtonJustPressed(Gamepad::ButtonB));

	Input::SetGamepadHeld(0, std::nullopt);
	CHECK_FALSE(Input::IsGamepadButtonPressed(Gamepad::ButtonB));
	CHECK(Input::IsGamepadButtonJustReleased(Gamepad::ButtonB));
	CHECK(Input::GetGamepadAxis(Gamepad::AxisLeftX) == 0.0f);

	// Enabled, Input reports the devices, as ever.
	Input::SetEnabled(true);
	CHECK(Input::IsGamepadButtonPressed(Gamepad::ButtonA, 1));
	CHECK(Input::GetGamepadAxis(Gamepad::AxisLeftY, 1) == 1.0f);
}

TEST_CASE_METHOD(InputFixture, "Input reset clears all state but keeps configuration", "[core][input]")
{
	Input::SetMouseTransform({ 10.0f, 20.0f }, { 2.0f, 2.0f });
	Send<KeyPressedEvent>(Key::Q);
	Send<MouseMovedEvent>(30.0f, 40.0f);

	Input::Reset();

	CHECK_FALSE(Input::IsKeyPressed(Key::Q));
	CHECK_FALSE(Input::IsKeyJustPressed(Key::Q));

	// The mouse transform survives: (0 - offset) * scale.
	CHECK(Input::GetMousePosition() == glm::vec2(-20.0f, -40.0f));
}
