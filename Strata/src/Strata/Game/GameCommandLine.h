#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace Strata {

	/// What the command line of a game asks for: the options of StrataRuntime, and so of the
	/// executable of every exported game.
	struct GameCommandLine
	{
		/// The project file of a game to play from its directory. Empty plays the game that
		/// was exported next to the executable.
		std::filesystem::path ProjectFile;
		/// The file the log goes into. Empty puts it into the data directory named after the
		/// executable (see Game::GetDataDirectory), which is that of the game it was exported
		/// for.
		std::filesystem::path LogPath;
		/// Play without a window and without sound (see ApplicationSpecification::Headless).
		bool Headless = false;
		/// End after this many frames. 0 plays until the game ends.
		uint64_t MaxFrames = 0;
		/// Move every frame on by this many seconds, however long it takes. 0 follows the
		/// clock.
		float FixedTimestep = 0.0f;
		/// Show how to use the options instead of playing.
		bool ShowHelp = false;
		/// Show the version of Strata instead of playing.
		bool ShowVersion = false;

		/// Reads the arguments that follow the name of the executable (see
		/// CommandLine::GetArguments). An option takes its value from the next argument or
		/// after an equals sign: "--frames 10" or "--frames=10". Returns no value and logs an
		/// error when an argument is not an option of games, an option comes twice or lacks
		/// its value, or a value cannot be used.
		static std::optional<GameCommandLine> Parse(std::span<const std::string> arguments);

		/// How to use the options, as --help shows it, for an executable named @p executable.
		static std::string GetUsage(std::string_view executable);
	};

}
