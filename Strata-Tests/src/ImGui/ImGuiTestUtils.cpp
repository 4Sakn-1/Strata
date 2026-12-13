#include "ImGui/ImGuiTestUtils.h"

#include "TestUtils.h"

#include <Strata/Core/Application.h>
#include <Strata/Core/PlatformDetection.h>
#include <Strata/Events/KeyEvent.h>
#include <Strata/Events/MouseEvent.h>
#include <Strata/ImGui/ImGuiLayer.h>
#include <Strata/Renderer/Framebuffer.h>
#include <Strata/Utils/Utf8.h>

#include <catch2/catch_test_macros.hpp>
#include <imgui_internal.h>

#include <cmath>
#include <utility>

namespace Strata::Tests {

	namespace {

		// The key that ImGui reads as Ctrl in shortcuts: it reads Command as Ctrl on macOS.
#ifdef ST_PLATFORM_MACOS
		constexpr KeyCode c_CommandKey = Key::LeftSuper;
#else
		constexpr KeyCode c_CommandKey = Key::LeftControl;
#endif

		ApplicationSpecification GetSpecification(const glm::uvec2& size, bool enableScripting)
		{
			ApplicationSpecification specification = GetHeadlessSpecification("InterfaceTests");
			specification.WindowWidth = size.x;
			specification.WindowHeight = size.y;
			specification.EnableScripting = enableScripting;
			return specification;
		}

		bool Has(KeyModifiers modifiers, KeyModifiers modifier)
		{
			return ((uint32_t)modifiers & (uint32_t)modifier) != 0;
		}

	}

	InterfaceLayer::InterfaceLayer(std::function<void()> render)
		: Layer("Interface"), m_Render(std::move(render))
	{
	}

	InterfaceFixture::InterfaceFixture(const glm::uvec2& size, bool enableScripting)
		: m_Graphics(GetSpecification(size, enableScripting))
	{
		ImGuiLayerSpecification specification;
		specification.RecordItems = true;
		m_ImGuiLayer = new ImGuiLayer(specification);
		GetApplication().PushOverlay(m_ImGuiLayer);
	}

	void InterfaceFixture::RunFrames(uint32_t count)
	{
		for (uint32_t i = 0; i < count; i++)
			GetApplication().RunFrame();
	}

	void InterfaceFixture::WaitPastDoubleClickTime()
	{
		// Every frame moves time on by the fixed timestep of the application.
		const float doubleClickTime = m_ImGuiLayer->GetContext()->IO.MouseDoubleClickTime;
		const float timestep = GetApplication().GetSpecification().FixedTimestep;
		REQUIRE(timestep > 0.0f);
		RunFrames((uint32_t)std::ceil(doubleClickTime / timestep) + 1);
	}

	const ImGuiItem* InterfaceFixture::FindItem(std::string_view text, std::string_view window) const
	{
		return m_ImGuiLayer->FindItem(text, window);
	}

	const ImGuiItem& InterfaceFixture::GetItem(std::string_view text, std::string_view window) const
	{
		const ImGuiItem* item = FindItem(text, window);
		if (!item)
		{
			// What the frame showed instead, to tell why.
			std::string shown;
			for (const ImGuiItem& candidate : m_ImGuiLayer->GetItems())
			{
				if (candidate.IsVisible() && !candidate.Label.empty())
					shown += "\n  '" + candidate.Label + "' in '" + candidate.Window + "'";
			}
			INFO("The frame showed:" << shown);
			INFO("The item shows '" << text << "' in the window '" << window << "'");
			FAIL("There is no such item");
		}
		return *item;
	}

	void InterfaceFixture::MoveMouse(const glm::vec2& position)
	{
		MouseMovedEvent event(position.x, position.y);
		GetApplication().OnEvent(event);
		RunFrames();
	}

	void InterfaceFixture::Click(const glm::vec2& position, MouseCode button)
	{
		MoveMouse(position);
		MouseButtonPressedEvent press(button);
		GetApplication().OnEvent(press);
		RunFrames();
		MouseButtonReleasedEvent release(button);
		GetApplication().OnEvent(release);
		RunFrames();
	}

