#include "ShadowCascades.h"

#include <algorithm>
#include <cmath>

ShadowCascades::Cascades ShadowCascades::Calculate(const Settings& settings)
{
	Cascades cascades = {};

	const float nearZ = settings.nearZ;
	const float farZ = std::max(std::min(settings.shadowDistance, settings.farZ), nearZ * 2.0f);

	// practical split
	for (unsigned int i = 0; i < cascades.size(); i++)
	{
		const float part = static_cast<float>(i + 1) / static_cast<float>(cascades.size());
		const float logarithmic = nearZ * std::pow(farZ / nearZ, part);
		const float uniform = nearZ + (farZ - nearZ) * part;

		cascades[i].end = i + 1 == cascades.size() ? farZ : splitLambda * logarithmic + (1.0f - splitLambda) * uniform;
	}

	// basis of the light, the same which XMMatrixLookToLH builds
	const DirectX::XMVECTOR direction = DirectX::XMVector3Normalize(DirectX::XMLoadFloat3(&settings.lightDirection));
	const DirectX::XMVECTOR helper = std::abs(DirectX::XMVectorGetY(direction)) > 0.99f ? DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f) : DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
	const DirectX::XMVECTOR right = DirectX::XMVector3Normalize(DirectX::XMVector3Cross(helper, direction));
	const DirectX::XMVECTOR up = DirectX::XMVector3Cross(direction, right);

	const float tanY = std::tan(settings.fovAngleY * 0.5f);
	const float tanX = tanY * settings.aspectRatio;
	const float diagonal = tanX * tanX + tanY * tanY; // squared, at depth 1

	for (unsigned int i = 0; i < cascades.size(); i++)
	{
		Cascade& cascade = cascades[i];

		// starts where the fade of the previous cascade starts
		if (i == 0)
			cascade.begin = nearZ;
		else
		{
			const float previousBegin = i == 1 ? 0.0f : cascades[i - 2].end;

			cascade.begin = cascades[i - 1].end - fadePart * (cascades[i - 1].end - previousBegin);
		}

		// smallest sphere with its center on the view axis, so its size doesn't change when the camera turns
		const float centerDepth = std::min(0.5f * (cascade.begin + cascade.end) * (1.0f + diagonal), cascade.end);
		const float depthToFar = cascade.end - centerDepth;

		float radius = std::sqrt(depthToFar * depthToFar + cascade.end * cascade.end * diagonal);
		radius = std::ceil(radius * 16.0f) / 16.0f;

		// room for the snapping and the filter
		radius *= static_cast<float>(settings.resolution) / static_cast<float>(settings.resolution - 4);

		cascade.radius = radius;
		cascade.texelSize = 2.0f * radius / static_cast<float>(settings.resolution);

		const DirectX::XMVECTOR center = DirectX::XMVector3Transform(DirectX::XMVectorSet(0.0f, 0.0f, centerDepth, 1.0f), settings.cameraWorld);

		// whole texels in light space, so shadow edges don't crawl while the camera moves
		const auto snap = [&](DirectX::XMVECTOR axis) { return std::floor(DirectX::XMVectorGetX(DirectX::XMVector3Dot(center, axis)) / cascade.texelSize) * cascade.texelSize; };

		DirectX::XMVECTOR snapped = DirectX::XMVectorScale(right, snap(right));
		snapped = DirectX::XMVectorAdd(snapped, DirectX::XMVectorScale(up, snap(up)));
		snapped = DirectX::XMVectorAdd(snapped, DirectX::XMVectorScale(direction, snap(direction)));

		DirectX::XMStoreFloat3(&cascade.center, snapped);

		const DirectX::XMVECTOR eye = DirectX::XMVectorSubtract(snapped, DirectX::XMVectorScale(direction, radius + casterDistance));

		cascade.view = DirectX::XMMatrixLookToLH(eye, direction, up);
		cascade.projection = DirectX::XMMatrixOrthographicLH(2.0f * radius, 2.0f * radius, 0.0f, 2.0f * radius + casterDistance);
	}

	return cascades;
}
