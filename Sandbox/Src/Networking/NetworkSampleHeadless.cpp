#include "NetworkSampleHeadless.h"

#include "NetworkSampleApplication.h"
#include "NetworkSampleChecks.h"
#include "Error/ErrorHandler.h"

#include <atomic>

namespace
{
	constexpr float frameTime = 1.0f / 60.0f;
	constexpr float stateInterval = 10.0f;

	HANDLE consoleOutput = nullptr;

	std::atomic<NetworkSampleHeadlessApplication*> runningApplication = nullptr;

	BOOL WINAPI HandleConsoleEvent(DWORD) noexcept
	{
		NetworkSampleHeadlessApplication* pApplication = runningApplication.load();

		if (pApplication == nullptr)
			return FALSE;

		pApplication->RequestExit();
		return TRUE;
	}

	AudioSystemOptions GetServerAudioOptions()
	{
		AudioSystemOptions options = HeadlessApplication::GetOfflineAudioOptions();

		// nobody listens to a server
		options.SetMaxReflectingSources(0);

		return options;
	}

	int RunServer(const NetworkSampleOptions& options)
	{
		NetworkSampleHeadlessApplication application(options);

		runningApplication = &application;
		SetConsoleCtrlHandler(&HandleConsoleEvent, TRUE);

		// cleared also when Run throws, the handler runs on its own thread
		struct Guard
		{
			~Guard()
			{
				SetConsoleCtrlHandler(&HandleConsoleEvent, FALSE);
				runningApplication = nullptr;
			}
		} guard;

		application.Run(frameTime);

		return application.GetExitCode();
	}

	int RunWindowed(const NetworkSampleOptions& options)
	{
		unsigned int width = static_cast<unsigned int>(std::round(float(GetSystemMetrics(SM_CXSCREEN)) * 0.625f));
		unsigned int height = static_cast<unsigned int>(std::round(float(GetSystemMetrics(SM_CYSCREEN)) * 0.83333333333f));

		// the window with its frame takes a quarter of the screen
		if (options.tile)
		{
			RECT area = {};
			SystemParametersInfoA(SPI_GETWORKAREA, 0, &area, 0);

			RECT frame = {};
			AdjustWindowRectExForDpi(&frame, WS_CAPTION | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU, FALSE, 0, GetDpiForSystem());

			width = static_cast<unsigned int>((area.right - area.left) / 2 - (frame.right - frame.left));
			height = static_cast<unsigned int>((area.bottom - area.top) / 2 - (frame.bottom - frame.top));
		}

		NetworkSampleApplication application(options, width, height);

		return application.Run();
	}
}

