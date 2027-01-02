#pragma once
#include "Includes/CppIncludes.h"
#include "Ui/UiSystem.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

class EditorApplication;

// "Editor.exe <folder> -check-ui": opens each UI document of a copy of the folder, saves it unchanged, changes it,
// saves and loads it again, undoes everything and compares the bytes. Then takes pictures. One step at a time, as
// frames go by
class EditorUiCheck
{
public:
	EditorUiCheck(EditorApplication& application, std::filesystem::path pictures, const std::filesystem::path& source);

public:
	void Update();

private:
	void AddDocument(const std::filesystem::path& path);
	void AddPictures(const std::filesystem::path& path);

	void Open(const std::filesystem::path& path);
	void SaveUnchanged();
	void Edit();
	void Drag();
	void SaveAndLoad();
	void CompareLoaded();
	void UndoAll();
	void Picture(const char* name);
	void Finish();

	// computed values of an element and all in it
	std::string Describe(const UiElement& element) const;
	std::map<std::filesystem::path, std::string> ReadFiles() const;

	void Expect(bool isRight, const std::string& what);
	void Print(const std::string& text) const;

private:
	EditorApplication& m_application;
	std::filesystem::path m_pictures;
	std::filesystem::path m_folder; // the copy
	std::vector<std::function<void()>> m_steps;
	std::map<std::filesystem::path, std::string> m_original;
	UiDocument m_loaded; // from the disk, to compare with the preview
	size_t m_step = 0;
	unsigned int m_waitedFrames = 0;
	unsigned int m_failed = 0;
};
