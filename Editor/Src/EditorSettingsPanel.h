#pragma once
#include "EditorSceneSettings.h"

// the window with the settings of the scene: environment and post process
class EditorSettingsPanel
{
public:
	static constexpr const char* name = "Scene settings";

public:
	void Draw(EditorDocument& document);

private:
	// changes of one field while the mouse is held are one step of undo
	std::uint64_t GetMergeKey(const std::string& path) const;

private:
	std::uint64_t m_gesture = 0;
};
