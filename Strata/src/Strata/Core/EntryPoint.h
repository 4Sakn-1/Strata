#pragma once

#include "Strata/Core/Base.h"
#include "Strata/Core/Application.h"
#include "Strata/Debug/CrashHandler.h"
#include "Strata/Debug/Instrumentor.h"

// Include this header in exactly one source file of an executable. It provides main() and
// expects the client to define Strata::CreateApplication().

extern Strata::Application* Strata::CreateApplication(ApplicationCommandLineArgs args);

/// The entry point of every executable of the engine: installs the crash handler, starts
/// the log, creates the application with CreateApplication and runs it. Returns the exit
/// code of the application, or 1 when CreateApplication returns null.
int main(int argc, char** argv)
{
	// First, so that a crash anywhere after this line leaves a stack trace behind.
	Strata::CrashHandler::Install();
	Strata::Log::Init();

	ST_PROFILE_BEGIN_SESSION("Startup", "StrataProfile-Startup.json");
	auto app = Strata::CreateApplication({ argc, argv });
	ST_PROFILE_END_SESSION();

	// CreateApplication returns null when the command line asked for something that does not
	// need the application to run (for example --help) or when startup failed.
	int exitCode = 1;
	if (app)
	{
		ST_PROFILE_BEGIN_SESSION("Runtime", "StrataProfile-Runtime.json");
		app->Run();
		ST_PROFILE_END_SESSION();

		exitCode = app->GetExitCode();

		ST_PROFILE_BEGIN_SESSION("Shutdown", "StrataProfile-Shutdown.json");
		delete app;
		ST_PROFILE_END_SESSION();
	}

	Strata::Log::Shutdown();
	return exitCode;
}
