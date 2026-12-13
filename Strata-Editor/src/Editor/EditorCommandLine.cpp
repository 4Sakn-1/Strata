#include "Editor/EditorCommandLine.h"

#include <Strata/Core/CommandLine.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Log.h>
#include <Strata/ImGui/ImGuiLayer.h>

#include <vector>

namespace Strata {

	namespace {

		constexpr CommandLineOption c_Options[] = {
			{ "--project", true },
			{ "--log", true },
			{ "--headless", false },
			{ "--mcp", false },
			{ "--frames", true },
			{ "--fixed-timestep", true },
			{ "--connect", true },
			{ "--help", false },
			{ "--version", false },
		};

	}

	std::optional<EditorCommandLine> EditorCommandLine::Parse(std::span<const std::string> arguments)
	{
		const std::optional<std::vector<CommandLineValue>> values = CommandLine::ParseOptions(arguments, c_Options, "the editor");
		if (!values)
			return std::nullopt;

		EditorCommandLine commandLine;
		for (const CommandLineValue& option : *values)
		{
			if (option.Name == "--headless")
			{
				commandLine.Headless = true;
			}
			else if (option.Name == "--mcp")
			{
				commandLine.Mcp = true;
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
					ST_ERROR("The option --frames needs a whole number of frames greater than 0, not '{0}'", option.Value);
					return std::nullopt;
				}
				commandLine.MaxFrames = *count;
			}
			else if (option.Name == "--connect")
			{
				const std::optional<uint64_t> port = CommandLine::ParseCount(option.Value);
				if (!port || *port > UINT16_MAX)
				{
					ST_ERROR("The option --connect needs the number of a port, from 1 to {0}, not '{1}'", UINT16_MAX, option.Value);
					return std::nullopt;
				}
				commandLine.ConnectPort = (uint16_t)*port;
			}
			else if (option.Name == "--fixed-timestep")
			{
				const std::optional<float> seconds = CommandLine::ParseSeconds(option.Value);
				if (!seconds)
				{
					ST_ERROR("The option --fixed-timestep needs a number of seconds greater than 0, not '{0}'", option.Value);
					return std::nullopt;
				}
				commandLine.FixedTimestep = *seconds;
			}
			else
			{
				if (option.Value.empty())
				{
					ST_ERROR("The option '{0}' needs the name of a file", option.Name);
					return std::nullopt;
				}

				if (option.Name == "--project")
					commandLine.ProjectFile = FileSystem::ToPath(option.Value);
				else
					commandLine.LogPath = FileSystem::ToPath(option.Value);
			}
		}

		// A bridge only passes messages on.
		if (commandLine.ConnectPort != 0 && values->size() > 1)
		{
			ST_ERROR("The option --connect takes no other options: it connects an agent to an editor that runs already");
			return std::nullopt;
		}

		// A headless editor that serves agents runs no frames that these options could count
		// or time.
		if (commandLine.Mcp && commandLine.Headless && (commandLine.MaxFrames > 0 || commandLine.FixedTimestep > 0.0f))
		{
			ST_ERROR("The option {0} does nothing for a headless editor that serves agents: it runs no frames of its own", commandLine.MaxFrames > 0 ? "--frames" : "--fixed-timestep");
			return std::nullopt;
		}

		return commandLine;
	}

	EditorUserFiles EditorCommandLine::GetUserFiles(const std::filesystem::path& dataDirectory) const
	{
		EditorUserFiles files;
		if (Headless || dataDirectory.empty())
			return files;

		files.Layout = dataDirectory / "Layout.ini";
		files.RecentProjects = dataDirectory / "RecentProjects.json";
		files.Agents = dataDirectory / "Agents";
		return files;
	}

	ImGuiLayerSpecification EditorCommandLine::GetInterface(const EditorUserFiles& userFiles) const
	{
		ImGuiLayerSpecification specification;
		specification.SettingsPath = userFiles.Layout;
		specification.RecordItems = Mcp || !Headless;
		return specification;
	}

	std::string EditorCommandLine::GetUsage(std::string_view executable)
	{
		std::string usage = "Usage: ";
		usage += executable;
		usage +=
			" [options]\n"
			"\n"
			"Opens the Strata Editor, which games are made with.\n"
			"\n"
			"Options:\n"
			"  --project <file>     Open the project of a project file (.stproj).\n"
			"  --log <file>         Write the log into this file instead of the data directory\n"
			"                       of the editor.\n"
			"  --headless           Run without a window and without sound, as tools that\n"
			"                       drive the editor do.\n"
			"  --mcp                Serve AI agents through the Model Context Protocol on the\n"
			"                       standard input and output, until the input ends. A\n"
			"                       headless editor runs no frames of its own then, and takes\n"
			"                       neither --frames nor --fixed-timestep.\n"
			"  --connect <port>     Connect an AI agent that speaks through the standard input\n"
			"                       and output to the editor that listens on this port, with\n"
			"                       the token of the variable STRATA_EDITOR_TOKEN, as Claude\n"
			"                       Code does that the editor starts. Takes no other options.\n"
			"  --frames <count>     Close after this many frames.\n"
			"  --fixed-timestep <seconds>\n"
			"                       Move every frame on by this many seconds, however long it\n"
			"                       takes.\n"
			"  --help               Show this text.\n"
			"  --version            Show the version of Strata.\n";
		return usage;
	}

}
