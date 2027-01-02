#pragma once
#include "Includes/CppIncludes.h"

#include <filesystem>

// the dialogs of Windows, over the given window. Nothing if the user cancels. COM has to be initialized
namespace EditorDialogs
{
	std::optional<std::filesystem::path> OpenScene(HWND owner, const std::filesystem::path& folder);
	std::optional<std::filesystem::path> SaveScene(HWND owner, const std::filesystem::path& folder);
	std::optional<std::filesystem::path> SaveDocument(HWND owner, const std::filesystem::path& folder); // a UI document
	std::optional<std::filesystem::path> OpenWorld(HWND owner, const std::filesystem::path& folder); // a world (.data)
	std::optional<std::filesystem::path> SaveWorld(HWND owner, const std::filesystem::path& folder);
	std::optional<std::filesystem::path> OpenFolder(HWND owner, const std::filesystem::path& folder);
}
