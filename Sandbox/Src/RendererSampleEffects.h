#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Graphics/RenderGraph/RenderStage.h"

#include <array>
#include <memory>
#include <string_view>

class Graphics;
class Scene;
class FullscreenEffectPass;
class RendererEchoPass;

// the passes of the renderer sample, in the order in which the frame runs them
enum class RendererEffect
{
	Snow,
	Outline,
	Sonar,
	Shockwave,
	Echo, // added and removed, the others stay and are turned off and on
	Streaks,
	Scan,

	Count
};

// creates the passes of the sample, turns them on and off and writes their values
class RendererSampleEffects
{
public:
	static constexpr size_t count = static_cast<size_t>(RendererEffect::Count);

	struct Info
	{
		const char* name; // also of "-effects"
		const char* description;
		const char* stage;
		float strength;
		float maximum;
	};

public:
	// adds the passes, all of them off
	void Create(Graphics& graphics);

	void Set(Graphics& graphics, RendererEffect effect, bool isOn);
	bool IsOn(RendererEffect effect) const;

	float GetStrength(RendererEffect effect) const;
	void SetStrength(RendererEffect effect, float strength);

	// writes the constants of the effects which are on. 'burst' is where sonar and shockwave start
	void Update(Graphics& graphics, Scene& scene, float deltaTime, DirectX::XMFLOAT3 burst);

	static const Info& GetInfo(RendererEffect effect);
	// Count if no effect has the name
	static RendererEffect Find(std::string_view name);

private:
	std::shared_ptr<FullscreenEffectPass> AddEffect(Graphics& graphics, RendererEffect effect, RenderStage stage);

private:
	std::array<std::shared_ptr<FullscreenEffectPass>, count> m_effects; // none for the echo
	std::shared_ptr<RendererEchoPass> m_echo; // only while it is added
	std::array<float, count> m_strengths = {};
	std::array<float, count> m_times = {}; // since it was turned on
};
