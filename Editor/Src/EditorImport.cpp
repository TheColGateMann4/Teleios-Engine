#include "EditorImport.h"

#include <format>

namespace
{
	void AppendArgument(std::wstring& line, const std::wstring& argument)
	{
		if (!line.empty())
			line += L' ';

		if (!argument.empty() && argument.find_first_of(L" \t\"") == std::wstring::npos)
		{
			line += argument;
			return;
		}

		line += L'"';
		size_t backslashes = 0;

		for (const wchar_t character : argument)
		{
			if (character == L'\\')
				backslashes++;
			else
			{
				// those before a quote are doubled, and the quote gets one
				if (character == L'"')
					line.append(backslashes + 1, L'\\');

				backslashes = 0;
			}

			line += character;
		}

		line.append(backslashes, L'\\');
		line += L'"';
	}
}

std::wstring MakeCommandLine(const EditorImport::Command& command)
{
	std::wstring line;
	AppendArgument(line, command.program.wstring());

	for (const std::wstring& argument : command.arguments)
		AppendArgument(line, argument);

	return line;
}

EditorImport::~EditorImport()
{
	// imported files are renamed into place, so an end at any time leaves whole ones
	if (m_process != nullptr)
		TerminateProcess(m_process, 1);

	Close();
}

void EditorImport::Start(std::vector<Command> commands)
{
	if (!IsRunning())
		m_hasFailed = false;

	for (Command& command : commands)
		m_commands.push_back(std::move(command));
}

std::vector<std::string> EditorImport::Poll()
{
	std::vector<std::string> lines;

	if (m_process != nullptr)
	{
		// asked first, so that nothing which was printed before the end is missed
		const bool isEnded = WaitForSingleObject(m_process, 0) == WAIT_OBJECT_0;

		Read(lines);

		if (!isEnded)
			return lines;

		DWORD code = 1;
		GetExitCodeProcess(m_process, &code);
		m_hasFailed = m_hasFailed || code != 0;

		if (!m_partial.empty())
			lines.push_back(std::exchange(m_partial, {}));

		Close();
	}

	while (m_process == nullptr && !m_commands.empty())
	{
		const Command command = std::move(m_commands.front());
		m_commands.pop_front();

		m_hasFailed = !Launch(command, lines) || m_hasFailed;
	}

	return lines;
}

bool EditorImport::IsRunning() const
{
	return m_process != nullptr || !m_commands.empty();
}

bool EditorImport::HasFailed() const
{
	return m_hasFailed;
}

bool EditorImport::Launch(const Command& command, std::vector<std::string>& lines)
{
	SECURITY_ATTRIBUTES security = { sizeof(security), nullptr, TRUE };
	HANDLE read = nullptr;
	HANDLE write = nullptr;

	// large, so that the program doesn't wait for a slow frame
	if (!CreatePipe(&read, &write, &security, 1 << 20))
		return false;

	SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);

	STARTUPINFOW startup = {};
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdOutput = write;
	startup.hStdError = write;

	std::wstring line = MakeCommandLine(command);
	PROCESS_INFORMATION process = {};

	const BOOL isStarted = CreateProcessW(command.program.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);

	CloseHandle(write);

	if (!isStarted)
	{
		CloseHandle(read);

		const std::u8string name = command.program.filename().u8string();
		lines.push_back(std::format("error: {} could not be started", std::string(name.begin(), name.end())));

		return false;
	}

	CloseHandle(process.hThread);
	m_process = process.hProcess;
	m_output = read;

	return true;
}

void EditorImport::Read(std::vector<std::string>& lines)
{
	DWORD available = 0;

	while (PeekNamedPipe(m_output, nullptr, 0, nullptr, &available, nullptr) && available > 0)
	{
		char buffer[4096];
		DWORD count = 0;

		if (!ReadFile(m_output, buffer, (std::min)(available, static_cast<DWORD>(sizeof(buffer))), &count, nullptr) || count == 0)
			break;

		for (DWORD i = 0; i < count; i++)
			if (buffer[i] == '\n')
				lines.push_back(std::exchange(m_partial, {}));
			else if (buffer[i] != '\r')
				m_partial += buffer[i];
	}
}

void EditorImport::Close()
{
	if (m_process != nullptr)
		CloseHandle(m_process);

	if (m_output != nullptr)
		CloseHandle(m_output);

	m_process = nullptr;
	m_output = nullptr;
}
