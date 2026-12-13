#include "Editor/GamePanel.h"

#include "Editor/EditorLayer.h"
#include "Editor/Shortcuts.h"
#include "Editor/ViewportPanel.h"

#include <Strata/Core/Application.h>
#include <Strata/Core/Input.h>
#include <Strata/Core/KeyCodes.h>
#include <Strata/Core/MouseCodes.h>
#include <Strata/Game/Game.h>
#include <Strata/ImGui/ImGuiLayer.h>
#include <Strata/Renderer/Framebuffer.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <string>

namespace Strata {

	void GamePanel::UpdateInput(const Game& game)
	{
		// What tools hold, the game hears whatever has the focus, and so it hears them let go
		// in the frame after they gave it input, whichever runs it.
		Input::SetHeldInputHeard(!game.IsPaused());

		// What tools give the game comes at pixels of its picture, wherever that is shown,
		// whatever has the focus.
		if (m_ToolInput)
		{
			Input::SetMouseTransform(glm::vec2(0.0f), glm::vec2(1.0f));
			Input::SetEnabled(!game.IsPaused());
			SetCursorMode(CursorMode::Normal);
			return;
		}

		// The focus is that of the last frame. What happened since that belongs to another
		// window: a click away from the image, which takes the focus there, or the wheel
		// turned over another window, which it scrolls.
		Input::SetMouseTransform(m_ViewMin, glm::vec2(1.0f));
		Input::SetEnabled(true);
		const glm::vec2 mouse = Input::GetMousePosition();
		const glm::vec2 size = m_ViewMax - m_ViewMin;
		const bool overImage = mouse.x >= 0.0f && mouse.y >= 0.0f && mouse.x < size.x && mouse.y < size.y;
		bool used = Input::GetMouseScroll() != glm::vec2(0.0f);
		bool clicked = false;
		for (MouseCode button = Mouse::Button0; button <= Mouse::ButtonLast; button++)
			clicked |= Input::IsMouseButtonJustPressed(button);
		used |= clicked;

		// Escape gives back a cursor that the game locked, and a click on the picture has the
		// game take it again. A locked cursor is nowhere: what the mouse does is the game's.
		const bool playing = m_Focused && !game.IsPaused();
		if (playing && Input::IsKeyJustPressed(Key::Escape))
			m_CursorReleased = true;
		else if (playing && overImage && clicked)
			m_CursorReleased = false;
		const bool locked = m_CursorMode == CursorMode::Locked;

		Input::SetEnabled(playing && (overImage || locked || !used));

		CursorMode mode = CursorMode::Normal;
		if (playing && game.GetCursorMode() == CursorMode::Hidden && overImage)
			mode = CursorMode::Hidden;
		else if (LocksCursor(game))
			mode = CursorMode::Locked;
		SetCursorMode(mode);
	}

	bool GamePanel::LocksCursor(const Game& game) const
	{
		return m_Focused && !game.IsPaused() && game.GetCursorMode() == CursorMode::Locked && !m_CursorReleased;
	}

	void GamePanel::SetCursorMode(CursorMode mode)
	{
		m_CursorMode = mode;

		// The user interface is gone already when the editor lets go of the game as it ends.
		// While it hears nothing of the mouse, it has no mouse and no button held down. What
		// it has not taken in yet of the mouse it never hears: with no window under the
		// mouse, the click that locked the cursor would take the focus from every window.
		if (ImGui::GetCurrentContext())
		{
			ImGuiIO& io = ImGui::GetIO();
			const bool locked = (io.ConfigFlags & ImGuiConfigFlags_NoMouse) != 0;
			if (mode == CursorMode::Locked && !locked)
			{
				ImVector<ImGuiInputEvent>& queue = GImGui->InputEventsQueue;
				for (int i = queue.Size - 1; i >= 0; i--)
				{
					const ImGuiInputEventType type = queue[i].Type;
					if (type == ImGuiInputEventType_MousePos || type == ImGuiInputEventType_MouseWheel || type == ImGuiInputEventType_MouseButton
						|| type == ImGuiInputEventType_MouseViewport)
						queue.erase(queue.Data + i);
				}
				io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
				for (int button = 0; button < ImGuiMouseButton_COUNT; button++)
					io.AddMouseButtonEvent(button, false);
				io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
			}
			else if (mode != CursorMode::Locked && locked)
				io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
		}

		Application& application = Application::Get();
		if (!application.HasWindow())
			return;

		Window& window = application.GetWindow();
		if (window.GetCursorMode() != mode)
			window.SetCursorMode(mode);
	}

	void GamePanel::OnUpdate(Game& game)
	{
		// A window that is not shown, as a tab behind another, shows no picture of the game.
		m_HasPicture = false;
		const glm::vec2 size = glm::floor(m_ViewMax - m_ViewMin);
		if (size.x < 1.0f || size.y < 1.0f || !Application::Get().HasGraphicsContext())
			return;

		const uint32_t width = (uint32_t)size.x;
		const uint32_t height = (uint32_t)size.y;
		if (!m_Framebuffer)
		{
			FramebufferSpecification specification;
			specification.Width = width;
			specification.Height = height;
			specification.DebugName = "Game";
			// Without a framebuffer, which said why, the game is not seen.
			m_Framebuffer = Framebuffer::Create(specification);
			if (!m_Framebuffer)
				return;
		}

		m_Framebuffer->Resize(width, height);
		m_HasPicture = game.Render(m_Framebuffer);
	}

