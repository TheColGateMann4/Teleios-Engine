#include "NetworkSampleProcesses.h"

namespace
{
	// SplitCommandLine of the sample knows no escapes, so quotes can't be part of a value
	std::string Quote(const std::string& argument)
	{
		std::string result = "\"";

		for (const char character : argument)
			if (character != '"' && static_cast<unsigned char>(character) >= 32)
				result += character;

		return result + "\"";
	}

	std::string GetErrorText(const char* operation)
	{
		return std::string(operation) + " failed with error " + std::to_string(::GetLastError());
	}
}

NetworkSampleProcesses::~NetworkSampleProcesses()
{
	CloseAll();
}

bool NetworkSampleProcesses::Launch(const std::vector<std::string>& arguments)
{
	HANDLE process = nullptr;

	if (!CreateChild(arguments, nullptr, process))
		return false;

	m_processes.push_back(process);
	return true;
}

void NetworkSampleProcesses::CloseAll()
{
	CloseChecks();

	// closing the last handle of the job ends all of its processes
	if (m_job != nullptr)
		CloseHandle(m_job);

	m_job = nullptr;

	for (const HANDLE process : m_processes)
		CloseHandle(process);

	m_processes.clear();
}

unsigned int NetworkSampleProcesses::GetRunningCount()
{
	for (auto iterator = m_processes.begin(); iterator != m_processes.end();)
	{
		if (WaitForSingleObject(*iterator, 0) == WAIT_OBJECT_0)
		{
			CloseHandle(*iterator);
			iterator = m_processes.erase(iterator);
		}
		else
			++iterator;
	}

	return static_cast<unsigned int>(m_processes.size());
}

const std::string& NetworkSampleProcesses::GetLastError() const
{
	return m_lastError;
}

bool NetworkSampleProcesses::StartChecks(const std::string& filter)
{
	if (IsChecking())
		return false;

	CloseChecks();
	m_checkLines.clear();
	m_checkPartialLine.clear();

	SECURITY_ATTRIBUTES attributes = {};
	attributes.nLength = sizeof(attributes);
	attributes.bInheritHandle = TRUE;

	HANDLE readEnd = nullptr;
	HANDLE writeEnd = nullptr;

	if (!CreatePipe(&readEnd, &writeEnd, &attributes, 64 * 1024))
	{
		m_lastError = GetErrorText("CreatePipe");
		return false;
	}

	SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);

	std::vector<std::string> arguments = { "-selftest" };

	if (!filter.empty())
	{
		arguments.push_back("-filter");
		arguments.push_back(Quote(filter));
	}

	const bool isStarted = CreateChild(arguments, writeEnd, m_checkProcess);

	// only the child writes, so reading ends when it does
	CloseHandle(writeEnd);

	if (!isStarted)
	{
		CloseHandle(readEnd);
		return false;
	}

	m_checkOutput = readEnd;
	return true;
}

void NetworkSampleProcesses::Update()
{
	if (m_checkOutput == nullptr)
		return;

	// checked before reading, so nothing which is written in between gets lost
	const bool hasEnded = WaitForSingleObject(m_checkProcess, 0) == WAIT_OBJECT_0;

	DWORD available = 0;

	while (PeekNamedPipe(m_checkOutput, nullptr, 0, nullptr, &available, nullptr) && available > 0)
	{
		std::array<char, 4096> buffer;
		DWORD count = 0;

		if (!ReadFile(m_checkOutput, buffer.data(), (std::min)(available, static_cast<DWORD>(buffer.size())), &count, nullptr) || count == 0)
			break;

		for (DWORD i = 0; i < count; i++)
		{
			if (buffer[i] == '\n')
			{
				m_checkLines.push_back(std::move(m_checkPartialLine));
				m_checkPartialLine.clear();
			}
			else if (buffer[i] != '\r')
				m_checkPartialLine += buffer[i];
		}
	}

	if (hasEnded)
	{
		DWORD exitCode = 0;
		GetExitCodeProcess(m_checkProcess, &exitCode);
		m_checkLines.push_back("the checks ended with exit code " + std::to_string(exitCode));

		CloseChecks();
	}
}

