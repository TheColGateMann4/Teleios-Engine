#include "CameraSystem.h"

#include "EntityOrder.h"
#include "MeshSystem.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Bindables/RenderTexture.h"
#include "System/Input.h"

#include "Scene/CameraFrustumMesh.h"
#include "Scene/RenderTechnique.h"
#include "Scene/SceneLimits.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/CameraRenderTargetComponent.h"
#include "Scene/Components/FreeCameraComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/TransformComponent.h"

#include "Macros/ErrorMacros.h"

namespace
{
	float GetSlicedValue(float angle, float sliceValue)
	{
		if (angle >= -sliceValue && angle <= sliceValue)
			return angle;

		float absoluteAngle = std::abs(angle);
		float numPacks = absoluteAngle / sliceValue;
		float sizeOfLastPack = (numPacks - std::floor(numPacks)) * sliceValue;
		float valueOnOtherSide = sliceValue * ((angle < 0) ? 1.0f : -1.0f);
		float lastPackOnOtherSide = sizeOfLastPack * ((angle < 0) ? -1.0f : 1.0f);

		return lastPackOnOtherSide + valueOnOtherSide;
	}

	float GetClampedValue(float angle, float minAngle, float maxAngle)
	{
		return angle > maxAngle
			? maxAngle
			: (angle < minAngle ? minAngle : angle);
	}

	void LookBy(FreeCameraComponent& freeCamera, TransformComponent& transform, float yawDelta, float pitchDelta)
	{
		static constexpr float almostRightAngle = 0.999f * (_pi / 2.0f);
		static constexpr float halfRotation = _pi;

		freeCamera.yaw = GetSlicedValue(freeCamera.yaw + yawDelta, halfRotation);
		freeCamera.pitch = GetClampedValue(freeCamera.pitch + pitchDelta, -almostRightAngle, almostRightAngle);

		transform.SetEulerRotation(DirectX::XMFLOAT3{ freeCamera.pitch, freeCamera.yaw, 0.0f });
	}

	void Move(const FreeCameraComponent& freeCamera, TransformComponent& transform, DirectX::XMFLOAT3 direction, bool isFast, float deltaTime)
	{
		const float multipler = (isFast ? freeCamera.fastSpeed : freeCamera.speed) * deltaTime;

		direction.x *= multipler;
		direction.y *= multipler;
		direction.z *= multipler;

		const DirectX::XMFLOAT3 startPosition = transform.GetPosition();

		DirectX::XMVECTOR vPosition = DirectX::XMLoadFloat3(&startPosition);
		DirectX::XMVECTOR vDirection = DirectX::XMLoadFloat3(&direction);

		vDirection = DirectX::XMVector3Transform(vDirection, DirectX::XMMatrixRotationQuaternion(transform.GetQuaternionRotation()));

		vPosition = DirectX::XMVectorAdd(vPosition, vDirection);

		DirectX::XMFLOAT3 position;

		DirectX::XMStoreFloat3(&position, vPosition);

		transform.SetPosition(position);
	}

	// looks along +Z of the world matrix, without roll
	DirectX::XMMATRIX GetViewMatrix(const TransformComponent& transform)
	{
		const DirectX::XMMATRIX world = transform.GetWorldTransform();

		const DirectX::XMVECTOR position = world.r[3];
		const DirectX::XMVECTOR forward = DirectX::XMVector3TransformNormal(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), world);
		const DirectX::XMVECTOR up = DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);

		return DirectX::XMMatrixLookAtLH(position, DirectX::XMVectorAdd(position, forward), up);
	}

	void SetFrustumViewActive(Mesh& frustumMesh, bool active)
	{
		for (RenderTechnique& technique : frustumMesh.GetTechniques())
			for (RenderGraphicsGeometryStep& step : technique.GetSteps())
				step.SetEnabled(active);
	}
}

void CameraSystem::UpdateInput(Registry& registry, Entity activeCamera, const Input& input, bool isCursorLocked, float deltaTime)
{
	FreeCameraComponent* freeCamera = registry.TryGet<FreeCameraComponent>(activeCamera);

	if (freeCamera == nullptr)
		return;

	TransformComponent& transform = registry.Get<TransformComponent>(activeCamera);

	// a frame after a long stall would otherwise jump far
	static constexpr float maxDeltaTime = 0.1f;
	static constexpr float stickLookSpeed = 2.5f;
	const float clampedDeltaTime = (std::min)(deltaTime, maxDeltaTime);

	// rotation
	float yawDelta = 0.0f;
	float pitchDelta = 0.0f;

	if (isCursorLocked)
	{
		const POINTS lookOffset = input.GetMouseDelta();
		yawDelta += lookOffset.x * freeCamera->sensitivity;
		pitchDelta += lookOffset.y * freeCamera->sensitivity;
	}

	yawDelta += input.GetGamepadAxis(GamepadAxis::RightX) * stickLookSpeed * clampedDeltaTime;
	pitchDelta -= input.GetGamepadAxis(GamepadAxis::RightY) * stickLookSpeed * clampedDeltaTime;

	if (yawDelta != 0.0f || pitchDelta != 0.0f)
		LookBy(*freeCamera, transform, yawDelta, pitchDelta);

	// position
	DirectX::XMFLOAT3 direction = {};

	if (!input.IsKeyboardCaptured())
	{
		direction.x = float(input.GetKey(KEY_E)) - float(input.GetKey(KEY_A));
		direction.y = float(input.GetKey(VK_SPACE)) - float(input.GetKey(VK_CONTROL));
		direction.z = float(input.GetKey(KEY_W)) - float(input.GetKey(KEY_S));
	}

	direction.x += input.GetGamepadAxis(GamepadAxis::LeftX);
	direction.z += input.GetGamepadAxis(GamepadAxis::LeftY);

	if (direction.x != 0.0f || direction.y != 0.0f || direction.z != 0.0f)
	{
		const bool isFast = (!input.IsKeyboardCaptured() && input.GetKey(VK_SHIFT)) || input.GetGamepadButton(GamepadButton::LeftStick);
		Move(*freeCamera, transform, direction, isFast, clampedDeltaTime);
	}
}

