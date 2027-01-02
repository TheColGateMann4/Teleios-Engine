#pragma once
#include "Includes/CppIncludes.h"

#include <deque>
#include <filesystem>

// runs programs one after the other without a window of their own, and takes what they print, without waiting for them
class EditorImport
{
public:
	struct Command
	{
		std::filesystem::path program;
		std::vector<std::wstring> arguments;
	};

	EditorImport() = default;
	EditorImport(const EditorImport&) = delete;
	EditorImport& operator=(const EditorImport&) = delete;
	~EditorImport(); // ends the running program

public:
	// added behind what runs
	void Start(std::vector<Command> commands);

	// once per frame: lines which were printed since the last call. A program which fails doesn't stop the next one
	std::vector<std::string> Poll();

	bool IsRunning() const;
	// of the commands since it last was idle
	bool HasFailed() const;

private:
	bool Launch(const Command& command, std::vector<std::string>& lines);
	void Read(std::vector<std::string>& lines);
	void Close();

private:
	std::deque<Command> m_commands;
	HANDLE m_process = nullptr;
	HANDLE m_output = nullptr;
	std::string m_partial; // of a line which is not ended yet
	bool m_hasFailed = false;
};

// the command line of a program with those arguments, quoted as the C runtime reads them
std::wstring MakeCommandLine(const EditorImport::Command& command);
