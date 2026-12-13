#include <Strata/Core/Application.h>
#include <Strata/Core/CommandLine.h>
#include <Strata/Core/FileSystem.h>
#include <Strata/Core/Log.h>
#include <Strata/Core/LogFile.h>
#include <Strata/Debug/CrashHandler.h>
#include <Strata/Game/Game.h>
#include <Strata/Game/GameCommandLine.h>
#include <Strata/Game/GameLayer.h>
#include <Strata/Project/Project.h>
#include <Strata/Utils/PlatformUtils.h>

#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// StrataRuntime, the executable that exported games are made of: it plays the game exported
// next to it, or the project that its command line names, until the game ends.

namespace {

	using namespace Strata;

	// What command-line programs return for a command line they cannot use.
	constexpr int c_UsageExitCode = 2;

	void Print(const std::string& text)
	{
		std::fwrite(text.data(), 1, text.size(), stdout);
		std::fflush(stdout);
	}

	// Tells the player in a message box why the game named @p name cannot start, with the
	// errors that were logged after the first @p loggedBefore messages. Nobody sees a box of
	// a headless run, which has turned them off.
	void ReportStartFailure(const std::string& name, uint64_t loggedBefore, const std::filesystem::path& logFile)
	{
		Log::Flush();
		PlatformUtils::ShowErrorMessage(name, Game::GetStartFailureMessage(name, loggedBefore, logFile));
	}

	Ref<Project> OpenGame(const GameCommandLine& commandLine)
	{
		if (!commandLine.ProjectFile.empty())
			return Project::Load(commandLine.ProjectFile);

		return Project::LoadPacked(FileSystem::GetExecutableDirectory() / FileSystem::ToPath(Project::PackFileName));
	}

	int Play(const std::vector<std::string>& arguments)
	{
		const std::optional<GameCommandLine> commandLine = GameCommandLine::Parse(arguments);
		if (!commandLine)
			return c_UsageExitCode;

		if (commandLine->ShowHelp)
		{
			Print(GameCommandLine::GetUsage(FileSystem::ToString(FileSystem::GetExecutablePath().stem())));
			return 0;
		}

		if (commandLine->ShowVersion)
		{
			Print("Strata " STRATA_VERSION "\n");
			return 0;
		}

		// Nobody is there to close a dialog.
		if (commandLine->Headless)
			PlatformUtils::DisableErrorDialogs();

		// The directory of the executable may not be writable: the log goes into the data
		// directory named after the executable, which an exported game shares its name with.
		// It is opened before the game, so that it also says why a game cannot be opened.
		std::filesystem::path logPath = commandLine->LogPath;
		if (logPath.empty())
		{
			const std::string name = FileSystem::ToString(FileSystem::GetExecutablePath().stem());
			const std::filesystem::path dataDirectory = Game::GetDataDirectory(name);
			if (!dataDirectory.empty())
				logPath = dataDirectory / FileSystem::ToPath(name + ".log");
		}
		const Scope<LogFile> logFile = logPath.empty() ? nullptr : LogFile::Open(logPath);
		if (!logFile)
			logPath.clear();

		// Until the project says otherwise, the game is named after the executable.
		const uint64_t loggedBefore = Log::GetMessageCount();
		const Ref<Project> project = OpenGame(*commandLine);
		if (!project)
		{
			ReportStartFailure(FileSystem::ToString(FileSystem::GetExecutablePath().stem()), loggedBefore, logPath);
			return 1;
		}

		const ProjectSpecification& settings = project->GetSpecification();
		ApplicationSpecification specification;
		specification.Name = settings.Name;
		specification.WindowWidth = settings.WindowWidth;
		specification.WindowHeight = settings.WindowHeight;
		specification.Resizable = settings.Resizable;
		specification.Fullscreen = settings.Fullscreen;
		specification.VSync = settings.VSync;
		specification.Headless = commandLine->Headless;
		specification.MaxFrames = commandLine->MaxFrames;
		specification.FixedTimestep = commandLine->FixedTimestep;

		Application application(specification);
		if (!application.IsRunning())
		{
			ReportStartFailure(settings.Name, loggedBefore, logPath);
			return application.GetExitCode();
		}

		Project::SetActive(project);
		GameLayer* layer = new GameLayer();
		application.PushLayer(layer);
		if (layer->CouldNotStart())
			ReportStartFailure(settings.Name, loggedBefore, logPath);
		application.Run();

		return application.GetExitCode();
	}

}

int main(int argc, char** argv)
{
	// First, so that a crash anywhere after this line leaves a report behind.
	Strata::CrashHandler::Install();

	// The file of the log is opened once the game is known.
	Strata::LogSpecification logSpecification;
	logSpecification.FilePath.clear();
	Strata::Log::Init(logSpecification);

	const int exitCode = Play(Strata::CommandLine::GetArguments(argc, argv));

	Strata::Log::Shutdown();
	return exitCode;
}
