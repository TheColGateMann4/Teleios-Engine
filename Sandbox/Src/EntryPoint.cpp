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
#include "Playground/PlaygroundSampleApplication.h"
#include "SampleReport.h"
#include "UpscalingArguments.h"
#include "UpscalerTestApplication.h"
#include "Networking/NetworkSampleHeadless.h"
#include "Launcher/LauncherWindow.h"
#include "Error/ErrorHandler.h"
#include "System/ContentPaths.h"

namespace
{
	void InitializeScriptOutput()
	{
		const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
		const bool isRedirected = output != nullptr && output != INVALID_HANDLE_VALUE && GetFileType(output) != FILE_TYPE_UNKNOWN;

		NetworkSampleConsole::Initialize();

		// the report prints with printf, which has to be pointed at a console which was just attached
		if (!isRedirected)
		{
			FILE* pConsole = nullptr;
			freopen_s(&pConsole, "CONOUT$", "w", stdout);
		}
	}
}

int WINAPI WinMain
(
	_In_ HINSTANCE,
	_In_opt_ HINSTANCE,
	_In_ LPSTR commandLine,
	_In_ int
)
{
#ifdef _DEBUG
	// debug builds read assets and shaders from the source tree, two folders above the working directory,
	// and the imported files where the importer writes them
	ContentPaths::SetAssetRoot("../../");
	ContentPaths::SetShaderFolder("../../Src/Shaders/");
	ContentPaths::SetContentFolder("../Content/");
#endif

	// without arguments, one picks the sample in a window. It has no console and no graphics device of the engine
	{
		const std::string arguments = " " + std::string(commandLine) + " ";

		// other arguments beside "-launcher" don't matter
		if (arguments.find_first_not_of(' ') == std::string::npos || arguments.find(" -launcher ") != std::string::npos)
			return RunLauncher();
	}

	// the samples size their windows from the screen before Window makes the thread aware of the DPI, which it has to be for real pixels
	SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	// "-networking" has its own arguments and console, so it is taken before all other samples
	if (IsNetworkSampleCommandLine(commandLine))
		return RunNetworkSample(commandLine);

	// a scripted animation run prints to the standard output, which the debug console would take over
	if (std::string_view(commandLine).find("-animation") != std::string_view::npos && std::string_view(commandLine).find("-duration") != std::string_view::npos)
		return RunScriptedAnimationSample(commandLine);

	// a run which ends by itself prints to the standard output, also when that is redirected, and shows no boxes
	const std::string words = " " + std::string(commandLine) + " ";
	const bool isScripted = words.find(" -exit ") != std::string::npos || words.find(" -upscaler-test ") != std::string::npos;

#ifdef _DEBUG
	// as CONSOLE_HANDLE, but it stays unused in a scripted run
	FILE* m_pConsole = nullptr;
#endif

	if (isScripted)
		InitializeScriptOutput();
	else
	{
		INITIALIZE_CONSOLE;
	}

	const auto showError = [isScripted](const char* title, const std::string& text)
		{
			if (isScripted)
				NetworkSampleConsole::Print("error: " + text);
			else
				ErrorHandler::ThrowError(title, text.c_str());
		};

	try
	{
		const SampleArguments sampleArguments = ParseSampleArguments(commandLine);

		unsigned int screenWidth = unsigned int(std::round(float(GetSystemMetrics(SM_CXSCREEN)) * 0.625f));
		unsigned int screenHeight = unsigned int(std::round(float(GetSystemMetrics(SM_CYSCREEN)) * 0.83333333333f));

		if (sampleArguments.windowSize)
		{
			screenWidth = sampleArguments.windowSize->x;
			screenHeight = sampleArguments.windowSize->y;
		}

		std::unique_ptr<Application> app;

		// the launcher starts the samples with these arguments. "-physics" starts the physics sample, as does a command line without a sample, "-models" starts the model viewing scene, "-ecs" the entity component system sample, "-audio" the positional audio sample, "-animation" the animation sample, "-outdoor" the outdoor sample, "-particles" the particle sample, "-world-gfx" grass, decals and water, "-playground" a character, a door, a vehicle and joints ("-demo" runs through it), "-upscaler-test" the checks of the upscaler on that scene. Arguments of all samples are in UpscalingArguments.h
		if (sampleArguments.isUpscalerTest)
			app = std::make_unique<UpscalerTestApplication>(screenWidth, screenHeight, "Teleios Engine", commandLine, sampleArguments);
		else if (std::string_view(commandLine).find("-models") != std::string_view::npos)
			app = std::make_unique<ReportingSample<SandboxApplication>>(commandLine, screenWidth, screenHeight, "Teleios Engine");
		else if (std::string_view(commandLine).find("-playground") != std::string_view::npos)
			app = std::make_unique<ReportingSample<PlaygroundSampleApplication>>(commandLine, screenWidth, screenHeight, "Teleios Engine", commandLine);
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
		showError("Internal Error", except.what());
	}
	catch (std::exception& except)
	{
		showError("Standard Error", except.what());
	}
	catch (...)
	{
		showError("Unknown Error", "No Details Available");
	}

	if (!isScripted)
	{
		CLEANUP_CONSOLE;
	}

	return EXIT_FAILURE;
}