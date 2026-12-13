#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace Strata {

	class Project;

	/// Where an exported game goes, and what it is made of.
	struct GameExportSpecification
	{
		/// The directory the game is written into. It may be missing, empty or hold a game
		/// that was exported into it before, which the new one replaces. Any other directory
		/// is refused, and so is the root directory of a drive.
		std::filesystem::path OutputDirectory = {};
		/// The directory of the runtime: the executable StrataRuntime and everything it needs
		/// to run. The build puts it into "Runtime" next to the other executables; empty takes
		/// that directory next to the running executable.
		std::filesystem::path RuntimeDirectory = {};
	};

	/// Turns a project into a game that can be passed on.
	///
	/// An exported game is a directory with the runtime under the name of the game (with
	/// ".exe" on Windows), the files of its asset directory and its settings in an asset
	/// pack (Project::PackFileName), and what the runtime brings along: the Python runtime,
	/// the runtime libraries of the compiler where they are needed, and the notices of the
	/// third-party components that games are made of. Debug information is not part of it.
	class GameExporter
	{
	public:
		/// Name of the executable in the runtime directory, without the extension of
		/// executables.
		static constexpr std::string_view RuntimeName = "StrataRuntime";

		/// The file name of an executable called @p name on this platform.
		static std::string GetExecutableName(std::string_view name);

		/// Exports @p project. Returns false and logs an error when the game cannot be
		/// exported: the project is exported already, its name cannot be that of a file or
		/// would give the executable the name of another file of the game, it names no start
		/// scene or one that cannot be loaded, the runtime directory holds no runtime, the
		/// output directory cannot be used or overlaps with the project or the runtime, or the
		/// files cannot be written. The output directory is then left as it was: a game that
		/// was exported into it before is replaced only by a complete one, and not at all
		/// while one of its files is in use on Windows, which cannot move such files.
		static bool Export(const Project& project, const GameExportSpecification& specification);
	};

}
