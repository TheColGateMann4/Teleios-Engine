#pragma once
#include "Application.h"
#include "NetworkSampleApplicationVisuals.h"
#include "NetworkSampleInterface.h"
#include "NetworkSampleProcesses.h"

// the windowed modes of the networking sample
class NetworkSampleApplication : public Application
{
public:
	NetworkSampleApplication(const NetworkSampleApplication&) = delete;
	NetworkSampleApplication(const NetworkSampleOptions& options, unsigned int width, unsigned int height);
	virtual ~NetworkSampleApplication() = default;

protected:
	virtual void InitializeScene() override;
	virtual void OnFixedUpdate(float fixedDeltaTime) override;
	virtual void OnUpdate(float deltaTime) override;
	virtual void OnLateUpdate(float deltaTime) override;

private: // session
	void StartSession();
	void StopSession();
	void CheckSession();

private: // input
	void HandleKeys();
	void UpdateAim();

private: // actions of keys and windows
	void Spawn(unsigned int count);
	void RemovePointed();
	void Teleport();
	void SendEffect(NetworkSampleEffectKind kind, NetworkSampleSound sound);

private: // scripted runs
	// a bot with a duration also uses most of what a player can, once
	void RunScript(float deltaTime);
	void UpdateDuration();
	void PrintState();
	// wall time since the first frame
	float GetElapsed() const;

private:
	void UpdateTitle();

private:
	NetworkSampleOptions m_options;
	NetworkSampleSettings m_settings;
	NetworkSampleProcesses m_processes;

	// the session uses the visuals, so they are destroyed after it
	std::unique_ptr<NetworkSampleApplicationVisuals> m_visuals;
	std::unique_ptr<NetworkSampleSession> m_session;
	std::unique_ptr<NetworkSampleInterface> m_interface;

	NetworkSampleAim m_aim;
	std::string m_title;

	bool m_isFirstFrame = true;
	bool m_wasRunning = false;
	bool m_isFollowing = false;
	bool m_isExitPosted = false;
	DirectX::XMFLOAT3 m_cameraPosition = {};

	std::chrono::steady_clock::time_point m_startTime;
	float m_readyTime = 0.0f;
	float m_sinceState = 0.0f;
	unsigned int m_scriptStep = 0;
};
