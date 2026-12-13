#pragma once

#include <Strata/Core/KeyCodes.h>
#include <Strata/Core/MouseCodes.h>
#include <Strata/Utils/Json.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Strata {

	class EditorAutomation;
	class EditorLayer;

	/// The tools that play the scene as the game does, move the game on, give it input and
	/// show it: play_game, pause_game, step_game, stop_game, run_frames and capture_game.
	class GameTools
	{
	public:
		/// The most frames that run_frames runs, and steps that step_game takes, in one call:
		/// a minute of a game at 60 frames a second.
		static constexpr uint32_t MaxFrames = 3600;
		/// The most keys, the most mouse buttons and the most buttons of a gamepad that
		/// run_frames holds down at once.
		static constexpr uint32_t MaxHeldInputs = 16;
		/// The longest text that run_frames types, in bytes.
		static constexpr uint32_t MaxTextLength = 1000;
		/// What the game hears a gamepad of run_frames called when the call names none.
		static constexpr std::string_view GivenGamepadName = "Gamepad of a tool";

		/// What the tools give back about the game of @p editor, as get_editor_state does:
		/// whether one plays, whether it is paused, the size of its picture once it is drawn,
		/// and the exit code of the last game that quit.
		static Json DescribeGame(EditorLayer& editor);
		/// The schema of the name of a key, as strata.Key names it, which says @p description.
		/// The names are too many to list in every schema: FindKey checks them.
		static Json GetKeySchema(std::string_view description);
		/// The key that @p name names as strata.Key does, or no value after saying in @p error
		/// why it names none, of the argument @p where.
		static std::optional<KeyCode> FindKey(std::string_view where, std::string_view name, std::string& error);
		/// The schema of the name of a mouse button, as strata.MouseButton names it, which
		/// says @p description. It lists them all.
		static Json GetMouseButtonSchema(std::string_view description);
		/// The mouse button that @p name names, one that GetMouseButtonSchema lists.
		static MouseCode GetMouseButton(std::string_view name);

		/// Offers the tools through @p automation.
		static void Add(EditorAutomation& automation);
	};

}
