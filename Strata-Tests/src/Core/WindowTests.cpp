#include "TestUtils.h"

#include <Strata/Core/Input.h>
#include <Strata/Core/Window.h>
#include <Strata/Events/MouseEvent.h>
#include <Strata/Utils/PlatformUtils.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace Strata;
using namespace Strata::Tests;

namespace {

	// Whether the tests run where a display has to be, as on CI.
	bool IsDisplayRequired()
	{
		return !PlatformUtils::GetEnvironment("STRATA_REQUIRE_DISPLAY").empty();
	}

	// A hidden window, or a skipped test where there is no display.
	Scope<Window> CreateHiddenWindow(const std::string& title)
	{
		WindowProps props(title, 64, 64);
		props.Visible = false;

		Scope<Window> window = Window::Create(props);
		if (!window)
		{
			if (IsDisplayRequired())
				FAIL("No display is available and STRATA_REQUIRE_DISPLAY is set");

			SKIP("No display is available");
		}

		return window;
	}

}

TEST_CASE("Windows give the mouse cursor the shapes they are told", "[core][window]")
{
	const Scope<Window> window = CreateHiddenWindow("CursorShapeTest");
	const ScopedErrorCounter errors;

	CHECK(window->GetCursorShape() == CursorShape::Arrow);

	// Systems that lack a shape show the arrow, which is no error.
	const CursorShape shapes[] = {
		CursorShape::TextInput, CursorShape::ResizeAll, CursorShape::ResizeNS, CursorShape::ResizeEW,
		CursorShape::ResizeNESW, CursorShape::ResizeNWSE, CursorShape::Hand, CursorShape::NotAllowed,
		CursorShape::TextInput, CursorShape::Arrow
	};
	for (const CursorShape shape : shapes)
	{
		window->SetCursorShape(shape);
		CHECK(window->GetCursorShape() == shape);
	}

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Windows hide and lock the mouse cursor, and take the cursor they let go of for no movement", "[core][window]")
{
	const Scope<Window> window = CreateHiddenWindow("CursorModeTest");
	const ScopedErrorCounter errors;
	Input::Reset();

	// A move of the mouse that comes after the window let go of a locked cursor.
	const auto deltaAfter = [](float x, float y)
	{
		Input::TransitionFrame();
		MouseMovedEvent event(x, y);
		Input::OnEvent(event);
		return Input::GetMouseDelta();
	};

	CHECK(window->GetCursorMode() == CursorMode::Normal);
	deltaAfter(10.0f, 10.0f);
	window->SetCursorMode(CursorMode::Hidden);
	CHECK(window->GetCursorMode() == CursorMode::Hidden);
	CHECK(deltaAfter(20.0f, 10.0f) == glm::vec2(10.0f, 0.0f));
	window->SetCursorMode(CursorMode::Locked);
	CHECK(window->GetCursorMode() == CursorMode::Locked);
	CHECK(deltaAfter(500.0f, 10.0f) == glm::vec2(480.0f, 0.0f));
	window->SetCursorMode(CursorMode::Normal);
	CHECK(window->GetCursorMode() == CursorMode::Normal);
	CHECK(deltaAfter(20.0f, 10.0f) == glm::vec2(0.0f, 0.0f));
	CHECK(deltaAfter(25.0f, 10.0f) == glm::vec2(5.0f, 0.0f));

	Input::Reset();
	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Windows put text onto the clipboard of the system and read it from there", "[core][window]")
{
	const Scope<Window> window = CreateHiddenWindow("ClipboardTest");
	const ScopedErrorCounter errors;

	// Whatever the clipboard holds, text or not, reading it is no error.
	window->GetClipboardText();
	CHECK(errors.GetErrorCount() == 0);

	// The clipboard belongs to the user, who may have copied more than text that could be
	// put back. It is changed only where a display has to be, as on CI.
	if (!IsDisplayRequired())
		SKIP("The clipboard is changed only where STRATA_REQUIRE_DISPLAY is set");

	window->SetClipboardText("Grüße ✓ 日本");
	CHECK(window->GetClipboardText() == "Grüße ✓ 日本");

	window->SetClipboardText("");
	CHECK(window->GetClipboardText().empty());

	CHECK(errors.GetErrorCount() == 0);
}

TEST_CASE("Windows say how much larger than at 96 pixels per inch their contents look right", "[core][window]")
{
	const Scope<Window> window = CreateHiddenWindow("ContentScaleTest");
	const ScopedErrorCounter errors;

	CHECK(window->GetContentScale() > 0.0f);
	CHECK(errors.GetErrorCount() == 0);
}
