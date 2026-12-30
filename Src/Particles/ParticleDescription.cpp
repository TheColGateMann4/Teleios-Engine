#include "ParticleDescription.h"

float GetParticleLodFactor(const ParticleEmitterDescription& description, float distance)
{
	if (description.lodEndDistance <= 0.0f || distance <= description.lodStartDistance)
		return 1.0f;

	if (distance >= description.lodEndDistance)
		return 0.0f;

	return (description.lodEndDistance - distance) / (description.lodEndDistance - description.lodStartDistance);
}
