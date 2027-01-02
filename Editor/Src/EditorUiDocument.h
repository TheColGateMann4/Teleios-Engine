#pragma once
#include "Ui/UiSource.h"
#include "Ui/UiStyleSource.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// a UI document (.rml) of the editor with its style sheets (.rcss), changed as text, with one history over all of
// them. No ImGui and nothing of the library which shows it
class EditorUiDocument
{
public:
	static constexpr size_t documentFile = 0;
	static constexpr size_t none = static_cast<size_t>(-1);
	static constexpr size_t maxSteps = 1000;

	struct File
	{
		std::filesystem::path path; // empty for a document which was never saved
		std::string text;
		std::string saved; // what the file on the disk holds
		bool isLinked = true; // by the document now
	};

	// where style rules are written: a sheet of the project, or a <style> element of the document
	struct Sheet
	{
		size_t file = documentFile;
		size_t styleElement = none; // index in GetSource().GetElements()
		std::string label;
	};

public:
	// false with the reason in 'problem', and the document stays as it was
	bool Open(const std::filesystem::path& path, std::string& problem);
	// from a small template, without a file. Links are looked for from 'folder'
	void New(const std::filesystem::path& folder);
	void Close();

	bool IsOpen() const;
	const std::filesystem::path& GetPath() const;
	std::filesystem::path GetFolder() const;
	std::string GetName() const;

public: // content
	const UiSource& GetSource() const;
	const std::vector<File>& GetFiles() const;
	// counted up with every change of a text, also by undo
	std::uint64_t GetRevision() const;

	// the sheets which are linked, then the <style> elements, in the order of the document
	std::vector<Sheet> GetSheets() const;
	UiStyleSource GetStyles(const Sheet& sheet) const;
	// line of the file in which the text of the sheet starts, less one
	size_t GetLineOffset(const Sheet& sheet) const;

public: // selection, by the paths of UiSource which stay while others change
	size_t GetSelected() const; // none without one
	void Select(size_t element);

public: // changes. Each is a step of the history, and one which changes nothing is none
	// 'change' edits a copy and returns whether it could. 'selection' is the path which is selected after it.
	// Changes with the same merge key other than 0 which follow each other are one step, such as a drag
	bool Change(const std::function<bool(UiSource& source, std::string& selection)>& change, std::uint64_t mergeKey = 0);
	bool ChangeStyles(const Sheet& sheet, const std::function<bool(UiStyleSource& styles)>& change, std::uint64_t mergeKey = 0);

	bool CanUndo() const;
	bool CanRedo() const;
	void Undo();
	void Redo();
	// undoes the last step and forgets it, for a drag which is taken back
	void Discard();

public: // files
	bool IsModified() const;
	// of the linked files which differ from what is saved, the document first
	std::vector<std::filesystem::path> GetModifiedFiles() const;
	// files which are not as they were read or saved, so someone else wrote them
	std::vector<std::filesystem::path> GetChangedOnDisk() const;

	// writes the files which changed, each into a temporary one first. False with the reason in 'problem'.
	// It does not ask about changes on the disk, see GetChangedOnDisk
	bool Save(std::string& problem);
	// the sheets stay where they are, their links are changed to lead there from the new place
	bool SaveAs(const std::filesystem::path& path, std::string& problem);
	// drops the changes and the history
	bool Reload(std::string& problem);

private:
	// a drag may change several files, such as a rule of a sheet and a style attribute
	struct Step
	{
		std::vector<std::pair<size_t, UiTextEdit>> edits; // by file
		std::string before; // selected
		std::string after;
		std::uint64_t mergeKey = 0;
	};

private:
	bool Commit(size_t file, std::string text, std::string selection, std::uint64_t mergeKey);
	void SetText(size_t file, const std::string& text);
	// reads sheets which are linked now and marks those which are not
	void FindSheets();
	size_t FindFile(const std::filesystem::path& path) const;

private:
	std::vector<File> m_files; // the document first, empty while none is open
	std::filesystem::path m_folder; // of a new document
	UiSource m_source;
	std::string m_selection;
	std::vector<Step> m_steps;
	size_t m_position = 0;
	std::uint64_t m_revision = 1;
	bool m_isMerging = false; // the last step may take more
};
