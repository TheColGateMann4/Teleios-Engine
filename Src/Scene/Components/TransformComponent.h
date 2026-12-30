#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

// position, rotation and scale relative to the parent. Matrices are updated by TransformSystem
class TransformComponent
{
public:
	void SetPosition(DirectX::XMFLOAT3 position);
	void SetQuaternionRotation(DirectX::XMVECTOR rotation);
	void SetEulerRotation(DirectX::XMFLOAT3 rotation);
	void SetScale(DirectX::XMFLOAT3 scale);
	void SetFromMatrix(DirectX::XMMATRIX transform, DirectX::XMFLOAT3 basePosition, float scale);

	DirectX::XMFLOAT3 GetPosition() const;
	DirectX::XMFLOAT3 GetWorldPosition() const;
	DirectX::XMVECTOR GetQuaternionRotation() const;
	DirectX::XMFLOAT3 GetScale() const;

public:
	DirectX::XMMATRIX GetWorldTransform() const;
	void SetParentTransform(DirectX::XMMATRIX accumulatedParentTransform);

public:
	void UpdateLocalTransformIfNeeded();

private:
	void UpdateLocalTransform();
	void UpdateWorldTransform();

private:
	DirectX::XMFLOAT3 m_position = {0.0f, 0.0f, 0.0f};
	DirectX::XMVECTOR m_rotation = DirectX::XMQuaternionIdentity();
	DirectX::XMFLOAT3 m_scale = {1.0f, 1.0f, 1.0f};

	DirectX::XMMATRIX m_worldTransform = DirectX::XMMatrixIdentity();
	DirectX::XMMATRIX m_accumulatedParentTransform = DirectX::XMMatrixIdentity();
	DirectX::XMMATRIX m_localTransform = DirectX::XMMatrixIdentity();

	// position, rotation and scale above are saved data, the rest is runtime data
	bool m_localTransformChanged = false;
};