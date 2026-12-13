#include "stpch.h"
#include "Strata/Game/GameCommandLine.h"

#include "Strata/Core/CommandLine.h"
#include "Strata/Core/FileSystem.h"

namespace Strata {

	namespace {

		constexpr CommandLineOption c_Options[] = {
			{ "--project", true },
			{ "--log", true },
			{ "--headless", false },
			{ "--frames", true },
			{ "--fixed-timestep", true },
			{ "--help", false },
			{ "--version", false },
		};

	}

	std::optional<GameCommandLine> GameCommandLine::Parse(std::span<const std::string> arguments)
	{
		const std::optional<std::vector<CommandLineValue>> values = CommandLine::ParseOptions(arguments, c_Options, "games");
		if (!values)
			return std::nullopt;

		GameCommandLine commandLine;
		for (const CommandLineValue& option : *values)
		{
			if (option.Name == "--headless")
			{
				commandLine.Headless = true;
			}
			else if (option.Name == "--help")
			{
				commandLine.ShowHelp = true;
			}
			else if (option.Name == "--version")
			{
				commandLine.ShowVersion = true;
			}
			else if (option.Name == "--frames")
			{
				const std::optional<uint64_t> count = CommandLine::ParseCount(option.Value);
				if (!count)
				{
					ST_CORE_ERROR("The option --frames needs a whole number of frames greater than 0, not '{0}'", option.Value);
					return std::nullopt;
				}
				commandLine.MaxFrames = *count;
			}
			else if (option.Name == "--fixed-timestep")
			{
				const std::optional<float> seconds = CommandLine::ParseSeconds(option.Value);
				if (!seconds)
				{
					ST_CORE_ERROR("The option --fixed-timestep needs a number of seconds greater than 0, not '{0}'", option.Value);
					return std::nullopt;
				}
				commandLine.FixedTimestep = *seconds;
			}
			else
			{
				if (option.Value.empty())
				{
					ST_CORE_ERROR("The option '{0}' needs the name of a file", option.Name);
					return std::nullopt;
				}

				if (option.Name == "--project")
					commandLine.ProjectFile = FileSystem::ToPath(option.Value);
				else
					commandLine.LogPath = FileSystem::ToPath(option.Value);
			}
		}

		return commandLine;
	}

	std::string GameCommandLine::GetUsage(std::string_view executable)
	{
		std::string usage = "Usage: ";
		usage += executable;
		usage +=
			" [options]\n"
			"\n"
			"Plays the game that was exported next to the executable, or a project.\n"
			"\n"
			"Options:\n"
			"  --project <file>     Play the project of a project file (.stproj) instead.\n"
			"  --log <file>         Write the log into this file instead of the data directory\n"
			"                       of the game.\n"
			"  --headless           Play without a window and without sound.\n"
			"  --frames <count>     End after this many frames.\n"
			"  --fixed-timestep <seconds>\n"
			"                       Move every frame on by this many seconds, however long it\n"
			"                       takes.\n"
			"  --help               Show this text.\n"
			"  --version            Show the version of Strata.\n";
		return usage;
	}

}
