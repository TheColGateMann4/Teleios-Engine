#include "RendererSampleEffects.h"

#include "RendererEchoPass.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/RenderGraph/RenderPass/Fullscreen/FullscreenEffectPass.h"
#include "Scene/Scene.h"
#include "Scene/Components/CameraComponent.h"

#include <algorithm>
#include <cmath>

namespace
{
	using Float = DynamicConstantBuffer::ElementType;

	constexpr RendererSampleEffects::Info infos[RendererSampleEffects::count] =
	{
		{ "snow", "Snow on what looks up", "AfterGBuffer", 0.5f, 1.0f },
		{ "outline", "Outlines from depth and normals", "AfterOpaque", 0.85f, 1.0f },
		{ "sonar", "Sonar wave, reads albedo and material", "AfterOpaque", 0.7f, 2.0f },
		{ "shockwave", "Shock wave", "AfterScene", 0.02f, 0.06f },
		{ "echo", "Echo of bright things (own pass)", "AfterScene", 0.9f, 0.98f },
		{ "streaks", "Lens streaks", "AfterUpscaling", 0.5f, 2.0f },
		{ "scan", "Vignette and scan lines", "AfterPostProcess", 0.6f, 1.0f }
	};

	constexpr float sonarInterval = 4.0f;
	constexpr float sonarReach = 22.0f;
	constexpr float shockwaveInterval = 2.5f;

	size_t ToIndex(RendererEffect effect)
	{
		return static_cast<size_t>(effect);
	}

	// of the screen in uv, and false behind the camera
	bool Project(const CameraComponent& camera, DirectX::XMFLOAT3 position, DirectX::XMFLOAT2& uv)
	{
		const DirectX::XMMATRIX viewProjection = DirectX::XMMatrixMultiply(camera.view, camera.jitteredProjection);
		DirectX::XMFLOAT4 clip;
		DirectX::XMStoreFloat4(&clip, DirectX::XMVector3Transform(DirectX::XMLoadFloat3(&position), viewProjection));

		if (clip.w <= 0.1f)
			return false;

		uv = { 0.5f + 0.5f * clip.x / clip.w, 0.5f - 0.5f * clip.y / clip.w };

		return true;
	}
}

const RendererSampleEffects::Info& RendererSampleEffects::GetInfo(RendererEffect effect)
{
	return infos[ToIndex(effect)];
}

RendererEffect RendererSampleEffects::Find(std::string_view name)
{
	const auto found = std::ranges::find(infos, name, [](const Info& info) { return std::string_view(info.name); });

	return static_cast<RendererEffect>(found - std::begin(infos));
}

