#include "TransformComponent.h"

#include "Macros/ErrorMacros.h"

void TransformComponent::SetPosition(DirectX::XMFLOAT3 position)
{
	m_position = position;

	m_localTransformChanged = true;
}

void TransformComponent::SetQuaternionRotation(DirectX::XMVECTOR rotation)
{
	m_rotation = rotation;

	m_localTransformChanged = true;
}

void TransformComponent::SetEulerRotation(DirectX::XMFLOAT3 rotation)
{
	m_rotation = DirectX::XMQuaternionRotationRollPitchYaw(rotation.x, rotation.y, rotation.z);

	m_localTransformChanged = true;
}

void TransformComponent::SetScale(DirectX::XMFLOAT3 scale)
{
	m_scale = scale;

	m_localTransformChanged = true;
}

void TransformComponent::SetFromMatrix(DirectX::XMMATRIX transform, DirectX::XMFLOAT3 basePosition, float scale)
{
	DirectX::XMVECTOR vecPos, vecRotQuat, vecScale;

	bool result = DirectX::XMMatrixDecompose(&vecScale, &vecRotQuat, &vecPos, transform);

	THROW_INTERNAL_ERROR_IF("Couldn't decompose node matrix", !result);

	// 'float scale' is used to scale vertices and positions of objects, used "externally"
	// 'float3 modelScale' is internal model scale which is needed to preserve scene look
	DirectX::XMFLOAT3 modelScale;

	DirectX::XMStoreFloat3(&basePosition, vecPos);
	DirectX::XMStoreFloat3(&modelScale, vecScale);

	basePosition.x *= scale;
	basePosition.y *= scale;
	basePosition.z *= scale;

	SetPosition(basePosition);
	SetQuaternionRotation(vecRotQuat);
	SetScale(modelScale);
}

DirectX::XMFLOAT3 TransformComponent::GetPosition() const
{
	return m_position;
}

DirectX::XMFLOAT3 TransformComponent::GetWorldPosition() const
{
	DirectX::XMFLOAT4 row;
	DirectX::XMStoreFloat4(&row, m_worldTransform.r[3]);

	return { row.x, row.y, row.z };
}

DirectX::XMVECTOR TransformComponent::GetQuaternionRotation() const
{
	return m_rotation;
}

DirectX::XMFLOAT3 TransformComponent::GetScale() const
{
	return m_scale;
}

DirectX::XMMATRIX TransformComponent::GetWorldTransform() const
{
	return m_worldTransform;
}

void TransformComponent::SetParentTransform(DirectX::XMMATRIX accumulatedParentTransform)
{
	m_accumulatedParentTransform = accumulatedParentTransform;

	UpdateWorldTransform();
}

void TransformComponent::UpdateLocalTransformIfNeeded()
{
	if (m_localTransformChanged)
		UpdateLocalTransform();
}

void TransformComponent::UpdateLocalTransform()
{
	m_localTransform =
		DirectX::XMMatrixScaling(m_scale.x, m_scale.y, m_scale.z) *
		DirectX::XMMatrixRotationQuaternion(m_rotation) *
		DirectX::XMMatrixTranslation(m_position.x, m_position.y, m_position.z);

	m_localTransformChanged = false;

	UpdateWorldTransform();
}

void TransformComponent::UpdateWorldTransform()
{
	m_worldTransform =  m_localTransform * m_accumulatedParentTransform;
}