#pragma once
#include "Application.h"
#include "WorldGrass.h"
#include "WorldSession.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

// a map of 8x8 regions of 256 m with terrain, which is loaded around the camera and the car. "Sandbox.exe -world".
// The world is made from code on the first start, see WorldBuilder.h
// V drives the car (W, S, A, D and Space), T teleports to the next place, R puts the car back on the road
// "-cross" drives the car along the main road over seven regions at 25 m/s while the camera flies at 50 m/s, measures
// the frames and prints what it found, "-trips <n>" then jumps along the road n times and prints the memory,
// "-stand <seconds>" measures without moving. "-quit" ends after the measurement ("-exit" is that of "-report").
// "-at x,above,z,yaw,pitch" places the camera, "-radius load,unload" sets the radii, "-far <metres>" the far plane,
// "-nofog" and "-nograss" leave them out
class WorldSampleApplication : public Application
{
public:
	WorldSampleApplication(unsigned int width, unsigned int height, const char* name, std::string_view commandLine);

public:
	// numbers of the world, for "-report"
	std::string GetReportDetails() const;

protected:
	virtual void InitializeScene() override;
	virtual void OnFixedUpdate(float fixedDeltaTime) override;
	virtual void OnUpdate(float deltaTime) override;

private: // one measured frame
	struct Frame
	{
		float work = 0.0f; // CPU without waits, in milliseconds
		float running = 0.0f; // milliseconds in which the main thread had a processor, the rest it waited or Windows paused it
		float time = 0.0f; // since the start of the measuring, in seconds
		float cameraX = 0.0f;
		unsigned int loads = 0;
		unsigned int unloads = 0;
		std::string steps; // the longest ones, only of long frames
	};

private: // helpers
	void CreateEnvironment();

	// jumps there: loads what is near at once. With the car it goes along
	void Teleport(DirectX::XMFLOAT3 position, float yaw, float pitch, bool takesCar);
	void SetCamera(DirectX::XMFLOAT3 position, float yaw, float pitch);
	void SetPoints();
	DirectX::XMFLOAT3 GetCameraPosition();

	void ReadKeys();
	void FollowCar(float deltaTime);
	void StartCross();
	void UpdateCross(float deltaTime);
	void RecordFrame(float deltaTime);
	void PrintMeasurement(const char* title);
	void UpdateTrips();
	void DrawPanel();

private:
	// of the command line
	bool m_isCross = false;
	bool m_isExiting = false;
	bool m_hasGrass = true;
	bool m_hasFog = true;
	float m_standDuration = 0.0f;
	int m_trips = 0;
	float m_farZ = 450.0f;
	float m_loadRadius = WorldSession::loadRadius;
	float m_unloadRadius = WorldSession::unloadRadius;
	std::string m_place;

	std::unique_ptr<WorldSession> m_session;
	WorldGrass m_grass;

	bool m_isDriving = false;
	VehicleInput m_input;
	float m_followYaw = 0.0f;
	int m_placeIndex = 0;

	// of "-cross"
	float m_crossDistance = 0.0f; // which the camera has flown
	float m_crossTime = 0.0f;
	float m_cameraHeight = 0.0f;
	float m_farthestFromRoad = 0.0f;
	bool m_isCrossing = false;

	// measuring
	std::vector<Frame> m_frames;
	std::uint64_t m_lastCycles = 0; // of this thread and of the clock, when the last frame was recorded
	std::uint64_t m_lastClock = 0;
	float m_warmUp = 3.0f;
	float m_measuredTime = 0.0f;
	bool m_isMeasuring = false;
	unsigned int m_lastLoads = 0;
	unsigned int m_lastUnloads = 0;
	double m_gpuSum = 0.0;
	float m_gpuMaximum = 0.0f;
	unsigned int m_gpuCount = 0;

	double m_firstLoadMilliseconds = 0.0;
	double m_startMemory = 0.0;

	// of "-trips"
	int m_tripStep = -1;
	int m_tripFrames = 0;
};
