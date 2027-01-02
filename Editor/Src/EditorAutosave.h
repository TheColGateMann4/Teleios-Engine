#pragma once
#include "EditorDocument.h"
#include "EditorWorldDocument.h"

#include <filesystem>
#include <thread>

// copies of unsaved work beside the settings of the editor, which the next start offers after a crash. The file of
// the scene is never written to. Each running editor has a copy of its own, marked as in use by a locked file

struct EditorRecovery
{
	std::filesystem::path copy;
	std::filesystem::path original; // the file of the scene, empty for one which was never saved
	std::filesystem::path project;
	std::vector<std::string> losses; // what a save over the original would lose, see EditorDocument::GetSaveLosses
	std::filesystem::path world; // the world which was open, empty without one
	std::filesystem::path worldCopy; // of its description, empty if it had no unsaved changes
	std::filesystem::file_time_type time;
};

class EditorAutosave
{
public:
	static constexpr float interval = 180.0f; // seconds
	static constexpr size_t maxKept = 5; // of editors which are gone
	static constexpr std::chrono::hours maxAge = std::chrono::hours(14 * 24);

	// 'folder' is made when it is needed
	explicit EditorAutosave(std::filesystem::path folder);
	EditorAutosave(const EditorAutosave&) = delete;
	EditorAutosave& operator=(const EditorAutosave&) = delete;
	// waits for the writing and keeps the copy: also a crash ends here. Discard removes it
	~EditorAutosave();

public:
	// every frame. Writes a copy once the interval went by and there is something unsaved which the last one doesn't
	// have, and removes the copy once there is nothing unsaved. 'canWrite' false while something is dragged
	void Update(EditorDocument& document, const std::filesystem::path& project, float seconds, bool canWrite = true,
		const EditorWorldDocument* world = nullptr);

	// the copy is made at once, the file is written by a thread of its own
	void Write(EditorDocument& document, const std::filesystem::path& project, const EditorWorldDocument* world = nullptr);

	void Discard();
	void Wait();

	// empty without one
	std::filesystem::path GetCopy() const;

public: // copies of editors which are gone, the newest first. Those which are too old or too many are removed
	static std::vector<EditorRecovery> FindRecoveries(const std::filesystem::path& folder);
	static void Remove(const EditorRecovery& recovery);

private:
	bool Lock();

private:
	std::filesystem::path m_folder;
	std::filesystem::path m_base; // of the files, without extension
	void* m_lock = nullptr; // handle of the locked file
	std::jthread m_writer;

	float m_seconds = 0.0f;
	bool m_hasCopy = false;
	std::uint64_t m_state = 0; // of the history at the last copy
	std::uint64_t m_loadCount = 0;
	std::uint64_t m_worldRevision = 0; // at the last copy
};
