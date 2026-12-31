#include "Includes/CppIncludes.h"
#include "SandboxApplication.h"
#include "PhysicsSampleApplication.h"
#include "EcsSampleApplication.h"
#include "AudioSampleApplication.h"
#include "AnimationSampleApplication.h"
#include "AnimationLayerSampleApplication.h"
#include "OutdoorSampleApplication.h"
#include "ParticleSampleApplication.h"
#include "WorldGraphicsSampleApplication.h"
#include "SampleReport.h"
#include "Networking/NetworkSampleHeadless.h"
#include "Launcher/LauncherWindow.h"
#include "Error/ErrorHandler.h"
#include "System/ContentPaths.h"

int WINAPI WinMain
(
	_In_ HINSTANCE,
	_In_opt_ HINSTANCE,
	_In_ LPSTR commandLine,
	_In_ int
)
{
#ifdef _DEBUG
	// debug builds read assets and shaders from the source tree, two folders above the working directory
	ContentPaths::SetAssetRoot("../../");
	ContentPaths::SetShaderFolder("../../Src/Shaders/");
#endif

	// without arguments, one picks the sample in a window. It has no console and no graphics device of the engine
	{
		const std::string_view arguments = commandLine;
		const size_t first = arguments.find_first_not_of(' ');

		if (first == std::string_view::npos || arguments.substr(first, arguments.find_last_not_of(' ') + 1 - first) == "-launcher")
			return RunLauncher();
	}

	// "-networking" has its own arguments and console, so it is taken before all other samples
	if (IsNetworkSampleCommandLine(commandLine))
		return RunNetworkSample(commandLine);

	// a scripted animation run prints to the standard output, which the debug console would take over
	if (std::string_view(commandLine).find("-animation") != std::string_view::npos && std::string_view(commandLine).find("-duration") != std::string_view::npos)
		return RunScriptedAnimationSample(commandLine);

	CONSOLE_HANDLE;
	INITIALIZE_CONSOLE;

	try
	{
		unsigned int screenWidth = unsigned int(std::round(float(GetSystemMetrics(SM_CXSCREEN)) * 0.625f));
		unsigned int screenHeight = unsigned int(std::round(float(GetSystemMetrics(SM_CYSCREEN)) * 0.83333333333f));

		std::unique_ptr<Application> app;

		// the launcher starts the samples with these arguments. "-physics" starts the physics sample, as does a command line without a sample, "-models" starts the model viewing scene, "-ecs" the entity component system sample, "-audio" the positional audio sample, "-animation" the animation sample, "-outdoor" the outdoor sample, "-particles" the particle sample, "-world-gfx" grass, decals and water
		if (std::string_view(commandLine).find("-models") != std::string_view::npos)
			app = std::make_unique<ReportingSample<SandboxApplication>>(commandLine, screenWidth, screenHeight, "Teleios Engine");
		else if (std::string_view(commandLine).find("-ecs") != std::string_view::npos)
			app = std::make_unique<ReportingSample<EcsSampleApplication>>(commandLine, screenWidth, screenHeight, "Teleios Engine");
		else if (std::string_view(commandLine).find("-audio") != std::string_view::npos)
			app = std::make_unique<ReportingSample<AudioSampleApplication>>(commandLine, screenWidth, screenHeight, "Teleios Engine");
		// animation layers, aiming and a view model
		else if (std::string_view(commandLine).find("-anim-layers") != std::string_view::npos)
			app = std::make_unique<ReportingSample<AnimationLayerSampleApplication>>(commandLine, screenWidth, screenHeight, "Teleios Engine", commandLine);
		else if (std::string_view(commandLine).find("-animation") != std::string_view::npos)
			app = std::make_unique<ReportingSample<AnimationSampleApplication>>(commandLine, screenWidth, screenHeight, "Teleios Engine", std::nullopt);
		else if (std::string_view(commandLine).find("-outdoor") != std::string_view::npos)
			app = std::make_unique<ReportingSample<OutdoorSampleApplication>>(commandLine, screenWidth, screenHeight, "Teleios Engine", commandLine);
		else if (std::string_view(commandLine).find("-world-gfx") != std::string_view::npos)
			app = std::make_unique<ReportingSample<WorldGraphicsSampleApplication>>(commandLine, screenWidth, screenHeight, "Teleios Engine", commandLine);
		// only as an argument of its own, not as a part of another one
		else if ((" " + std::string(commandLine) + " ").find(" -particles ") != std::string::npos)
			app = std::make_unique<ReportingSample<ParticleSampleApplication>>(commandLine, screenWidth, screenHeight, "Teleios Engine", commandLine);
		else
			app = std::make_unique<ReportingSample<PhysicsSampleApplication>>(commandLine, screenWidth, screenHeight, "Teleios Engine");

		return app->Run();
	}
	catch (ErrorHandler::Exception& except)
	{
		ErrorHandler::ThrowError("Internal Error", except.what().c_str());
	}
	catch (std::exception& except)
	{
		ErrorHandler::ThrowError("Standard Error", except.what());
	}
	catch (...)
	{
		ErrorHandler::ThrowError("Unknown Error", "No Details Available");
	}

	CLEANUP_CONSOLE;

	return EXIT_FAILURE;
}