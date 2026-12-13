#pragma once

#include <Strata/Core/Base.h>
#include <Strata/Core/Window.h>

#include <glm/glm.hpp>

namespace Strata {

	class EditorLayer;
	class Framebuffer;
	class Game;
	class ImGuiLayer;

	/// The window of the editor that a game plays in while the editor plays one (see
	/// EditorLayer::PlayGame): the size of the window, as its primary camera sees it, under
	/// the buttons that pause, step and stop it, and, while the game waits for the tools of an
	/// agent, one that lets it play on by itself. The window is there only while a game plays,
	/// over the view of the scene, and it closes when the game stops.
	///
	/// The keyboard and the mouse belong to the game while the window has the focus and the
	/// game is not paused (see Input::SetEnabled), with the mouse at pixels of the image of
	/// the game (Input::SetMouseTransform). Otherwise the game hears of nothing, nor of a
	/// click or a turn of the wheel away from its image, which belongs to another window.
	/// Keyboard navigation of ImGui leaves the buttons alone, as the keys are the game's.
	/// Tools that give the game input of their own take the focus out of it (SetToolInput),
	/// and what they hold (Input::SetKeyHeld) a game that is not paused hears whatever has
	/// the focus, as it goes up included.
	class GamePanel
	{
	public:
		/// The title of the window.
		static constexpr const char* Title = "Game";
		/// The label of the button that the toolbar shows while the game waits for the tools
		/// of an agent (EditorLayer::SetGameWaitsForTools), which has it play on by itself.
		static constexpr const char* WaitsLabel = "Waits for Agent";

		/// Decides what input @p game hears in the update that comes, which has to follow.
		void UpdateInput(const Game& game);
		/// Draws @p game into the framebuffer of the panel, at the size the panel had when it
		/// was last shown. Does nothing before it is shown, and without graphics.
		void OnUpdate(Game& game);
		/// Draws the window while @p editor plays a game, with what OnUpdate drew, and gives the
		/// game the input it should have.
		void OnImGuiRender(EditorLayer& editor, ImGuiLayer& imguiLayer);
		/// Gives the input to a game that starts, before it does, so that it finds the mouse at
		/// pixels of its picture from the first: where the window showed the picture last,
		/// until the window is laid out again. The window takes the focus, and the front of
		/// its dock, when it is drawn next. Release gives the input back.
		void OnGameStart();
		/// Whether the window has the focus, so that the keys are the game's.
		bool HasFocus() const { return m_Focused; }
		/// Has the game hear what comes to Input in the updates that follow, whatever has the
		/// focus and wherever the mouse is, for tools that give the game input themselves
		/// rather than through the window, as AI agents do. The mouse is at pixels of the
		/// picture meanwhile, where the tools move it, and stays where the game finds it when
		/// this changes: at the pixel of the picture where the window had it, and afterwards
		/// at the pixel of the window where the tools left it, counted from the corner of the
		/// picture. A paused game hears nothing still. Release turns it off.
		void SetToolInput(bool toolInput);
		/// Whether tools give the game its input (see SetToolInput).
		bool HasToolInput() const { return m_ToolInput; }
		/// The cursor that the panel gives the window of the editor, as UpdateInput decided
		/// it: the one that the game asks for (Game::SetCursorMode) while the window has the
		/// focus, the game is not paused and no tools give it input, and otherwise the
		/// normal one. A hidden cursor is hidden only over the picture. A locked one stays
		/// locked until Escape, which the game hears as well, and again from a click on the
		/// picture; meanwhile the user interface does not follow the mouse, which would
		/// wander off over other windows. An editor without a window decides the cursor, and
		/// leaves the mouse to the game, all the same.
		CursorMode GetCursorMode() const { return m_CursorMode; }
		/// Whether the cursor is locked for @p game as of the frames that come, unless tools
		/// give the game input: the game asks for it, the window has the focus, the game is
		/// not paused and Escape has not given the cursor back.
		bool LocksCursor(const Game& game) const;
		/// Lets go of the input and the picture, for the editor once the game has stopped:
		/// queries of Input report what happens again, at pixels of the window, and the next
		/// game is not shown before it is drawn.
		void Release();

		/// What OnUpdate drew last. Null before then.
		const Ref<Framebuffer>& GetFramebuffer() const { return m_Framebuffer; }
		/// Whether the last update drew the game that plays into the framebuffer, which OnUpdate
		/// does while the window is shown: not before it is first laid out, nor while another
		/// tab is in front of it.
		bool HasPicture() const { return m_HasPicture; }
		/// Where the panel shows the game, in pixels of the user interface. Both corners are
		/// the same while it is not shown.
		glm::vec2 GetViewMin() const { return m_ViewMin; }
		/// The bottom-right corner of where the panel shows the game; GetViewMin is the
		/// top-left one.
		glm::vec2 GetViewMax() const { return m_ViewMax; }
	private:
		void DrawToolbar(EditorLayer& editor);
		void SetCursorMode(CursorMode mode);
	private:
		Ref<Framebuffer> m_Framebuffer;
		glm::vec2 m_ViewMin = { 0.0f, 0.0f };
		glm::vec2 m_ViewMax = { 0.0f, 0.0f };
		bool m_FocusRequested = false;
		bool m_Focused = false;
		bool m_ToolInput = false;
		CursorMode m_CursorMode = CursorMode::Normal;
		// Whether Escape gave back the cursor that the game locked.
		bool m_CursorReleased = false;
		// Whether the last update drew the game that plays.
		bool m_HasPicture = false;
	};

}
