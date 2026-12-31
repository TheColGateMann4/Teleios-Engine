#pragma once
#include "Application.h"
#include "Particles/ParticleDescription.h"
#include "Scene/DayNightCycle.h"

// campfire, explosions, sparks and rain at night. "Sandbox.exe -particles"
// "-stress" starts with 100,000 more particles, "-station <all|campfire|explosion|sparks|rain>" puts the camera there
// "-report <seconds>" prints frame and particle timings of that time, after a warm-up
class ParticleSampleApplication : public Application
{
public:
	ParticleSampleApplication(unsigned int width, unsigned int height, const char* name, const char* commandLine);

protected:
	virtual void InitializeScene() override;
	virtual void OnUpdate(float deltaTime) override;

private:
	enum class Station
	{
		All,
		Campfire,
		Explosion,
		Sparks,
		Rain
	};

	// timings collected for "-report"
	struct Timing
	{
		const char* name = nullptr;
		bool isGpu = false;
		double sum = 0.0;
		float maximum = 0.0f;
		unsigned int samples = 0;
	};

private: // scene
	void CreateGround();
	void CreateCampfire();
	void CreateExplosionSite();
	void CreateSparks();
	void CreateRain();
	void SetStress(bool enabled);

	Entity AddEffect(const char* name, ParticleEffectDescription description, DirectX::XMFLOAT3 position);
	Entity AddLight(const char* name, DirectX::XMFLOAT3 position, float range, bool castsShadows);

private: // update
	void Explode();
	void UpdateExplosions(float deltaTime);
	void UpdateCampfireLight();
	void UpdateRain();
	void SetPlaying(Entity effect, bool playing);
	void DrawPanel();
	void UpdateReport(float deltaTime);
	void AddTiming(const char* name, bool isGpu, const StepStatistics& statistics);
	void PrintReport() const;

private:
	DayNightCycle m_cycle;
	Entity m_camera;
	Station m_station = Station::All;

	Entity m_flames;
	Entity m_fireLight;
	Entity m_flashLight;
	Entity m_sparks;
	Entity m_rain;
	Entity m_splashes;
	Entity m_stress;

	bool m_isCampfireOn = true;
	bool m_isExplosionOn = true;
	bool m_areSparksOn = true;
	bool m_isRainOn = true;
	bool m_startsStressed = false;

	float m_time = 0.0f;
	float m_untilExplosion = 1.0f;
	float m_flashAge = 100.0f;
	unsigned int m_explosionCount = 0;

	// "-report"
	float m_reportDuration = 0.0f; // 0 without a report
	float m_reportTime = 0.0f;
	bool m_isReportDone = false;
	double m_frameSum = 0.0;
	float m_frameMaximum = 0.0f;
	unsigned int m_frameCount = 0;
	unsigned int m_lateFrames = 0;
	unsigned long long m_particleSum = 0;
	std::vector<Timing> m_timings;
};