std::shared_ptr<FullscreenEffectPass> RendererSampleEffects::AddEffect(Graphics& graphics, RendererEffect effect, RenderStage stage)
{
	FullscreenEffectDescription description;
	DynamicConstantBuffer::Layout layout;

	// the layouts have to match the constants of the shaders
	switch (effect)
	{
		case RendererEffect::Snow:
			description.shader = L"PS_RendererSnow";
			description.name = "Snow";
			description.readsSceneColor = true; // the albedo at this stage
			description.readsDepth = true;
			description.readsNormals = true;
			layout.Add<Float::Float3>("color");
			layout.Add<Float::Float>("amount");
			break;

		case RendererEffect::Outline:
			description.shader = L"PS_RendererOutline";
			description.name = "Outline";
			description.readsDepth = true;
			description.readsNormals = true;
			description.blending = EffectBlending::Alpha;
			layout.Add<Float::Float3>("color");
			layout.Add<Float::Float>("thickness");
			layout.Add<Float::Float>("depthThreshold");
			layout.Add<Float::Float>("normalThreshold");
			layout.Add<Float::Float>("strength");
			break;

		case RendererEffect::Sonar:
			description.shader = L"PS_RendererSonar";
			description.name = "Sonar";
			description.readsDepth = true;
			description.readsNormals = true;
			description.readsAlbedo = true;
			description.readsMaterial = true;
			description.blending = EffectBlending::Additive;
			layout.Add<Float::Float3>("center");
			layout.Add<Float::Float>("radius");
			layout.Add<Float::Float3>("waveColor");
			layout.Add<Float::Float>("strength");
			break;

		case RendererEffect::Shockwave:
			description.shader = L"PS_RendererShockwave";
			description.name = "Shockwave";
			description.readsSceneColor = true;
			layout.Add<Float::Float2>("center");
			layout.Add<Float::Float>("radius");
			layout.Add<Float::Float>("strength");
			layout.Add<Float::Float>("width");
			break;

		case RendererEffect::Streaks:
			description.shader = L"PS_RendererStreaks";
			description.name = "Streaks";
			description.readsSceneColor = true;
			description.blending = EffectBlending::Additive;
			layout.Add<Float::Float3>("tint");
			layout.Add<Float::Float>("strength");
			layout.Add<Float::Float>("threshold");
			layout.Add<Float::Float>("length");
			break;

		case RendererEffect::Scan:
			description.shader = L"PS_RendererScan";
			description.name = "Vignette and scan";
			description.blending = EffectBlending::Multiply;
			layout.Add<Float::Float>("vignette");
			layout.Add<Float::Float>("lines");
			layout.Add<Float::Float>("lineHeight");
			break;
	}

	description.constants = std::move(layout);

	auto pass = std::make_shared<FullscreenEffectPass>(graphics, std::move(description));
	pass->SetEnabled(false);
	graphics.GetRenderer().AddPass(stage, pass);

	return pass;
}

void RendererSampleEffects::Create(Graphics& graphics)
{
	for (size_t i = 0; i < count; i++)
		m_strengths[i] = infos[i].strength;

	const auto add = [&](RendererEffect effect, RenderStage stage)
		{
			m_effects[ToIndex(effect)] = AddEffect(graphics, effect, stage);
		};

	add(RendererEffect::Snow, RenderStage::AfterGBuffer);
	add(RendererEffect::Outline, RenderStage::AfterOpaque);
	add(RendererEffect::Sonar, RenderStage::AfterOpaque);
	add(RendererEffect::Shockwave, RenderStage::AfterScene);
	add(RendererEffect::Streaks, RenderStage::AfterUpscaling);
	add(RendererEffect::Scan, RenderStage::AfterPostProcess);

	// values which stay
	{
		DynamicConstantBuffer::Data& snow = m_effects[ToIndex(RendererEffect::Snow)]->GetConstants();
		*snow.Get<Float::Float3>("color") = { 0.85f, 0.88f, 0.95f };

		DynamicConstantBuffer::Data& outline = m_effects[ToIndex(RendererEffect::Outline)]->GetConstants();
		*outline.Get<Float::Float3>("color") = { 0.0f, 0.0f, 0.0f };
		*outline.Get<Float::Float>("depthThreshold") = 0.01f;
		*outline.Get<Float::Float>("normalThreshold") = 0.8f;

		DynamicConstantBuffer::Data& sonar = m_effects[ToIndex(RendererEffect::Sonar)]->GetConstants();
		*sonar.Get<Float::Float3>("waveColor") = { 0.1f, 0.9f, 0.7f };

		DynamicConstantBuffer::Data& streaks = m_effects[ToIndex(RendererEffect::Streaks)]->GetConstants();
		*streaks.Get<Float::Float3>("tint") = { 0.35f, 0.55f, 1.0f };
		*streaks.Get<Float::Float>("threshold") = 1.2f;
		*streaks.Get<Float::Float>("length") = 0.08f;
	}
}

