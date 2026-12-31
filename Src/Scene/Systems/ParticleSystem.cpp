#include "ParticleSystem.h"

#include "Ecs/Registry.h"
#include "Scene/Components/DestroyedComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <algorithm>
#include <cmath>

namespace
{
	DirectX::XMFLOAT3 GetOrigin(const ParticleEmitterInstance& instance)
	{
		return { instance.transform._41, instance.transform._42, instance.transform._43 };
	}

	bool IsInView(const ParticleEmitterInstance& instance, const Frustum& frustum)
	{
		const ParticleBounds& bounds = instance.emitter->GetBounds();

		// the origin counts too, the bounds of a paused emitter stay where they were
		return (!bounds.IsEmpty() && frustum.HasInside(BoundingBox(bounds.min, bounds.max))) || frustum.HasInside(Point{ GetOrigin(instance) });
	}

	// estimate of the particles alive at once
	std::uint32_t GetDemand(const ParticleEmitter& emitter, float lodFactor)
	{
		const ParticleEmitterDescription& description = emitter.GetDescription();

		if (!emitter.IsEmitting())
			return emitter.GetCount();

		const float lifetime = 0.5f * (description.lifetime.min + description.lifetime.max);
		float count = (std::max)(0.0f, description.rate) * lifetime;

		for (const ParticleBurst& burst : description.bursts)
		{
			const float repeats = burst.repeatInterval > 0.0f ? std::ceil(lifetime / burst.repeatInterval) : 1.0f;

			count += static_cast<float>(burst.count) * (std::max)(1.0f, repeats);
		}

		const float wanted = (std::min)(count * lodFactor, static_cast<float>(description.maxParticles));

		return (std::max)(emitter.GetCount(), static_cast<std::uint32_t>(wanted));
	}
}

void ParticleSystem::Update(Registry& registry, float deltaTime, const ParticleView& view, std::vector<Entity>& finished)
{
	m_work.clear();
	m_visible.clear();

	registry.ForEach<ParticleEffectComponent, TransformComponent>([&](Entity entity, ParticleEffectComponent& effect, TransformComponent& transform)
		{
			if (registry.Has<DestroyedComponent>(entity))
				return;

			UpdateEffect(effect, transform.GetWorldTransform());

			for (ParticleEmitterInstance& instance : effect.emitters)
				AddWork(instance, deltaTime, view);
		});

	for (ParticleEmitterInstance& instance : m_detached)
		AddWork(instance, deltaTime, view);

	ApplyLimit();

	m_particleCount = 0;
	m_emitterCount = static_cast<std::uint32_t>(m_work.size());

	for (const Work& work : m_work)
	{
		ParticleEmitterInstance& instance = *work.instance;
		ParticleEmitter& emitter = *instance.emitter;

		if (!instance.isPaused)
		{
			emitter.Update(deltaTime, DirectX::XMLoadFloat4x4(&instance.transform));
			instance.isUpdated = true;
		}

		m_particleCount += emitter.GetCount();

		const ParticleBounds& bounds = emitter.GetBounds();

		if (emitter.GetCount() != 0 && !bounds.IsEmpty() && view.frustum.HasInside(BoundingBox(bounds.min, bounds.max)))
			m_visible.push_back(&emitter);
	}

	registry.ForEach<ParticleEffectComponent>([&](Entity entity, ParticleEffectComponent& effect)
		{
			if (!effect.destroyWhenFinished || !effect.wasStarted || registry.Has<DestroyedComponent>(entity))
				return;

			if (std::ranges::all_of(effect.emitters, [](const ParticleEmitterInstance& instance) { return instance.emitter->IsFinished(); }))
				finished.push_back(entity);
		});

	// finished emitters have no particles, so none of them is in the visible list
	std::erase_if(m_detached, [](const ParticleEmitterInstance& instance) { return instance.emitter->IsFinished(); });
}

void ParticleSystem::Detach(ParticleEffectComponent& effect)
{
	for (ParticleEmitterInstance& instance : effect.emitters)
	{
		instance.emitter->Stop();

		if (!instance.emitter->IsFinished())
			m_detached.push_back(std::move(instance));
	}

	effect.emitters.clear();

	// pointers into the component would dangle
	m_work.clear();
	m_visible.clear();
}

void ParticleSystem::SetMaxParticles(std::uint32_t maxParticles)
{
	m_maxParticles = maxParticles;
}

