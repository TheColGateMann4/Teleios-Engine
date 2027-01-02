#pragma once
#include "Application.h"

#include <string>
#include <vector>

// a level whose scene file names endpoints and a UI document with its own, which the game only listens to. The sounds
// of the menu are played by the game. "Sandbox.exe -endpoints", "-demo" types a name, moves to the button and presses it
class EndpointSampleApplication : public Application
{
public:
	EndpointSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine);

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;

private:
	// writes the scene file which an editor would make
	void WriteLevel(const std::string& path);
	void DropBall();
	void AddLine(const std::string& text);
	// hover, click and opening of anything in the menu
	void PlayMenuSound(const EndpointEvent& event);

private:
	UiDocument m_document;
	std::vector<EventSubscription> m_subscriptions;
	std::vector<std::string> m_lines; // what the listeners got, newest last
	std::shared_ptr<AudioClip> m_hoverSound;
	std::shared_ptr<AudioClip> m_clickSound;
	std::shared_ptr<AudioClip> m_openSound;
	std::string m_player = "stranger";
	float m_time = 0.0f;
	bool m_isDemo = false;
	int m_demoStep = 0;
};
