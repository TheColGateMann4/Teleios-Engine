#include "Includes/CppIncludes.h"
#include "SandboxApplication.h"
#include "PhysicsSampleApplication.h"
#include "EcsSampleApplication.h"
#include "AudioSampleApplication.h"
#include "Networking/NetworkSampleHeadless.h"
#include "Error/ErrorHandler.h"

int WINAPI WinMain
(
	_In_ HINSTANCE,
	_In_opt_ HINSTANCE,
	_In_ LPSTR commandLine,
	_In_ int
)
{
	// "-networking" has its own arguments and console, so it is taken before all other samples
	if (IsNetworkSampleCommandLine(commandLine))
		return RunNetworkSample(commandLine);

	CONSOLE_HANDLE;
	INITIALIZE_CONSOLE;

	try
	{
		unsigned int screenWidth = unsigned int(std::round(float(GetSystemMetrics(SM_CXSCREEN)) * 0.625f));
		unsigned int screenHeight = unsigned int(std::round(float(GetSystemMetrics(SM_CYSCREEN)) * 0.83333333333f));

		std::unique_ptr<Application> app;

		// physics sample is the default, "-models" starts the model viewing scene, "-ecs" the entity component system sample, "-audio" the positional audio sample
		if (std::string_view(commandLine).find("-models") != std::string_view::npos)
			app = std::make_unique<SandboxApplication>(screenWidth, screenHeight, "Teleios Engine");
		else if (std::string_view(commandLine).find("-ecs") != std::string_view::npos)
			app = std::make_unique<EcsSampleApplication>(screenWidth, screenHeight, "Teleios Engine");
		else if (std::string_view(commandLine).find("-audio") != std::string_view::npos)
			app = std::make_unique<AudioSampleApplication>(screenWidth, screenHeight, "Teleios Engine");
		else
			app = std::make_unique<PhysicsSampleApplication>(screenWidth, screenHeight, "Teleios Engine");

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