void NetworkSampleConsole::Initialize()
{
	consoleOutput = GetStdHandle(STD_OUTPUT_HANDLE);

	if (consoleOutput != nullptr && consoleOutput != INVALID_HANDLE_VALUE && GetFileType(consoleOutput) != FILE_TYPE_UNKNOWN)
		return;

	if (!AttachConsole(ATTACH_PARENT_PROCESS))
		AllocConsole();

	consoleOutput = CreateFileA("CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
}

void NetworkSampleConsole::Print(std::string_view line)
{
	if (consoleOutput == nullptr || consoleOutput == INVALID_HANDLE_VALUE)
		return;

	std::string text(line);
	text += "\r\n";

	// not buffered, so every line is out at once
	DWORD written = 0;
	WriteFile(consoleOutput, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
}

NetworkSampleHeadlessApplication::NetworkSampleHeadlessApplication(const NetworkSampleOptions& options)
	:
	HeadlessApplication(GetServerAudioOptions()),
	m_sampleOptions(options)
{

}

int NetworkSampleHeadlessApplication::GetExitCode() const
{
	return m_exitCode;
}

void NetworkSampleHeadlessApplication::InitializeScene()
{
	m_session = std::make_unique<NetworkSampleSession>(scene, *physics);
	m_session->SetLogSink([](const std::string& line) { NetworkSampleConsole::Print(line); });

	NetworkSampleSessionOptions options;
	options.role = m_sampleOptions.mode == NetworkSampleMode::Introducer ? NetworkSampleRole::Introducer : NetworkSampleRole::Server;
	options.address = m_sampleOptions.address;
	options.port = m_sampleOptions.port;
	options.network = m_sampleOptions.MakeNetworkOptions();
	options.hasLocalPlayer = false;
	options.visibleDistance = m_sampleOptions.visibleDistance;

	if (!m_sampleOptions.name.empty())
		options.name = m_sampleOptions.name;

	if (!m_session->Start(options))
	{
		m_exitCode = 1;
		RequestExit();
	}
}

void NetworkSampleHeadlessApplication::OnFixedUpdate(float fixedDeltaTime)
{
	m_session->FixedUpdate(fixedDeltaTime);
}

void NetworkSampleHeadlessApplication::OnUpdate(float deltaTime)
{
	m_session->Update(deltaTime);

	// only an error stops it
	if (!m_session->IsRunning())
	{
		m_exitCode = 1;
		RequestExit();
		return;
	}

	m_elapsed += deltaTime;
	m_sinceState += deltaTime;

	if (m_sinceState >= stateInterval)
	{
		m_sinceState = 0.0f;
		PrintState();
	}

	if (m_sampleOptions.duration && m_elapsed >= *m_sampleOptions.duration)
	{
		PrintState();
		NetworkSampleConsole::Print("the duration is over");
		RequestExit();
	}
}

void NetworkSampleHeadlessApplication::PrintState()
{
	std::size_t objects = 0;

	for (const NetworkSampleObjectKind kind : { NetworkSampleObjectKind::Prop, NetworkSampleObjectKind::Lamp,
		NetworkSampleObjectKind::Speaker, NetworkSampleObjectKind::Projectile })
		objects += m_session->GetObjects(kind).size();

	NetworkSampleConsole::Print(m_session->GetStatus() + ", connections " + std::to_string(m_session->GetConnections().size())
		+ ", players " + std::to_string(m_session->GetPlayers().size()) + ", objects " + std::to_string(objects));
}

bool IsNetworkSampleCommandLine(std::string_view commandLine)
{
	const std::vector<std::string> words = SplitCommandLine(commandLine);

	return std::find(words.begin(), words.end(), "-networking") != words.end();
}

int RunNetworkSample(std::string_view commandLine)
{
	NetworkSampleOptions options;
	bool isWindowed = false;

	// a window without a duration has nobody who reads a console, errors are shown in a box instead
	const auto report = [&](const std::string& text)
		{
			if (isWindowed && !options.duration)
				ErrorHandler::ThrowError("Networking sample", text.c_str());
			else
				NetworkSampleConsole::Print("error: " + text);
		};

	try
	{
		std::string error;

		if (!ParseNetworkSampleOptions(SplitCommandLine(commandLine), options, error))
		{
			NetworkSampleConsole::Initialize();
			NetworkSampleConsole::Print("error: " + error);
			return EXIT_FAILURE;
		}

		isWindowed = options.mode != NetworkSampleMode::Dedicated && options.mode != NetworkSampleMode::Introducer
			&& options.mode != NetworkSampleMode::SelfTest;

		if (!isWindowed || options.duration)
			NetworkSampleConsole::Initialize();

		switch (options.mode)
		{
			case NetworkSampleMode::Dedicated:
			case NetworkSampleMode::Introducer:
				return RunServer(options);

			case NetworkSampleMode::SelfTest:
				return RunNetworkSampleChecks(options.filter, &NetworkSampleConsole::Print);

			case NetworkSampleMode::Menu:
			case NetworkSampleMode::Server:
			case NetworkSampleMode::Client:
			case NetworkSampleMode::Host:
			case NetworkSampleMode::Join:
			default:
				return RunWindowed(options);
		}
	}
	catch (ErrorHandler::Exception& exception)
	{
		report(exception.what());
	}
	catch (std::exception& exception)
	{
		report(exception.what());
	}
	catch (...)
	{
		report("unknown error");
	}

	return EXIT_FAILURE;
}
