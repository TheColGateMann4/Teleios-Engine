#pragma once
#include "Ecs/Entity.h"
#include "Graphics/Data/DynamicConstantBuffer.h"

class Graphics;
class Input;
class Registry;
struct CameraComponent;
struct CameraSettings;

namespace CameraSystem
{
	// moves the active camera if it has a FreeCameraComponent
	void UpdateInput(Registry& registry, Entity activeCamera, const Input& input, bool isCursorLocked, float deltaTime);

	// view, projection, frustum and buffer slot of every camera, visibility of the frustum lines
	// returns the first free slot of the camera buffer
	unsigned int Update(Graphics& graphics, Registry& registry, Entity activeCamera, Entity selectedEntity, bool activeCameraSwitched, bool forceChanged);

	void WriteCameraBuffer(const Registry& registry, DynamicConstantBuffer::ArrayData& cameraArray);

	// view of the camera with its view model projection, into the slot of view models
	void WriteViewModelCamera(const CameraComponent& camera, DynamicConstantBuffer::ArrayData& cameraArray);

	// the camera without jitter, into its own slot
	void WriteUnjitteredCamera(const CameraComponent& camera, DynamicConstantBuffer::ArrayData& cameraArray);

	DirectX::XMMATRIX GetViewModelProjection(const CameraSettings& settings);
}
