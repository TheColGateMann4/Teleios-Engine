#pragma once
#include "Application.h"
#include "LevelSampleCheck.h"

class Prefab;

// a level which comes from a file, see LevelSampleBuilder. The code only adds controls, the panel and spawning.
// With "-check" it also loads the level as a server does, compares both and ends with exit code 0 or 1
class LevelSampleApplication : public Application
{
public:
	LevelSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine);

public:
	// for "-report"
	std::string GetReportDetails() const;

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;

private:
	SceneLoadContext GetLoadContext();

	// after a load, which keeps the aspect ratio of the file
	void FitCamera();

	void SpawnCrate();

	// saves the level, removes it and loads the file into its place
	void SaveAndLoad();

	// one frame of "-check": what the keys do, then the comparison with a server
	void RunCheck();
	void DrawPanel();

private:
	std::shared_ptr<Prefab> m_crate;
	bool m_isCheck = false;

	LevelCheck m_check; // of the level as loaded
	bool m_isSavedAsFile = false;
	bool m_isReloadSame = false; // the last loaded level saves to the bytes it was loaded from
	unsigned int m_checkFrame = 0;

	std::vector<std::string> m_issues; // of the last load
	std::size_t m_saveIssueCount = 0;
	float m_loadMilliseconds = 0.0f;
	float m_saveMilliseconds = 0.0f;
	float m_reloadMilliseconds = 0.0f;
	unsigned int m_spawned = 0;
};
