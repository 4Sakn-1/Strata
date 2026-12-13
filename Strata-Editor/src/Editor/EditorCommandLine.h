#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace Strata {

	struct ImGuiLayerSpecification;

	/// The files in which the editor keeps what it remembers for the user from one run to
	/// the next. An empty path keeps nothing.
	struct EditorUserFiles
	{
		/// The arrangement of the windows (see ImGuiLayerSpecification::SettingsPath).
		std::filesystem::path Layout = {};
		/// The projects that the editor opened last (see EditorSpecification).
		std::filesystem::path RecentProjects = {};
		/// The directory of the configurations through which Claude Code reaches the editor
		/// (see EditorSpecification::AgentDirectory).
		std::filesystem::path Agents = {};
	};

	/// What the command line of the editor asks for: the options of StrataEditor.
	struct EditorCommandLine
	{
		/// The project file of the project to open. Empty starts without a project.
		std::filesystem::path ProjectFile;
		/// The file the log goes into. Empty puts it into the data directory of the editor.
		std::filesystem::path LogPath;
		/// Run without a window and without sound (see ApplicationSpecification::Headless),
		/// as tools that drive the editor do. What the editor remembers for the user (see
		/// GetUserFiles) is neither read nor kept then.
		bool Headless = false;
		/// Serve AI agents through the Model Context Protocol on the standard input and output
		/// (see EditorAutomation), and close once the input ends. A headless editor runs no
		/// frames of its own then: it waits for the messages of the agent.
		bool Mcp = false;
		/// Close after this many frames. 0 runs until the editor is closed.
		uint64_t MaxFrames = 0;
		/// Move every frame on by this many seconds, however long it takes. 0 follows the
		/// clock.
		float FixedTimestep = 0.0f;
		/// Show how to use the options instead of editing.
		bool ShowHelp = false;
		/// Show the version of Strata instead of editing.
		bool ShowVersion = false;
		/// Instead of editing, connect an agent that speaks through the standard input and
		/// output to the editor that listens on this port of the loopback interface, with the
		/// token of the environment variable AgentEndpoint::TokenVariable (see AgentBridge).
		/// 0 does not.
		uint16_t ConnectPort = 0;

		/// Reads the arguments that follow the name of the executable (see
		/// CommandLine::GetArguments), as CommandLine::ParseOptions reads options. Returns no
		/// value and logs an error when an argument is not an option of the editor, an option
		/// comes twice or lacks its value, a value cannot be used, the options count or time
		/// frames of a headless editor that serves agents, which runs none of its own, or
		/// --connect comes with any other option.
		static std::optional<EditorCommandLine> Parse(std::span<const std::string> arguments);

		/// How to use the options, as --help shows it, for an executable named @p executable.
		static std::string GetUsage(std::string_view executable);

		/// The files in @p dataDirectory, the data directory of the editor, in which an editor
		/// that runs with this command line keeps what it remembers for the user. A headless
		/// editor keeps nothing, so that tools and tests leave what the user keeps alone, and
		/// neither does an editor without a data directory.
		EditorUserFiles GetUserFiles(const std::filesystem::path& dataDirectory) const;
		/// The user interface of an editor that runs with this command line and keeps what it
		/// remembers in @p userFiles (see GetUserFiles): one that records its items when the
		/// editor can serve agents, who find their way through it by them (see
		/// ImGuiItemRecorder): with --mcp, and with a window, where Claude Code can start.
		ImGuiLayerSpecification GetInterface(const EditorUserFiles& userFiles) const;
	};

}
