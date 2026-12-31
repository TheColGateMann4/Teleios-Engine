#pragma once
#include "Application.h"
#include "Particles/ParticleDescription.h"
#include "Scene/DayNightCycle.h"

// campfire, explosions, sparks and rain at night. "Sandbox.exe -particles"
// "-stress" starts with 100,000 more particles, "-station <all|campfire|explosion|sparks|rain>" puts the camera there
class ParticleSampleApplication : public Application
{
public:
	ParticleSampleApplication(unsigned int width, unsigned int height, const char* name, const char* commandLine);

	// for the report
	std::string GetReportDetails();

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
};
