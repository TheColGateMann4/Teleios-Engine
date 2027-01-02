#include "EditorDialogs.h"
#include "Includes/WRLNoWarnings.h"

#include <shobjidl.h>

namespace
{
	// what the files of a dialog are
	enum class Files
	{
		Folder,
		Scenes,
		UiDocuments,
		Both, // to open
		Worlds
	};

	std::optional<std::filesystem::path> Show(IFileDialog* dialog, HWND owner, const std::filesystem::path& folder, DWORD addedOptions, Files files)
	{
		DWORD options = 0;
		dialog->GetOptions(&options);
		dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | addedOptions);

		if (files == Files::Scenes)
		{
			const COMDLG_FILTERSPEC filter[] = { { L"Scenes", L"*.scene" }, { L"All files", L"*.*" } };
			dialog->SetFileTypes(2, filter);
			dialog->SetDefaultExtension(L"scene");
		}
		else if (files == Files::UiDocuments)
		{
			const COMDLG_FILTERSPEC filter[] = { { L"UI documents", L"*.rml" }, { L"All files", L"*.*" } };
			dialog->SetFileTypes(2, filter);
			dialog->SetDefaultExtension(L"rml");
		}
		else if (files == Files::Both)
		{
			const COMDLG_FILTERSPEC filter[] = { { L"Scenes, worlds and UI documents", L"*.scene;*.data;*.rml" }, { L"All files", L"*.*" } };
			dialog->SetFileTypes(2, filter);
		}
		else if (files == Files::Worlds)
		{
			const COMDLG_FILTERSPEC filter[] = { { L"Worlds", L"*.data" }, { L"All files", L"*.*" } };
			dialog->SetFileTypes(2, filter);
			dialog->SetDefaultExtension(L"data");
		}

		if (!folder.empty())
		{
			Microsoft::WRL::ComPtr<IShellItem> item;

			if (SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&item))))
				dialog->SetFolder(item.Get());
		}

		Microsoft::WRL::ComPtr<IShellItem> result;
		PWSTR name = nullptr;

		// fails if the user cancels
		if (FAILED(dialog->Show(owner)) || FAILED(dialog->GetResult(&result)) || FAILED(result->GetDisplayName(SIGDN_FILESYSPATH, &name)))
			return std::nullopt;

		const std::filesystem::path path = name;
		CoTaskMemFree(name);

		return path;
	}

	std::optional<std::filesystem::path> ShowDialog(REFCLSID type, HWND owner, const std::filesystem::path& folder, DWORD options, Files files)
	{
		Microsoft::WRL::ComPtr<IFileDialog> dialog;

		if (FAILED(CoCreateInstance(type, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
			return std::nullopt;

		return Show(dialog.Get(), owner, folder, options, files);
	}
}

std::optional<std::filesystem::path> EditorDialogs::OpenScene(HWND owner, const std::filesystem::path& folder)
{
	return ShowDialog(CLSID_FileOpenDialog, owner, folder, FOS_FILEMUSTEXIST, Files::Both);
}

std::optional<std::filesystem::path> EditorDialogs::SaveScene(HWND owner, const std::filesystem::path& folder)
{
	return ShowDialog(CLSID_FileSaveDialog, owner, folder, FOS_OVERWRITEPROMPT, Files::Scenes);
}

std::optional<std::filesystem::path> EditorDialogs::SaveDocument(HWND owner, const std::filesystem::path& folder)
{
	return ShowDialog(CLSID_FileSaveDialog, owner, folder, FOS_OVERWRITEPROMPT, Files::UiDocuments);
}

std::optional<std::filesystem::path> EditorDialogs::OpenWorld(HWND owner, const std::filesystem::path& folder)
{
	return ShowDialog(CLSID_FileOpenDialog, owner, folder, FOS_FILEMUSTEXIST, Files::Worlds);
}

std::optional<std::filesystem::path> EditorDialogs::SaveWorld(HWND owner, const std::filesystem::path& folder)
{
	return ShowDialog(CLSID_FileSaveDialog, owner, folder, FOS_OVERWRITEPROMPT, Files::Worlds);
}

std::optional<std::filesystem::path> EditorDialogs::OpenFolder(HWND owner, const std::filesystem::path& folder)
{
	return ShowDialog(CLSID_FileOpenDialog, owner, folder, FOS_PICKFOLDERS, Files::Folder);
}