	void GamePanel::OnImGuiRender(EditorLayer& editor, ImGuiLayer& imguiLayer)
	{
		m_ViewMax = m_ViewMin;
		m_Focused = false;
		Game* game = editor.GetGame();
		if (!game)
		{
			Release();
			return;
		}

		const bool focusRequested = m_FocusRequested;
		m_FocusRequested = false;
		if (focusRequested)
			ImGui::SetNextWindowFocus();

		// The default arrangement puts the window over the view of the scene. Arrangements
		// saved before there was one do not know it: it goes there too.
		if (const ImGuiWindow* viewport = ImGui::FindWindowByName(ViewportPanel::Title); viewport && viewport->DockId)
			ImGui::SetNextWindowDockID(viewport->DockId, ImGuiCond_FirstUseEver);

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
		const bool visible = ImGui::Begin(Title, nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNavInputs);
		ImGui::PopStyleVar();
		if (focusRequested)
		{
			// The focus brings a docked window to the front of its dock, but not in a dock
			// that was empty: it remembers the tab that it showed last, and ImGui shows that
			// one, or none when it is gone, before the window that has the focus. The dock
			// is told which tab to show.
			const ImGuiWindow* window = ImGui::GetCurrentWindowRead();
			ImGuiTabBar* tabBar = window->DockNode ? window->DockNode->TabBar : nullptr;
			if (ImGuiTabItem* tab = tabBar ? ImGui::TabBarFindTabByID(tabBar, window->TabId) : nullptr)
				ImGui::TabBarQueueFocus(tabBar, tab);
		}
		if (visible)
		{
			DrawToolbar(editor);

			const ImVec2 position = ImGui::GetCursorScreenPos();
			const ImVec2 available = ImGui::GetContentRegionAvail();
			m_ViewMin = glm::vec2(position);
			m_ViewMax = m_ViewMin + glm::max(glm::vec2(available), glm::vec2(0.0f));

			// What OnUpdate drew, which is as large as the panel was then.
			if (m_HasPicture && available.x >= 1.0f && available.y >= 1.0f)
			{
				const ImVec2 imageSize((float)m_Framebuffer->GetWidth(), (float)m_Framebuffer->GetHeight());
				ImGui::Image(imguiLayer.GetTextureID(m_Framebuffer), imageSize);
			}
			m_Focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
		}
		ImGui::End();
	}

	void GamePanel::OnGameStart()
	{
		Input::SetMouseTransform(m_ViewMin, glm::vec2(1.0f));
		m_FocusRequested = true;
		m_CursorReleased = false;
	}

	void GamePanel::SetToolInput(bool toolInput)
	{
		if (toolInput == m_ToolInput)
			return;

		// The mouse stays where the game found it last, whichever moves it next: the tools at
		// pixels of the picture, the window at pixels of its own, from which UpdateInput
		// takes away the corner of the picture.
		m_ToolInput = toolInput;
		Input::SetMouseTransformKeepingPosition(toolInput ? glm::vec2(0.0f) : m_ViewMin, glm::vec2(1.0f));
	}

	void GamePanel::Release()
	{
		SetToolInput(false);
		Input::SetMouseTransform(glm::vec2(0.0f), glm::vec2(1.0f));
		Input::SetEnabled(true);
		Input::SetHeldInputHeard(false);
		SetCursorMode(CursorMode::Normal);
		m_CursorReleased = false;
		m_HasPicture = false;
	}

	void GamePanel::DrawToolbar(EditorLayer& editor)
	{
		const Game* game = editor.GetGame();
		const ImGuiStyle& style = ImGui::GetStyle();
		// The window has no padding, for the image of the game: the buttons keep some.
		const ImVec2 start = ImGui::GetCursorPos();
		ImGui::SetCursorPos(ImVec2(start.x + style.ItemSpacing.x, start.y + style.ItemSpacing.y));

		const bool paused = game->IsPaused();
		const std::string pause = (paused ? "Resume" : "Pause") + std::string("###Pause");
		if (ImGui::Button(pause.c_str()))
			editor.SetGamePaused(!paused);
		ImGui::SetItemTooltip("%s", Shortcuts::GetText(Shortcuts::PauseGame).c_str());

		// A game that waits for the tools of an agent moves on in their calls alone.
		const bool waits = editor.DoesGameWaitForTools();
		ImGui::SameLine();
		ImGui::BeginDisabled(!paused || waits);
		if (ImGui::Button("Step"))
			editor.StepGame();
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("%s", Shortcuts::GetText(Shortcuts::StepGame).c_str());

		ImGui::SameLine();
		if (ImGui::Button("Stop"))
			editor.RequestStopGame();
		ImGui::SetItemTooltip("%s", Shortcuts::GetText(Shortcuts::PlayGame).c_str());

		if (waits)
		{
			ImGui::SameLine();
			if (ImGui::Button(WaitsLabel))
				editor.SetGameWaitsForTools(false);
			ImGui::SetItemTooltip("An agent tests the game: it moves on only while the tools of the agent run. Click to have it play on by itself.");
		}
	}

}
