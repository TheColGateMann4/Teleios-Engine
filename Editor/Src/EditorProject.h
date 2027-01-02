#pragma once
#include "Assets/AssetIndex.h"
#include "Includes/CppIncludes.h"
#include "Serialization/TypeSchema.h"

#include <filesystem>

// the folder of a game: .types files with its component types, scenes and imported assets
struct EditorProject
{
	std::filesystem::path root;
	std::vector<std::filesystem::path> scenes; // sorted
	std::vector<std::filesystem::path> types;
	std::vector<std::filesystem::path> documents; // of the UI (.rml), sorted
	std::filesystem::path contentFolder; // of the imported assets, empty if there is none
};

namespace EditorProjects
{
	// the folder itself, or for a scene the nearest folder above it with an asset list or a .types file, else its own
	std::filesystem::path FindRoot(const std::filesystem::path& fileOrFolder);

	// build and package folders are not searched
	EditorProject Scan(const std::filesystem::path& root);

	// one schema of all .types files, a name which two of them have is taken from the first. Never throws for bad files
	TypeSchema LoadTypes(const EditorProject& project, std::vector<std::string>& issues);

	// why the content folder can't be used by the editor, empty if it can. The renderer needs the sky picture of the
	// engine, which every game imports
	std::string CheckContent(const std::filesystem::path& contentFolder);
}

// what the editor remembers between runs, in a file of the user
class EditorSettings
{
public:
	static constexpr size_t maxRecent = 10;

	// %LOCALAPPDATA%/Teleios Editor
	static std::filesystem::path GetDefaultFolder();

	explicit EditorSettings(std::filesystem::path folder);

public:
	const std::filesystem::path& GetFolder() const;
	const std::vector<std::filesystem::path>& GetRecent() const; // the latest first

	// saves at once. A file which can't be written only loses the list
	void AddRecent(const std::filesystem::path& path);

private:
	std::filesystem::path m_folder;
	std::vector<std::filesystem::path> m_recent;
};