	void InterfaceFixture::DoubleClick(const glm::vec2& position)
	{
		Click(position);
		Click(position);
	}

	void InterfaceFixture::ClickItem(std::string_view text, std::string_view window, MouseCode button)
	{
		// The item is gone with the frame that the click runs.
		const glm::vec2 center = GetItem(text, window).GetVisibleCenter();
		Click(center, button);
	}

	void InterfaceFixture::DoubleClickItem(std::string_view text, std::string_view window)
	{
		const glm::vec2 center = GetItem(text, window).GetVisibleCenter();
		DoubleClick(center);
	}

	void InterfaceFixture::Drag(const glm::vec2& from, const glm::vec2& to, MouseCode button, uint32_t steps, KeyModifiers modifiers)
	{
		MoveMouse(from);
		SendModifiers(modifiers, true);
		MouseButtonPressedEvent press(button);
		GetApplication().OnEvent(press);
		RunFrames();
		for (uint32_t step = 1; step <= steps; step++)
			MoveMouse(glm::mix(from, to, (float)step / (float)steps));
		MouseButtonReleasedEvent release(button);
		GetApplication().OnEvent(release);
		RunFrames();
		SendModifiers(modifiers, false);
	}

	void InterfaceFixture::Scroll(float steps)
	{
		MouseScrolledEvent event(0.0f, steps);
		GetApplication().OnEvent(event);
		RunFrames();
	}

	void InterfaceFixture::ScrollSideways(float steps)
	{
		MouseScrolledEvent event(steps, 0.0f);
		GetApplication().OnEvent(event);
		RunFrames();
	}

	void InterfaceFixture::PressKey(KeyCode key, KeyModifiers modifiers)
	{
		SendModifiers(modifiers, true);
		SendKey(key, true);
		SendKey(key, false);
		SendModifiers(modifiers, false);
	}

	void InterfaceFixture::Type(std::string_view text)
	{
		// Characters of text can come many in a frame, as keyboards of other languages give them.
		for (const char32_t codepoint : Utf8::Decode(text))
		{
			KeyTypedEvent event((uint32_t)codepoint);
			GetApplication().OnEvent(event);
		}
		RunFrames();
	}

	Image InterfaceFixture::Capture(const std::string& name)
	{
		const Ref<Framebuffer>& framebuffer = m_ImGuiLayer->GetFramebuffer();
		REQUIRE(framebuffer);
		Image image = framebuffer->ReadPixels();
		REQUIRE(image.IsValid());
		CHECK(image.SavePNG(GetOutputDirectory() / "images" / (name + ".png")));
		return image;
	}

	void InterfaceFixture::SendKey(KeyCode key, bool down)
	{
		if (down)
		{
			KeyPressedEvent event(key);
			GetApplication().OnEvent(event);
		}
		else
		{
			KeyReleasedEvent event(key);
			GetApplication().OnEvent(event);
		}
		RunFrames();
	}

	void InterfaceFixture::SendModifiers(KeyModifiers modifiers, bool down)
	{
		// Let go in the reverse order of pressing, as hands do.
		if (down && Has(modifiers, KeyModifiers::Command))
			SendKey(c_CommandKey, true);
		if (down && Has(modifiers, KeyModifiers::Control) && !(Has(modifiers, KeyModifiers::Command) && c_CommandKey == Key::LeftControl))
			SendKey(Key::LeftControl, true);
		if (down && Has(modifiers, KeyModifiers::Shift))
			SendKey(Key::LeftShift, true);
		if (Has(modifiers, KeyModifiers::Alt))
			SendKey(Key::LeftAlt, down);
		if (!down && Has(modifiers, KeyModifiers::Shift))
			SendKey(Key::LeftShift, false);
		if (!down && Has(modifiers, KeyModifiers::Control) && !(Has(modifiers, KeyModifiers::Command) && c_CommandKey == Key::LeftControl))
			SendKey(Key::LeftControl, false);
		if (!down && Has(modifiers, KeyModifiers::Command))
			SendKey(c_CommandKey, false);
	}

}
