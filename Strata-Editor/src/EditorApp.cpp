#include "Editor/Automation/AgentBridge.h"
#include "Editor/Automation/AgentEndpoint.h"
#include "Editor/Automation/EditorAutomation.h"
#include "Editor/EditorCommandLine.h"
#include "Editor/EditorLayer.h"

#include <Strata/Core/Application.h>
#include <Strata/Core/CommandLine.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Log.h>
#include <Strata/Core/LogFile.h>
#include <Strata/Core/StdioChannel.h>
#include <Strata/Debug/CrashHandler.h>
#include <Strata/ImGui/ImGuiLayer.h>
#include <Strata/Utils/PlatformUtils.h>

#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// StrataEditor, the executable that games are made with: it opens the editor, with the
// project that its command line names, until the user closes it, or serves an AI agent
// that makes games with it (--mcp), or connects an agent to an editor that runs already
// (--connect).

namespace {

	using namespace Strata;

	// What command-line programs return for a command line they cannot use.
	constexpr int c_UsageExitCode = 2;

	void Print(const std::string& text)
	{
		std::fwrite(text.data(), 1, text.size(), stdout);
		std::fflush(stdout);
	}

	// Serves the agent that sends its messages to the standard input, and reads the responses
	// from the standard output, until the input ends or the responses do not reach it. The
	// editor closes then, with exit code 1 when they did not.
	void Serve(Application& application, EditorLayer& editor, bool headless)
	{
		EditorAutomation automation(editor);
		StdioChannel channel;
		const auto send = [&channel](std::string_view response) { return channel.Send(response); };

		bool reached = true;
		if (headless)
		{
			// Nothing moves on between the messages: the editor runs no frames of its own.
			while (reached && application.IsRunning())
			{
				const std::optional<std::string> message = channel.Receive();
				if (!message)
					break;
				reached = automation.HandleMessage(*message, send);
			}
		}
		else
		{
			// The window goes on drawing, and the messages that came are handled before each
			// frame.
			while (reached && application.IsRunning() && !channel.IsClosed())
			{
				while (reached && application.IsRunning())
				{
					const std::optional<std::string> message = channel.TryReceive();
					if (!message)
						break;
					reached = automation.HandleMessage(*message, send);
				}

				if (reached && application.IsRunning())
					application.RunFrame();
			}
		}

		if (!application.IsRunning())
			return;

		// Nobody could answer a headless editor. One with a window closes as when the user
		// closes it, asking first about the unsaved changes of the scene, and stays open when
		// the user says so.
		const int exitCode = reached ? 0 : 1;
		if (headless)
		{
			application.Close(exitCode);
			return;
		}

		editor.RequestClose(exitCode);
		while (application.IsRunning())
			application.RunFrame();
	}

	int Edit(const std::vector<std::string>& arguments)
	{
		const std::optional<EditorCommandLine> commandLine = EditorCommandLine::Parse(arguments);
		if (!commandLine)
			return c_UsageExitCode;

		if (commandLine->ShowHelp)
		{
			Print(EditorCommandLine::GetUsage(FileSystem::ToString(FileSystem::GetExecutablePath().stem())));
			return 0;
		}

		if (commandLine->ShowVersion)
		{
			Print("Strata " STRATA_VERSION "\n");
			return 0;
		}

		// The bridge passes messages on, and writes nothing into the log of the editor. Nobody
		// sees what it would show: it runs for Claude Code.
		if (commandLine->ConnectPort != 0)
		{
			PlatformUtils::DisableErrorDialogs();
			const std::string token = PlatformUtils::GetEnvironment(AgentEndpoint::TokenVariable);
			if (token.empty())
			{
				ST_ERROR("The option --connect needs the token of the editor in the variable {0}: start Claude Code from the terminal of the editor", AgentEndpoint::TokenVariable);
				return c_UsageExitCode;
			}
			return AgentBridge::Run(commandLine->ConnectPort, token);
		}

		// Nobody is there to close a dialog.
		if (commandLine->Headless)
			PlatformUtils::DisableErrorDialogs();

		// The directory of the executable may not be writable: the log and the arrangement of
		// the windows go into the data directory of the editor.
		const std::string name(EditorLayer::Title);
		const std::filesystem::path userData = FileSystem::GetUserDataDirectory();
		const std::filesystem::path dataDirectory = userData.empty() ? std::filesystem::path() : userData / FileSystem::ToPath(name);
		std::filesystem::path logPath = commandLine->LogPath;
		if (logPath.empty() && !dataDirectory.empty())
			logPath = dataDirectory / FileSystem::ToPath(name + ".log");
		const Scope<LogFile> logFile = logPath.empty() ? nullptr : LogFile::Open(logPath);

		ApplicationSpecification specification;
		specification.Name = name;
		specification.Headless = commandLine->Headless;
		specification.MaxFrames = commandLine->MaxFrames;
		specification.FixedTimestep = commandLine->FixedTimestep;

		Application application(specification);
		if (application.IsRunning())
		{
			// A headless editor leaves what the user keeps alone.
			const EditorUserFiles userFiles = commandLine->GetUserFiles(dataDirectory);

			// The user interface comes first: the editor draws through it from the start.
			ImGuiLayer* imguiLayer = new ImGuiLayer(commandLine->GetInterface(userFiles));
			application.PushOverlay(imguiLayer);

			EditorSpecification editorSpecification;
			editorSpecification.ProjectFile = commandLine->ProjectFile;
			editorSpecification.RecentProjectsFile = userFiles.RecentProjects;
			// An editor that serves the agent that started it serves no other.
			if (!commandLine->Mcp)
				editorSpecification.AgentDirectory = userFiles.Agents;
			EditorLayer* editor = new EditorLayer(*imguiLayer, editorSpecification);
			application.PushLayer(editor);

			if (commandLine->Mcp)
			{
				Serve(application, *editor, commandLine->Headless);
			}
			else
			{
				// The agents that Claude Code connects are served between the frames, as tools
				// run frames themselves.
				while (application.IsRunning())
				{
					editor->ServeAgents();
					if (application.IsRunning())
						application.RunFrame();
				}
			}
		}

		return application.GetExitCode();
	}

}

int main(int argc, char** argv)
{
	// First, so that a crash anywhere after this line leaves a report behind.
	Strata::CrashHandler::Install();

	// The file of the log is opened once the command line is read.
	Strata::LogSpecification logSpecification;
	logSpecification.FilePath.clear();
	Strata::Log::Init(logSpecification);

	const int exitCode = Edit(Strata::CommandLine::GetArguments(argc, argv));

	Strata::Log::Shutdown();
	return exitCode;
}