std::span<const ParticleEmitter* const> ParticleSystem::GetVisibleEmitters() const
{
	return m_visible;
}

std::uint32_t ParticleSystem::GetParticleCount() const
{
	return m_particleCount;
}

std::uint32_t ParticleSystem::GetEmitterCount() const
{
	return m_emitterCount;
}

std::size_t ParticleSystem::GetDetachedCount() const
{
	return m_detached.size();
}

void ParticleSystem::UpdateEffect(ParticleEffectComponent& effect, const DirectX::XMMATRIX& worldTransform)
{
	const std::vector<ParticleEffectDescription::Emitter>& descriptions = effect.description.emitters;
	const bool isNew = effect.emitters.size() != descriptions.size();

	if (isNew)
	{
		effect.emitters.clear();

		for (const ParticleEffectDescription::Emitter& description : descriptions)
		{
			ParticleEmitterInstance& instance = effect.emitters.emplace_back();
			instance.emitter = std::make_unique<ParticleEmitter>(description.description);
		}
	}
	else if (effect.revision != effect.appliedRevision)
	{
		for (std::size_t i = 0; i < descriptions.size(); i++)
			effect.emitters[i].emitter->SetDescription(descriptions[i].description);
	}

	effect.appliedRevision = effect.revision;

	for (std::size_t i = 0; i < descriptions.size(); i++)
	{
		ParticleEmitterInstance& instance = effect.emitters[i];
		ParticleEmitter& emitter = *instance.emitter;

		if (effect.isRestartRequested)
		{
			emitter.Clear();
			emitter.Stop();
			instance.isUpdated = false;
			instance.offscreenTime = 0.0f;
		}

		if (effect.playing && (isNew || effect.isRestartRequested || !effect.appliedPlaying))
			emitter.Play();
		else if (!effect.playing && effect.appliedPlaying)
			emitter.Stop();

		if (effect.isTeleportRequested)
			emitter.Teleport();

		const DirectX::XMFLOAT3& offset = descriptions[i].offset;

		DirectX::XMStoreFloat4x4(&instance.transform, DirectX::XMMatrixTranslation(offset.x, offset.y, offset.z) * worldTransform);
	}

	effect.appliedPlaying = effect.playing;
	effect.wasStarted |= effect.playing;
	effect.isRestartRequested = false;
	effect.isTeleportRequested = false;
}

void ParticleSystem::AddWork(ParticleEmitterInstance& instance, float deltaTime, const ParticleView& view)
{
	ParticleEmitter& emitter = *instance.emitter;

	// one which was never updated has no bounds yet, and has to start
	const bool inView = !instance.isUpdated || IsInView(instance, view.frustum);

	instance.offscreenTime = inView ? 0.0f : instance.offscreenTime + deltaTime;

	const bool wasPaused = instance.isPaused;
	instance.isPaused = emitter.GetDescription().looping && emitter.IsEmitting() && instance.offscreenTime > offscreenPauseDelay;

	// it did not move while nobody was looking
	if (wasPaused && !instance.isPaused)
		emitter.Teleport();

	const DirectX::XMFLOAT3 origin = GetOrigin(instance);
	const float x = origin.x - view.position.x;
	const float y = origin.y - view.position.y;
	const float z = origin.z - view.position.z;
	const float distance = std::sqrt(x * x + y * y + z * z);
	const float lodFactor = GetParticleLodFactor(emitter.GetDescription(), distance);

	m_work.push_back({ &instance, distance, GetDemand(emitter, lodFactor), lodFactor });
}

void ParticleSystem::ApplyLimit()
{
	std::uint64_t demand = 0;

	for (const Work& work : m_work)
		demand += work.demand;

	if (demand <= m_maxParticles)
	{
		for (const Work& work : m_work)
		{
			work.instance->emitter->SetCountLimit(UINT32_MAX);
			work.instance->emitter->SetLodFactor(work.lodFactor);
		}

		return;
	}

	// near ones are served first, so far ones shrink
	std::ranges::stable_sort(m_work, {}, &Work::distance);

	std::uint32_t remaining = m_maxParticles;

	for (const Work& work : m_work)
	{
		const std::uint32_t allotted = (std::min)(work.demand, remaining);
		remaining -= allotted;

		const float part = work.demand > 0 ? static_cast<float>(allotted) / static_cast<float>(work.demand) : 0.0f;

		work.instance->emitter->SetCountLimit(allotted);
		work.instance->emitter->SetLodFactor(work.lodFactor * part);
	}
}
