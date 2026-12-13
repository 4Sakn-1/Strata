#include "TestUtils.h"

#include <Strata/Core/FileSystem.h>
#include <Strata/Events/ApplicationEvent.h>
#include <Strata/Events/KeyEvent.h>
#include <Strata/Events/MouseEvent.h>

#include <catch2/catch_test_macros.hpp>

#include <sstream>

using namespace Strata;

TEST_CASE("Events report their type, name and categories", "[core][events]")
{
	WindowResizeEvent resize(1280, 720);
	CHECK(resize.GetEventType() == EventType::WindowResize);
	CHECK(WindowResizeEvent::GetStaticType() == EventType::WindowResize);
	CHECK(std::string(resize.GetName()) == "WindowResize");
	CHECK(resize.IsInCategory(EventCategoryApplication));
	CHECK_FALSE(resize.IsInCategory(EventCategoryInput));
	CHECK(resize.GetWidth() == 1280);
	CHECK(resize.GetHeight() == 720);
	CHECK(resize.ToString() == "WindowResizeEvent: 1280, 720");

	KeyPressedEvent keyPressed(Key::A, true);
	CHECK(keyPressed.GetEventType() == EventType::KeyPressed);
	CHECK(keyPressed.GetKeyCode() == Key::A);
	CHECK(keyPressed.IsRepeat());
	CHECK(keyPressed.IsInCategory(EventCategoryKeyboard));
	CHECK(keyPressed.IsInCategory(EventCategoryInput));
	CHECK_FALSE(keyPressed.IsInCategory(EventCategoryMouse));

	KeyReleasedEvent keyReleased(Key::Space);
	CHECK(keyReleased.GetEventType() == EventType::KeyReleased);
	CHECK(keyReleased.GetKeyCode() == Key::Space);

	KeyTypedEvent keyTyped(0x20AC);
	CHECK(keyTyped.GetEventType() == EventType::KeyTyped);
	CHECK(keyTyped.GetCodepoint() == 0x20AC);

	MouseMovedEvent mouseMoved(12.5f, 40.0f);
	CHECK(mouseMoved.GetEventType() == EventType::MouseMoved);
	CHECK(mouseMoved.GetX() == 12.5f);
	CHECK(mouseMoved.GetY() == 40.0f);
	CHECK(mouseMoved.IsInCategory(EventCategoryMouse));

	MouseScrolledEvent mouseScrolled(0.0f, -1.0f);
	CHECK(mouseScrolled.GetEventType() == EventType::MouseScrolled);
	CHECK(mouseScrolled.GetYOffset() == -1.0f);

	MouseButtonPressedEvent buttonPressed(Mouse::ButtonRight);
	CHECK(buttonPressed.GetEventType() == EventType::MouseButtonPressed);
	CHECK(buttonPressed.GetMouseButton() == Mouse::ButtonRight);
	CHECK(buttonPressed.IsInCategory(EventCategoryMouseButton));

	MouseButtonReleasedEvent buttonReleased(Mouse::ButtonLeft);
	CHECK(buttonReleased.GetEventType() == EventType::MouseButtonReleased);

	CHECK(WindowCloseEvent().GetEventType() == EventType::WindowClose);
	CHECK(WindowFocusEvent().GetEventType() == EventType::WindowFocus);
	CHECK(WindowLostFocusEvent().GetEventType() == EventType::WindowLostFocus);

	const WindowDropEvent drop({ FileSystem::ToPath("Box.png"), FileSystem::ToPath("Sounds") });
	CHECK(drop.GetEventType() == EventType::WindowDrop);
	CHECK(drop.IsInCategory(EventCategoryApplication));
	CHECK_FALSE(drop.IsInCategory(EventCategoryInput));
	REQUIRE(drop.GetPaths().size() == 2);
	CHECK(FileSystem::ToString(drop.GetPaths()[1]) == "Sounds");
	CHECK(drop.ToString() == "WindowDropEvent: 2 paths");
}

TEST_CASE("EventDispatcher routes by concrete type", "[core][events]")
{
	KeyPressedEvent event(Key::Enter);
	EventDispatcher dispatcher(event);

	int keyHandlerCalls = 0;
	int mouseHandlerCalls = 0;

	const bool mouseDispatched = dispatcher.Dispatch<MouseMovedEvent>([&](MouseMovedEvent&)
	{
		mouseHandlerCalls++;
		return true;
	});
	CHECK_FALSE(mouseDispatched);
	CHECK(mouseHandlerCalls == 0);
	CHECK_FALSE(event.Handled);

	const bool keyDispatched = dispatcher.Dispatch<KeyPressedEvent>([&](KeyPressedEvent& e)
	{
		keyHandlerCalls++;
		CHECK(e.GetKeyCode() == Key::Enter);
		return false;
	});
	CHECK(keyDispatched);
	CHECK(keyHandlerCalls == 1);
	CHECK_FALSE(event.Handled);

	dispatcher.Dispatch<KeyPressedEvent>([](KeyPressedEvent&) { return true; });
	CHECK(event.Handled);

	// A later handler returning false does not un-handle the event.
	dispatcher.Dispatch<KeyPressedEvent>([](KeyPressedEvent&) { return false; });
	CHECK(event.Handled);
}

TEST_CASE("Events can be written to a stream", "[core][events]")
{
	std::stringstream stream;
	stream << MouseButtonPressedEvent(Mouse::ButtonMiddle);
	CHECK(stream.str() == "MouseButtonPressedEvent: 2");
}
