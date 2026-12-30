#include "ParticleShapes.h"

#include <algorithm>
#include <cmath>

namespace
{
	constexpr float twoPi = DirectX::XM_2PI;

	DirectX::XMFLOAT3 Scale(const DirectX::XMFLOAT3& vector, float scale)
	{
		return { vector.x * scale, vector.y * scale, vector.z * scale };
	}

	// uniform on the part of the unit sphere with y >= minY
	DirectX::XMFLOAT3 RandomDirection(ParticleRandom& random, float minY)
	{
		const float y = random.Range(minY, 1.0f);
		const float angle = random.Unit() * twoPi;
		const float ring = std::sqrt((std::max)(0.0f, 1.0f - y * y));

		return { ring * std::cos(angle), y, ring * std::sin(angle) };
	}

	ParticleSpawnPoint SampleCone(const ParticleShape& shape, ParticleRandom& random)
	{
		const float radius = (std::max)(0.0f, shape.radius);

		// a cone from one point sends particles in all directions inside it
		if (radius <= 0.0f && shape.length <= 0.0f)
			return { { 0.0f, 0.0f, 0.0f }, RandomDirection(random, std::cos(shape.angle)) };

		const float slope = std::tan((std::min)(shape.angle, 1.5f));
		float height = 0.0f;
		float localRadius = radius;

		if (shape.length > 0.0f)
		{
			const float topRadius = radius + shape.length * slope;

			if (slope > 1e-4f)
			{
				// uniform over the volume (cubes) or the side (squares)
				const float power = shape.source == ParticleShapeSource::Volume ? 3.0f : 2.0f;
				const float low = std::pow(radius, power);
				localRadius = std::pow(random.Range(low, std::pow(topRadius, power)), 1.0f / power);
				height = (localRadius - radius) / slope;
			}
			else
				height = random.Unit() * shape.length;
		}

		const float part = shape.source == ParticleShapeSource::Volume ? std::sqrt(random.Unit()) : 1.0f;
		const float around = random.Unit() * twoPi;
		const float cosAround = std::cos(around);
		const float sinAround = std::sin(around);
		const float tilt = shape.angle * part;
		const float sinTilt = std::sin(tilt);

		return {
			{ cosAround * part * localRadius, height, sinAround * part * localRadius },
			{ cosAround * sinTilt, std::cos(tilt), sinAround * sinTilt } };
	}

	ParticleSpawnPoint SampleBox(const ParticleShape& shape, ParticleRandom& random)
	{
		const DirectX::XMFLOAT3& half = shape.halfExtents;

		ParticleSpawnPoint point;
		point.position = { random.Range(-half.x, half.x), random.Range(-half.y, half.y), random.Range(-half.z, half.z) };
		point.direction = { 0.0f, 1.0f, 0.0f };

		if (shape.source == ParticleShapeSource::Volume)
			return point;

		// faces are picked by their area
		const float areaX = half.y * half.z;
		const float areaY = half.x * half.z;
		const float areaZ = half.x * half.y;
		const float picked = random.Unit() * (areaX + areaY + areaZ);
		const float side = random.Unit() < 0.5f ? -1.0f : 1.0f;

		if (picked < areaX)
		{
			point.position.x = side * half.x;
			point.direction = { side, 0.0f, 0.0f };
		}
		else if (picked < areaX + areaY)
		{
			point.position.y = side * half.y;
			point.direction = { 0.0f, side, 0.0f };
		}
		else
		{
			point.position.z = side * half.z;
			point.direction = { 0.0f, 0.0f, side };
		}

		return point;
	}
}

ParticleSpawnPoint SampleParticleShape(const ParticleShape& shape, ParticleRandom& random)
{
	const bool volume = shape.source == ParticleShapeSource::Volume;

	switch (shape.type)
	{
		case ParticleShapeType::Sphere:
		case ParticleShapeType::Hemisphere:
		{
			const DirectX::XMFLOAT3 direction = RandomDirection(random, shape.type == ParticleShapeType::Sphere ? -1.0f : 0.0f);
			const float distance = volume ? shape.radius * std::cbrt(random.Unit()) : shape.radius;

			return { Scale(direction, distance), direction };
		}

		case ParticleShapeType::Cone:
			return SampleCone(shape, random);

		case ParticleShapeType::Box:
			return SampleBox(shape, random);

		case ParticleShapeType::Circle:
		{
			const float angle = random.Unit() * twoPi;
			const DirectX::XMFLOAT3 direction = { std::cos(angle), 0.0f, std::sin(angle) };
			const float distance = volume ? shape.radius * std::sqrt(random.Unit()) : shape.radius;

			return { Scale(direction, distance), direction };
		}

		case ParticleShapeType::Edge:
			return { { (random.Unit() - 0.5f) * shape.length, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } };

		case ParticleShapeType::Point:
		default:
			return { { 0.0f, 0.0f, 0.0f }, RandomDirection(random, -1.0f) };
	}
}
