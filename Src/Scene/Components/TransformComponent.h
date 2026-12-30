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

	// from the current position, rotation and scale, also when the matrices are outdated
	DirectX::XMMATRIX CalculateLocalTransform() const;

public: // change tracking
	// true when the world matrix is outdated
	bool IsChanged() const;

	// for changes which the setters can't see, such as a new parent
	void MarkChanged();

	// rebuilds the local matrix if it changed, then the world matrix
	void UpdateWorldTransform(DirectX::XMMATRIX parentMatrix);

private:
	DirectX::XMFLOAT3 m_position = {0.0f, 0.0f, 0.0f};
	DirectX::XMVECTOR m_rotation = DirectX::XMQuaternionIdentity();
	DirectX::XMFLOAT3 m_scale = {1.0f, 1.0f, 1.0f};

	DirectX::XMMATRIX m_worldTransform = DirectX::XMMatrixIdentity();
	DirectX::XMMATRIX m_localTransform = DirectX::XMMatrixIdentity();

	// position, rotation and scale above are saved data, the rest is runtime data
	bool m_changed = true;
};