bool NetworkSampleProcesses::IsChecking() const
{
	return m_checkOutput != nullptr;
}

const std::vector<std::string>& NetworkSampleProcesses::GetCheckLines() const
{
	return m_checkLines;
}

bool NetworkSampleProcesses::CreateJob()
{
	if (m_job != nullptr)
		return true;

	m_job = CreateJobObjectA(nullptr, nullptr);

	if (m_job == nullptr)
		return false;

	JOBOBJECT_EXTENDED_LIMIT_INFORMATION information = {};
	information.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;

	if (SetInformationJobObject(m_job, JobObjectExtendedLimitInformation, &information, sizeof(information)))
		return true;

	CloseHandle(m_job);
	m_job = nullptr;
	return false;
}

bool NetworkSampleProcesses::CreateChild(const std::vector<std::string>& arguments, HANDLE output, HANDLE& process)
{
	std::array<char, MAX_PATH> path = {};
	const DWORD length = GetModuleFileNameA(nullptr, path.data(), static_cast<DWORD>(path.size()));

	if (length == 0 || length >= path.size() || !CreateJob())
	{
		m_lastError = GetErrorText("preparing the child process");
		return false;
	}

	std::string commandLine = "\"" + std::string(path.data()) + "\" -networking";

	// values with spaces have to be quoted by the caller of Launch
	for (const std::string& argument : arguments)
		commandLine += " " + argument;

	STARTUPINFOEXA startup = {};
	startup.StartupInfo.cb = sizeof(startup.StartupInfo);

	DWORD flags = CREATE_SUSPENDED;
	std::vector<std::byte> attributes;

	// only the pipe is inherited. Sockets are inheritable handles too, a child with one would keep the port of a server taken
	if (output != nullptr)
	{
		SIZE_T size = 0;
		InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
		attributes.resize(size);
		startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());

		if (!InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &size)
			|| !UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &output, sizeof(output), nullptr, nullptr))
		{
			m_lastError = GetErrorText("preparing the inherited handle");
			return false;
		}

		startup.StartupInfo.cb = sizeof(startup);
		startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
		startup.StartupInfo.hStdOutput = output;
		startup.StartupInfo.hStdError = output;
		flags |= EXTENDED_STARTUPINFO_PRESENT;
	}

	PROCESS_INFORMATION information = {};

	// suspended until it is in the job, so it can't outlive this program
	const bool isCreated = CreateProcessA(path.data(), commandLine.data(), nullptr, nullptr, output != nullptr, flags, nullptr, nullptr, &startup.StartupInfo, &information);

	if (!isCreated)
		m_lastError = GetErrorText("CreateProcess");

	if (startup.lpAttributeList != nullptr)
		DeleteProcThreadAttributeList(startup.lpAttributeList);

	if (!isCreated)
		return false;

	if (!AssignProcessToJobObject(m_job, information.hProcess))
	{
		m_lastError = GetErrorText("AssignProcessToJobObject");
		TerminateProcess(information.hProcess, EXIT_FAILURE);
		CloseHandle(information.hThread);
		CloseHandle(information.hProcess);
		return false;
	}

	ResumeThread(information.hThread);
	CloseHandle(information.hThread);

	process = information.hProcess;
	m_lastError.clear();
	return true;
}

void NetworkSampleProcesses::CloseChecks()
{
	if (m_checkOutput != nullptr)
		CloseHandle(m_checkOutput);

	if (m_checkProcess != nullptr)
	{
		// only still running when everything is closed
		if (WaitForSingleObject(m_checkProcess, 0) != WAIT_OBJECT_0)
			TerminateProcess(m_checkProcess, EXIT_FAILURE);

		CloseHandle(m_checkProcess);
	}

	m_checkOutput = nullptr;
	m_checkProcess = nullptr;
}
