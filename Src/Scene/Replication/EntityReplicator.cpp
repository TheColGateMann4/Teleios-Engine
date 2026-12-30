#include "EntityReplicator.h"

#include "Macros/ErrorMacros.h"
#include "Scene/Replication/SceneEntityReplicator.h"

float EntityReplicatorOptions::GetSendInterval() const
{
	return m_sendInterval;
}

float EntityReplicatorOptions::GetInterpolationDelay() const
{
	return m_interpolationDelay;
}

float EntityReplicatorOptions::GetSnapDistance() const
{
	return m_snapDistance;
}

std::uint32_t EntityReplicatorOptions::GetMaxRemoteEntities() const
{
	return m_maxRemoteEntities;
}

std::size_t EntityReplicatorOptions::GetMaxSpawnDataSize() const
{
	return m_maxSpawnDataSize;
}

void EntityReplicatorOptions::SetSendInterval(float interval)
{
	THROW_INTERNAL_ERROR_IF("Send interval has to be positive", !(interval > 0.0f) || !std::isfinite(interval));
	m_sendInterval = interval;
}

void EntityReplicatorOptions::SetInterpolationDelay(float delay)
{
	THROW_INTERNAL_ERROR_IF("Interpolation delay can't be negative", !(delay >= 0.0f) || !std::isfinite(delay));
	m_interpolationDelay = delay;
}

void EntityReplicatorOptions::SetSnapDistance(float distance)
{
	THROW_INTERNAL_ERROR_IF("Snap distance has to be positive", !(distance > 0.0f));
	m_snapDistance = distance;
}

void EntityReplicatorOptions::SetMaxRemoteEntities(std::uint32_t maxEntities)
{
	m_maxRemoteEntities = maxEntities;
}

void EntityReplicatorOptions::SetMaxSpawnDataSize(std::size_t size)
{
	m_maxSpawnDataSize = size;
}

std::unique_ptr<EntityReplicator> EntityReplicator::Create(Scene& scene, NetworkEndpoint& endpoint, const EntityReplicatorOptions& options)
{
	return std::make_unique<SceneEntityReplicator>(scene, endpoint, options);
}
