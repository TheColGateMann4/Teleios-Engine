#pragma once
#include "NetworkSampleOptions.h"
#include "NetworkSampleSession.h"
#include "HeadlessApplication.h"

// console output of the modes without a window, works with a redirected output too
namespace NetworkSampleConsole
{
	// uses the standard output if there is one, otherwise the console of the parent process or a new one
	void Initialize();

	// writes one line at once
	void Print(std::string_view line);
}

// -dedicated and -introducer
class NetworkSampleHeadlessApplication : public HeadlessApplication
{
public:
	NetworkSampleHeadlessApplication(const NetworkSampleHeadlessApplication&) = delete;
	NetworkSampleHeadlessApplication(const NetworkSampleOptions& options);
	virtual ~NetworkSampleHeadlessApplication() = default;

	int GetExitCode() const;

protected:
	virtual void InitializeScene() override;
	virtual void OnFixedUpdate(float fixedDeltaTime) override;
	virtual void OnUpdate(float deltaTime) override;

private:
	void PrintState();

private:
	NetworkSampleOptions m_sampleOptions;
	std::unique_ptr<NetworkSampleSession> m_session;
	float m_elapsed = 0.0f;
	float m_sinceState = 0.0f;
	int m_exitCode = 0;
};

// true if the command line has the word "-networking"
bool IsNetworkSampleCommandLine(std::string_view commandLine);

// runs the networking sample until its end and returns the exit code of the program
int RunNetworkSample(std::string_view commandLine);
