#include "EditorApplication.h"

#include "Error/ErrorHandler.h"
#include "System/ContentPaths.h"
#include "System/Log.h"

#include <objbase.h>
#include <shellapi.h>

#include <cmath>
#include <cstdio>
#include <cwchar>
#include <format>

namespace
{
	struct Arguments
	{
		EditorOptions options;
		unsigned int width = 0;
		unsigned int height = 0;
	};

	std::string ToText(const std::filesystem::path& path)
	{
		const std::u8string text = path.u8string();

		return std::string(text.begin(), text.end());
	}

	// "[folder, .scene or .rml] [-check | -check-ui] [-pictures folder] [-settings folder] [-size 1280x720] [-restore copy]". Paths are taken from the
	// working directory the program was started in
	Arguments ParseArguments()
	{
		Arguments arguments;

		int count = 0;
		wchar_t** words = CommandLineToArgvW(GetCommandLineW(), &count);

		for (int i = 1; words != nullptr && i < count; i++)
		{
			const std::wstring word = words[i];
			const bool hasValue = i + 1 < count;

			if (word == L"-check")
				arguments.options.isCheck = true;
			else if (word == L"-check-ui")
				arguments.options.isCheck = arguments.options.isUiCheck = true;
			else if (word == L"-pictures" && hasValue)
				arguments.options.pictures = std::filesystem::absolute(words[++i]);
			else if (word == L"-settings" && hasValue)
				arguments.options.settingsFolder = std::filesystem::absolute(words[++i]);
			else if (word == L"-restore" && hasValue)
				arguments.options.restore = std::filesystem::absolute(words[++i]);
			else if (word == L"-size" && hasValue)
				swscanf_s(words[++i], L"%ux%u", &arguments.width, &arguments.height);
			else if (!word.starts_with(L"-"))
				arguments.options.open = std::filesystem::absolute(word).lexically_normal();
		}

		LocalFree(words);

		return arguments;
	}

	std::filesystem::path GetExecutableFolder()
	{
		std::wstring executable(32768, L'\0');
		executable.resize(GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size())));

		return std::filesystem::path(executable).parent_path();
	}

	// a check prints to the standard output of whoever started it
	void AttachOutput()
	{
		const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);

		if (output != nullptr && output != INVALID_HANDLE_VALUE && GetFileType(output) != FILE_TYPE_UNKNOWN)
			return;

		if (AttachConsole(ATTACH_PARENT_PROCESS))
		{
			FILE* console = nullptr;
			freopen_s(&console, "CONOUT$", "w", stdout);
		}
	}

	int Run(Arguments arguments)
	{
		// the project comes first: the renderer loads assets before there is an application
		EditorProject project;
		std::string problem;

		if (!arguments.options.open.empty())
		{
			std::error_code error;

			if (std::filesystem::exists(arguments.options.open, error))
				project = EditorProjects::Scan(EditorProjects::FindRoot(arguments.options.open));
			else
			{
				problem = std::format("{} doesn't exist", ToText(arguments.options.open));
				arguments.options.open.clear();
			}
		}

		if (!project.contentFolder.empty())
		{
			if (std::string unusable = EditorProjects::CheckContent(project.contentFolder); unusable.empty())
				ContentPaths::SetContentFolder(ToText(project.contentFolder));
			else
			{
				Log::Write(LogLevel::Warning, "editor", unusable);
				project.contentFolder.clear();
			}
		}

		if (!project.root.empty())
			ContentPaths::SetAssetRoot(ToText(project.root));

		if (!problem.empty())
			Log::Write(LogLevel::Warning, "editor", problem);

		// real pixels, also for the sizes taken from the screen
		SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

		if (arguments.width == 0 || arguments.height == 0)
		{
			arguments.width = static_cast<unsigned int>(std::round(GetSystemMetrics(SM_CXSCREEN) * 0.8));
			arguments.height = static_cast<unsigned int>(std::round(GetSystemMetrics(SM_CYSCREEN) * 0.85));
		}

		EditorApplication application(arguments.width, arguments.height, std::move(project), std::move(arguments.options));

		return application.Run();
	}
}

int WINAPI WinMain
(
	_In_ HINSTANCE,
	_In_opt_ HINSTANCE,
	_In_ LPSTR,
	_In_ int
)
{
	Arguments arguments = ParseArguments();
	const bool isCheck = arguments.options.isCheck;
	const std::filesystem::path folder = GetExecutableFolder();

	Log::Open(folder / "Logs" / "Editor.log");

	// shaders and the imported files are found from there
	SetCurrentDirectoryW(folder.c_str());

#ifdef _DEBUG
	ContentPaths::SetShaderFolder("../../Src/Shaders/");
	ContentPaths::SetContentFolder("../Content/");
#endif

	// a check leaves the settings of the user alone
	if (arguments.options.settingsFolder.empty())
		arguments.options.settingsFolder = isCheck ? std::filesystem::temp_directory_path() / std::format("TeleiosEditorSettings-{}", GetCurrentProcessId())
			: EditorSettings::GetDefaultFolder();

	if (isCheck)
		AttachOutput();

	// for the dialogs of files
	const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

	const auto showError = [isCheck](const std::string& text)
		{
			Log::Write(LogLevel::Error, "editor", text);

			if (isCheck)
			{
				std::printf("error: %s\n", text.c_str());
				std::fflush(stdout);
			}
			else
				MessageBoxA(nullptr, text.c_str(), "Teleios Editor", MB_OK | MB_ICONERROR);
		};

	int exitCode = EXIT_FAILURE;

	try
	{
		exitCode = Run(std::move(arguments));
	}
	catch (const ErrorHandler::Exception& exception)
	{
		showError(exception.what());
	}
	catch (const std::exception& exception)
	{
		showError(exception.what());
	}

	if (SUCCEEDED(com))
		CoUninitialize();

	Log::Write(LogLevel::Info, "editor", "ended with exit code " + std::to_string(exitCode));
	Log::Close();

	return exitCode;
}
