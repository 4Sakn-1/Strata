#pragma once

#include "GraphicsTestUtils.h"

#include <Strata/Core/KeyCodes.h>
#include <Strata/Core/Layer.h>
#include <Strata/Core/MouseCodes.h>
#include <Strata/Renderer/Image.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace Strata {

	class ImGuiLayer;
	struct ImGuiItem;

}

namespace Strata::Tests {

	/// A layer whose user interface is what the test says.
	class InterfaceLayer : public Layer
	{
	public:
		explicit InterfaceLayer(std::function<void()> render);

		void OnImGuiRender() override { m_Render(); }
	private:
		std::function<void()> m_Render;
	};

	/// The keys that are held while another one is pressed.
	enum class KeyModifiers : uint32_t
	{
		None = 0,
		/// Control, or Command on macOS: the key that the shortcuts of ImGui call Ctrl.
		Command = 1 << 0,
		Shift = 1 << 1,
		Alt = 1 << 2,
		/// The Control key itself, which is the key of Command on every system but macOS:
		/// what terminals send control characters for.
		Control = 1 << 3
	};

	inline KeyModifiers operator|(KeyModifiers a, KeyModifiers b)
	{
		return (KeyModifiers)((uint32_t)a | (uint32_t)b);
	}

	/// A user interface as people use it, for the duration of a test: a headless application
	/// with graphics and an ImGuiLayer that records the items of the user interface. Input
	/// goes in one event a frame, as hands give it, and every function that gives input runs
	/// the frames it takes. Like GraphicsFixture, it skips the test without a GPU and fails it
	/// when the engine logs errors that the test did not announce.
	class InterfaceFixture
	{
	public:
		/// A user interface drawn the size @p size, by the layers that the test pushes.
		explicit InterfaceFixture(const glm::uvec2& size = { 1280, 720 }, bool enableScripting = true);
		virtual ~InterfaceFixture() = default;

		Application& GetApplication() { return m_Graphics.GetApplication(); }
		ImGuiLayer& GetImGuiLayer() { return *m_ImGuiLayer; }
		/// See GraphicsFixture::ExpectErrors.
		void ExpectErrors(uint64_t count) { m_Graphics.ExpectErrors(count); }

		void RunFrames(uint32_t count = 1);
		/// Runs frames until the time of a double click has passed, so that the next click is
		/// one of its own wherever it is, as with hands, which take longer between two clicks.
		void WaitPastDoubleClickTime();

		/// The item of the last frame that shows @p text, in @p window when it names one, or
		/// null (see ImGuiLayer::FindItem).
		const ImGuiItem* FindItem(std::string_view text, std::string_view window = {}) const;
		/// Like FindItem, and fails the test when there is no such item.
		const ImGuiItem& GetItem(std::string_view text, std::string_view window = {}) const;

		void MoveMouse(const glm::vec2& position);
		/// Clicks at @p position: moves the mouse there, presses the button and lets it go.
		void Click(const glm::vec2& position, MouseCode button = Mouse::ButtonLeft);
		/// Clicks twice at @p position, quickly enough for a double click.
		void DoubleClick(const glm::vec2& position);
		/// Clicks the middle of what is seen of the item that shows @p text.
		void ClickItem(std::string_view text, std::string_view window = {}, MouseCode button = Mouse::ButtonLeft);
		void DoubleClickItem(std::string_view text, std::string_view window = {});
		/// Presses @p button at @p from, moves the mouse to @p to in @p steps and lets go, while
		/// the modifiers are held from before the press until after the release.
		void Drag(const glm::vec2& from, const glm::vec2& to, MouseCode button = Mouse::ButtonLeft, uint32_t steps = 4, KeyModifiers modifiers = KeyModifiers::None);
		/// Turns the wheel of the mouse where the mouse is, by @p steps notches: up when positive.
		void Scroll(float steps);
		/// Turns the wheel of the mouse sideways where the mouse is, by @p steps notches: to the
		/// left when positive, as ImGui takes it.
		void ScrollSideways(float steps);
		/// Presses and lets go of @p key while the modifiers are held.
		void PressKey(KeyCode key, KeyModifiers modifiers = KeyModifiers::None);
		/// Types @p text into the item that has the keyboard.
		void Type(std::string_view text);

		/// Reads back what the user interface shows and keeps it as
		/// "<test output>/images/<name>.png".
		Image Capture(const std::string& name);
	private:
		void SendKey(KeyCode key, bool down);
		void SendModifiers(KeyModifiers modifiers, bool down);
	private:
		GraphicsFixture m_Graphics;
		ImGuiLayer* m_ImGuiLayer = nullptr;
	};

}