unsigned int CameraSystem::Update(Graphics& graphics, Registry& registry, Entity activeCamera, Entity selectedEntity, bool activeCameraSwitched, bool forceChanged)
{
	unsigned int slot = 0;

	for (const Entity entity : GetEntitiesByAge<CameraComponent>(registry))
	{
		THROW_INTERNAL_ERROR_IF("There were more cameras than the camera buffer has slots", slot >= SceneLimits::maxCameras);

		CameraComponent& camera = registry.Get<CameraComponent>(entity);
		const CameraSettings& settings = camera.settings;

		const DirectX::XMMATRIX view = GetViewMatrix(registry.Get<TransformComponent>(entity));
		// a camera which draws into a texture has its shape, unless it is the one of the window
		float aspectRatio = settings.aspectRatio;

		if (const CameraRenderTargetComponent* target = registry.TryGet<CameraRenderTargetComponent>(entity); target != nullptr && target->texture && entity != activeCamera)
			aspectRatio = target->texture->GetAspectRatio();

		const DirectX::XMMATRIX projection = DirectX::XMMatrixPerspectiveFovLH(settings.fovAngleY, aspectRatio, settings.nearZ, settings.farZ);

		const bool forced = forceChanged || (activeCameraSwitched && entity == activeCamera);
		const bool projectionDiffers = !IsEqual(camera.projection, projection);

		camera.viewChanged = forced || !IsEqual(camera.view, view);
		camera.projectionChanged = forced || projectionDiffers;

		DirectX::XMMATRIX jitteredProjection = projection;

		if (graphics.IsUpscaled() && entity == activeCamera)
			jitteredProjection = OffsetProjection(projection, GetJitterOffset(graphics.GetTemporalState().jitter, graphics.GetRenderWidth(), graphics.GetRenderHeight()));

		camera.projectionChanged = camera.projectionChanged || !IsEqual(camera.jitteredProjection, jitteredProjection);

		camera.view = view;
		camera.projection = projection;
		camera.jitteredProjection = jitteredProjection;
		camera.frustum.Update(view * projection);
		camera.cameraIndex = slot++;

		// frustum lines
		MeshComponent* mesh = registry.TryGet<MeshComponent>(entity);

		if (mesh == nullptr || mesh->meshes.empty() || !mesh->meshes.front().HasTechnique(RenderJob::JobType::VisibleDebug))
			continue;

		if (projectionDiffers)
		{
			CameraFrustumMesh::UpdateGeometry(graphics, mesh->meshes.front(), settings);
			MeshSystem::UpdateBoundingBox(*mesh);
		}

		SetFrustumViewActive(mesh->meshes.front(), entity == selectedEntity && entity != activeCamera);
	}

	return slot;
}

void CameraSystem::WriteCameraBuffer(const Registry& registry, DynamicConstantBuffer::ArrayData& cameraArray)
{
	registry.ForEach<CameraComponent>([&](Entity, const CameraComponent& camera)
		{
			*cameraArray.Get<DynamicConstantBuffer::ElementType::Matrix>(camera.cameraIndex, "view") = camera.view;
			*cameraArray.Get<DynamicConstantBuffer::ElementType::Matrix>(camera.cameraIndex, "projection") = camera.jitteredProjection;
		});
}

void CameraSystem::WriteViewModelCamera(const CameraComponent& camera, DynamicConstantBuffer::ArrayData& cameraArray)
{
	const CameraSettings& settings = camera.settings;

	*cameraArray.Get<DynamicConstantBuffer::ElementType::Matrix>(SceneLimits::viewModelCameraSlot, "view") = camera.view;
	// the same jitter as the camera itself
	DirectX::XMFLOAT4X4 projection;
	DirectX::XMFLOAT4X4 jitteredProjection;
	DirectX::XMStoreFloat4x4(&projection, camera.projection);
	DirectX::XMStoreFloat4x4(&jitteredProjection, camera.jitteredProjection);

	*cameraArray.Get<DynamicConstantBuffer::ElementType::Matrix>(SceneLimits::viewModelCameraSlot, "projection") =
		OffsetProjection(GetViewModelProjection(settings), { jitteredProjection._31 - projection._31, jitteredProjection._32 - projection._32 });
}

void CameraSystem::WriteUnjitteredCamera(const CameraComponent& camera, DynamicConstantBuffer::ArrayData& cameraArray)
{
	*cameraArray.Get<DynamicConstantBuffer::ElementType::Matrix>(SceneLimits::unjitteredCameraSlot, "view") = camera.view;
	*cameraArray.Get<DynamicConstantBuffer::ElementType::Matrix>(SceneLimits::unjitteredCameraSlot, "projection") = camera.projection;
}

DirectX::XMMATRIX CameraSystem::GetViewModelProjection(const CameraSettings& settings)
{
	return DirectX::XMMatrixPerspectiveFovLH(settings.viewModelFovAngleY, settings.aspectRatio, settings.viewModelNearZ, settings.viewModelFarZ);
}
