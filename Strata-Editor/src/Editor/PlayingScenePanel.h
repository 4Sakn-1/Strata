#pragma once

#include <Strata/Core/UUID.h>

namespace Strata {

	class Game;

	/// The window of the editor that shows the scene of the game that plays, which the
	/// hierarchy and the properties do not show: its entities in the order of its hierarchy,
	/// those that its scripts made included, and the components of the one selected, which it
	/// shows as they are in every frame and never changes. It is there while a game plays and
	/// the user has it open, from the menu View, docked with the hierarchy the first time.
	class PlayingScenePanel
	{
	public:
		/// The title of the window.
		static constexpr const char* Title = "Playing Scene";

		/// Draws the window for the scene of @p game, which has to run, while @p open is true;
		/// its close button sets it to false. The first time it shows, it is docked in @p dock,
		/// unless that is 0.
		void OnImGuiRender(Game& game, bool& open, unsigned int dock);

		/// The ID of the entity selected in the window. One that is gone selects nothing.
		UUID GetSelection() const { return m_Selection; }
		/// Selects the entity with @p id, or nothing with the null ID, as a click on its line does.
		void Select(UUID id) { m_Selection = id; }
	private:
		UUID m_Selection = UUID::Null();
		// The frame of ImGui it was last drawn in.
		int m_DrawnFrame = -2;
	};

}
