#include "PhysicsComponent.h"
#include "Scene/SceneObject.h"

PhysicsComponent::PhysicsComponent(PhysicsWorld& world, SceneObject& owner, const PhysicsBodyDescription& description)
	:
	m_owner(owner),
	m_body(world.CreateBody(description)),
	m_previousPose(m_body->GetPose()),
	m_appliedPose(m_previousPose)
{

}

SceneObject* PhysicsComponent::GetSceneObject(const PhysicsBody* body)
{
	if (body == nullptr)
		return nullptr;

	return static_cast<SceneObject*>(body->GetUserData());
}

PhysicsBody& PhysicsComponent::GetBody()
{
	return *m_body;
}

const PhysicsBody& PhysicsComponent::GetBody() const
{
	return *m_body;
}

void PhysicsComponent::Teleport(const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation)
{
	m_body->SetPose(position, rotation);

	if (m_body->GetMotionType() == PhysicsMotionType::Dynamic)
	{
		m_body->SetLinearVelocity({ 0.0f, 0.0f, 0.0f });
		m_body->SetAngularVelocity({ 0.0f, 0.0f, 0.0f });
	}
	else if (m_body->GetMotionType() == PhysicsMotionType::Kinematic)
		m_body->SetKinematicTarget(position, rotation); // replaces a target which is still pending

	m_previousPose = m_body->GetPose();

	SetTransform(m_previousPose);
}

void PhysicsComponent::StorePreviousPose()
{
	if (m_body->GetMotionType() != PhysicsMotionType::Static)
		m_previousPose = m_body->GetPose();
}

void PhysicsComponent::ApplyToTransform(float alpha)
{
	if (m_body->GetMotionType() == PhysicsMotionType::Static)
		return;

	const PhysicsPose currentPose = m_body->GetPose();
	PhysicsPose pose;

	DirectX::XMStoreFloat3(&pose.position, DirectX::XMVectorLerp(
		DirectX::XMLoadFloat3(&m_previousPose.position),
		DirectX::XMLoadFloat3(&currentPose.position),
		alpha));

	DirectX::XMStoreFloat4(&pose.rotation, DirectX::XMQuaternionSlerp(
		DirectX::XMLoadFloat4(&m_previousPose.rotation),
		DirectX::XMLoadFloat4(&currentPose.rotation),
		alpha));

	// writing values which differ only by rounding would mark the object as moved
	const DirectX::XMVECTOR tolerance = DirectX::XMVectorReplicate(0.00001f);

	const bool samePosition = DirectX::XMVector3NearEqual(DirectX::XMLoadFloat3(&pose.position), DirectX::XMLoadFloat3(&m_appliedPose.position), tolerance);
	const bool sameRotation = DirectX::XMVector4NearEqual(DirectX::XMLoadFloat4(&pose.rotation), DirectX::XMLoadFloat4(&m_appliedPose.rotation), tolerance);

	if (!samePosition || !sameRotation)
		SetTransform(pose);
}

void PhysicsComponent::SetTransform(const PhysicsPose& pose)
{
	ObjectTransform* transform = m_owner.GetTransform();

	transform->SetPosition(pose.position);
	transform->SetQuaternionRotation(DirectX::XMLoadFloat4(&pose.rotation));

	m_appliedPose = pose;
}
