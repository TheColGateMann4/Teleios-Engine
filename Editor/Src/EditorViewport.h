#pragma once
#include "EditorDocument.h"

// what the viewport decides, without drawing and input

// which entity a click selects when the ray hit 'hit', which is often a part of a model. The first click takes the root
// of the model or prefab, a further one with that root or a part of it selected takes the part
Entity ResolvePick(const EditorDocument& document, Entity hit);

class ScenePicker;
struct ScreenView;

// the point of what is there under a point of the window, for new objects: of a mesh or terrain, else of the ground at
// height 0, else a point ahead of the camera
DirectX::XMFLOAT3 FindSurface(ScenePicker& picker, const Scene& scene, const ScreenView& view, DirectX::XMFLOAT2 point,
	const std::function<bool(Entity)>& isPickable = {});

// a sphere around the entities with everything below them: the boxes of their meshes, the positions of those without
struct EditorSphere
{
	DirectX::XMFLOAT3 center = {};
	float radius = 0.0f;
};

std::optional<EditorSphere> GetBoundingSphere(const Scene& scene, std::span<const Entity> entities);

// where a camera which looks along 'direction' sees all of the sphere, with that vertical field of view in radians
DirectX::XMFLOAT3 GetViewPosition(const EditorSphere& sphere, DirectX::XMFLOAT3 direction, float fovAngleY);
