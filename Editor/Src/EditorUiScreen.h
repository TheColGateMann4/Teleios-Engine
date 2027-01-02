#pragma once
#include "EditorProject.h"

#include <functional>
#include <optional>
#include <string>

// the field "document" of a UiDocument component in the inspector: a picker of the .rml files of the project and a
// button which opens the file in the UI editor
struct EditorUiScreen
{
	const EditorProject* project = nullptr;
	std::function<void(const std::string& document)> open;

	// the picked path, relative to the project. 'search' is the text of the picker
	std::optional<std::string> Draw(const std::string& current, std::string& search) const;
};
