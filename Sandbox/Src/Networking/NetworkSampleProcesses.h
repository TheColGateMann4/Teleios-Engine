#pragma once
#include "Includes/CppIncludes.h"

// other instances of this program, started by this one. All of them are in a job object,
// so they end with CloseAll or with this program. Other processes are never touched
class NetworkSampleProcesses
{
public:
	NetworkSampleProcesses(const NetworkSampleProcesses&) = delete;
	NetworkSampleProcesses& operator=(const NetworkSampleProcesses&) = delete;

	NetworkSampleProcesses() = default;
	~NetworkSampleProcesses();

public:
	// arguments of the command line of the sample. False with an error text
	bool Launch(const std::vector<std::string>& arguments);
	void CloseAll();
	unsigned int GetRunningCount();
	const std::string& GetLastError() const;

public: // the checks run in a child process, whose output is read
	bool StartChecks(const std::string& filter);
	// reads what has arrived, never waits
	void Update();
	bool IsChecking() const;
	const std::vector<std::string>& GetCheckLines() const;

private:
	bool CreateChild(const std::vector<std::string>& arguments, HANDLE output, HANDLE& process);
	bool CreateJob();
	void CloseChecks();

private:
	HANDLE m_job = nullptr;
	std::vector<HANDLE> m_processes;

	HANDLE m_checkProcess = nullptr;
	HANDLE m_checkOutput = nullptr; // read end of the pipe
	std::string m_checkPartialLine;
	std::vector<std::string> m_checkLines;

	std::string m_lastError;
};
