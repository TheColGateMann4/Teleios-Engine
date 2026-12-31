#pragma once
#include "Ecs/Entity.h"
#include "Graphics/Data/DynamicConstantBuffer.h"
#include "Graphics/Core/OcclusionPrimitives.h"
#include "Scene/LightData.h"
#include "Scene/SceneEnvironment.h"

class Registry;

enum class ShadowMapType
{
	pointCube, // array of cubes, 6 slices each
	cascade,
	spot,
	count
};

// one view which is drawn into a slice of a shadow map array
struct ShadowView
{
	ShadowMapType type = ShadowMapType::pointCube;
	unsigned int slice = 0;
	unsigned int cameraIndex = 0; // slot in the camera buffer
	DirectX::XMMATRIX view = {};
	DirectX::XMMATRIX projection = {};
	Frustum frustum = {};
	std::uint64_t revision = 0; // rises when the map is outdated, set by ShadowViewCache
};

// lights on the CPU, without anything which needs a GPU
namespace LightSystem
{
	constexpr float shadowNearZ = 0.1f;
	constexpr float shadowFarZ = 400.0f;

	// oldest living point light which casts shadows, null without one
	Entity GetShadowLight(const Registry& registry);

	// buffer slots of every light, oldest first, which of them have shadow maps, and their shadow views.
	// Without an active camera distances are measured from the origin and there are no cascades
	void Update(Registry& registry, bool forceChanged, Entity activeCamera = {});

	// needs the slots of Update and the view of the active camera
	void WriteLighting(const Registry& registry, Entity activeCamera, const SceneEnvironment& environment, LightingData& lighting);

	// replaces the content with the views of Update, in the order of their camera slots
	void GetShadowViews(const Registry& registry, std::vector<ShadowView>& views);

	// matrices of the shadow views, into their slots of the camera buffer
	void WriteShadowCameras(const std::vector<ShadowView>& views, DynamicConstantBuffer::ArrayData& cameraArray);
}
