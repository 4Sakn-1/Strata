#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Core/Layer.h"
#include "Strata/Game/Game.h"

namespace Strata {

	class Framebuffer;
	class Scene;

	/// Plays a game in the application: it starts the game when it is pushed, moves it on
	/// every frame and draws it the size of the window, which shows it. A headless
	/// application has the game drawn off-screen, the size its specification gives the
	/// window, and one without graphics only has it moved on.
	///
	/// When the game ends, the layer closes the application, which then returns the exit
	/// code of the game. A game that cannot start closes it with exit code 1. The window has
	/// the cursor that the game asks for (Game::SetCursorMode) while the game runs, and the
	/// normal one once the layer is gone.
	class GameLayer : public Layer
	{
	public:
		/// @p scene is the scene the game starts with (see Game::Start). Null starts it with
		/// the start scene of the active project.
		explicit GameLayer(const Ref<Scene>& scene = nullptr);

		void OnAttach() override;
		void OnDetach() override;
		void OnUpdate(Timestep timestep) override;

		/// The game the layer plays, for its state: whether it runs or has ended, and its exit code.
		const Game& GetGame() const { return m_Game; }
		/// Whether the game could not start when the layer was attached, which closed the
		/// application with exit code 1. A game that ends with exit code 1 did start.
		bool CouldNotStart() const { return m_CouldNotStart; }
		/// What the game is drawn into, which holds the last frame. Null before the layer is
		/// attached, without graphics, and when it could not be made.
		const Ref<Framebuffer>& GetFramebuffer() const { return m_Framebuffer; }
	private:
		void CloseWhenEnded();
		void Render();
		// Gives the window the cursor of the game while it runs, else the normal one.
		void ApplyCursorMode();
	private:
		Game m_Game;
		Ref<Scene> m_StartScene;
		bool m_CouldNotStart = false;
		Ref<Framebuffer> m_Framebuffer;
	};

}