void RendererSampleEffects::Set(Graphics& graphics, RendererEffect effect, bool isOn)
{
	if (IsOn(effect) == isOn)
		return;

	m_times[ToIndex(effect)] = 0.0f;

	if (effect != RendererEffect::Echo)
	{
		m_effects[ToIndex(effect)]->SetEnabled(isOn);
		return;
	}

	// a pass which was initialized can't be added again, so each time it is a new one
	if (isOn)
	{
		m_echo = std::make_shared<RendererEchoPass>(graphics);
		graphics.GetRenderer().AddPass(RenderStage::AfterScene, m_echo);
	}
	else
	{
		graphics.GetRenderer().RemovePass(*m_echo);
		m_echo.reset();
	}
}

bool RendererSampleEffects::IsOn(RendererEffect effect) const
{
	if (effect == RendererEffect::Echo)
		return m_echo != nullptr;

	return m_effects[ToIndex(effect)]->IsEnabled();
}

float RendererSampleEffects::GetStrength(RendererEffect effect) const
{
	return m_strengths[ToIndex(effect)];
}

void RendererSampleEffects::SetStrength(RendererEffect effect, float strength)
{
	m_strengths[ToIndex(effect)] = std::clamp(strength, 0.0f, infos[ToIndex(effect)].maximum);
}

void RendererSampleEffects::Update(Graphics& graphics, Scene& scene, float deltaTime, DirectX::XMFLOAT3 burst)
{
	for (float& time : m_times)
		time += deltaTime;

	const auto constants = [&](RendererEffect effect) -> DynamicConstantBuffer::Data&
		{
			return m_effects[ToIndex(effect)]->GetConstants();
		};

	const auto strength = [&](RendererEffect effect)
		{
			return m_strengths[ToIndex(effect)];
		};

	*constants(RendererEffect::Snow).Get<Float::Float>("amount") = strength(RendererEffect::Snow);

	{
		DynamicConstantBuffer::Data& outline = constants(RendererEffect::Outline);
		*outline.Get<Float::Float>("strength") = strength(RendererEffect::Outline);

		// as wide on every resolution
		*outline.Get<Float::Float>("thickness") = (std::max)(1.0f, static_cast<float>(graphics.GetRenderHeight()) / 900.0f);
	}

	{
		const float phase = std::fmod(m_times[ToIndex(RendererEffect::Sonar)], sonarInterval) / sonarInterval;

		DynamicConstantBuffer::Data& sonar = constants(RendererEffect::Sonar);
		*sonar.Get<Float::Float3>("center") = burst;
		*sonar.Get<Float::Float>("radius") = phase * sonarReach;
		*sonar.Get<Float::Float>("strength") = strength(RendererEffect::Sonar) * (1.0f - phase);
	}

	{
		const float phase = std::fmod(m_times[ToIndex(RendererEffect::Shockwave)], shockwaveInterval) / shockwaveInterval;

		DirectX::XMFLOAT2 center = { 0.5f, 0.5f };
		const bool isInFront = Project(scene.GetActiveCameraComponent(), burst, center);

		DynamicConstantBuffer::Data& shockwave = constants(RendererEffect::Shockwave);
		*shockwave.Get<Float::Float2>("center") = center;
		*shockwave.Get<Float::Float>("radius") = phase * 1.2f;
		*shockwave.Get<Float::Float>("width") = 0.05f + 0.08f * phase;
		*shockwave.Get<Float::Float>("strength") = isInFront ? strength(RendererEffect::Shockwave) * (1.0f - phase) : 0.0f;
	}

	*constants(RendererEffect::Streaks).Get<Float::Float>("strength") = strength(RendererEffect::Streaks);

	{
		DynamicConstantBuffer::Data& scan = constants(RendererEffect::Scan);
		*scan.Get<Float::Float>("vignette") = strength(RendererEffect::Scan);
		*scan.Get<Float::Float>("lines") = 0.3f * strength(RendererEffect::Scan);
		*scan.Get<Float::Float>("lineHeight") = (std::max)(3.0f, std::round(static_cast<float>(graphics.GetHeight()) / 270.0f));
	}

	if (m_echo)
		m_echo->SetDecay(strength(RendererEffect::Echo));
}
