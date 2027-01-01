#include "AnimationSystem.h"
#include "TransformSystem.h"

#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

#include "Ecs/Registry.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/JointAttachmentComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/SkinComponent.h"
#include "Scene/Components/TransformComponent.h"

#include "Macros/ErrorMacros.h"

namespace
{
	bool IsSame(const BoundingBox& a, const BoundingBox& b)
	{
		return memcmp(&a.min, &b.min, sizeof(a.min)) == 0 && memcmp(&a.max, &b.max, sizeof(a.max)) == 0;
	}

	// setters mark the transform as changed, so they are only used for new values
	void SetLocalMatrix(TransformComponent& transform, DirectX::XMMATRIX matrix)
	{
		DirectX::XMVECTOR scale, rotation, position;

		// fails for a scale of zero, the rotation is kept then
		if (!DirectX::XMMatrixDecompose(&scale, &rotation, &position, matrix))
		{
			scale = DirectX::XMVectorZero();
			rotation = transform.GetQuaternionRotation();
			position = matrix.r[3];
		}

		DirectX::XMFLOAT3 newPosition, newScale;
		DirectX::XMStoreFloat3(&newPosition, position);
		DirectX::XMStoreFloat3(&newScale, scale);

		const DirectX::XMFLOAT3 oldPosition = transform.GetPosition();
		const DirectX::XMFLOAT3 oldScale = transform.GetScale();

		if (memcmp(&oldPosition, &newPosition, sizeof(newPosition)) != 0)
			transform.SetPosition(newPosition);

		if (memcmp(&oldScale, &newScale, sizeof(newScale)) != 0)
			transform.SetScale(newScale);

		if (!DirectX::XMVector4Equal(transform.GetQuaternionRotation(), rotation))
			transform.SetQuaternionRotation(rotation);
	}

	void UpdateAttachments(Registry& registry)
	{
		registry.ForEach<JointAttachmentComponent, TransformComponent, HierarchyComponent>(
			[&](Entity entity, JointAttachmentComponent& attachment, TransformComponent& transform, const HierarchyComponent& hierarchy)
			{
				const AnimatorComponent* animator = registry.TryGet<AnimatorComponent>(attachment.animator);

				if (animator == nullptr || animator->GetPoseRevision() == 0 || entity == attachment.animator)
					return;

				const bool isChildOfAnimator = hierarchy.parent == attachment.animator;

				// others also have to follow movement of the animator entity and of their parent
				if (isChildOfAnimator && attachment.appliedPoseRevision == animator->GetPoseRevision())
					return;

				THROW_INTERNAL_ERROR_IF("Attachment uses a joint which does not exist", attachment.joint >= animator->GetModelMatrices().size());

				DirectX::XMMATRIX local = attachment.offset * animator->GetModelMatrices()[attachment.joint];

				if (!isChildOfAnimator)
				{
					local = local * TransformSystem::CalculateWorldMatrix(registry, attachment.animator);

					if (!hierarchy.parent.IsNull())
						local = local * DirectX::XMMatrixInverse(nullptr, TransformSystem::CalculateWorldMatrix(registry, hierarchy.parent));
				}

				SetLocalMatrix(transform, local);

				attachment.appliedPoseRevision = animator->GetPoseRevision();
			});
	}

	void UpdateSkins(Registry& registry)
	{
		registry.ForEach<SkinComponent>([&](Entity entity, SkinComponent& skin)
			{
				const AnimatorComponent* animator = registry.TryGet<AnimatorComponent>(skin.animator);

				// without an animator the skin keeps its last pose
				if (animator != nullptr && animator->GetPoseRevision() != 0 && skin.appliedPoseRevision != animator->GetPoseRevision())
				{
					THROW_INTERNAL_ERROR_IF("Skin needs one box for each palette entry", skin.jointBounds.size() != skin.palette.size());

					const std::vector<DirectX::XMMATRIX>& joints = animator->GetModelMatrices();

					skin.matrices.resize(skin.palette.size());
					skin.boundingBox = {};

					for (size_t i = 0; i < skin.palette.size(); i++)
					{
						const std::uint32_t joint = skin.palette[i].joint;

						THROW_INTERNAL_ERROR_IF("Skin uses a joint which does not exist", joint >= joints.size());

						skin.matrices[i] = DirectX::XMLoadFloat4x4(&skin.palette[i].inverseBind) * joints[joint];
						skin.boundingBox.Add(skin.jointBounds[i].GetTransformed(joints[joint]));
					}

					skin.appliedPoseRevision = animator->GetPoseRevision();
					skin.revision++;
				}

				// compared each time, since initialization of a mesh sets the box of its bind pose
				if (MeshComponent* mesh = registry.TryGet<MeshComponent>(entity))
					if (skin.revision != 0 && !IsSame(mesh->boundingBox, skin.boundingBox))
					{
						mesh->boundingBox = skin.boundingBox;
						mesh->boundingBoxChanged = true;
					}
			});
	}
}

void AnimationSystem::Update(Registry& registry, float deltaTime, std::vector<SceneAnimationEvent>* events)
{
	// animators which fired something, with the id of their entity for the order. Kept, so that playing does not allocate
	static thread_local std::vector<std::pair<std::uint64_t, Entity>> firing;
	firing.clear();

	registry.ForEach<AnimatorComponent>([&](Entity entity, AnimatorComponent& animator)
		{
			animator.Update(deltaTime);

			if (events != nullptr && !animator.GetFiredEvents().empty())
			{
				const IdComponent* id = registry.TryGet<IdComponent>(entity);
				firing.emplace_back(id != nullptr ? id->id : 0, entity);
			}
		});

	if (events != nullptr)
	{
		events->clear();

		std::ranges::sort(firing, {}, [](const std::pair<std::uint64_t, Entity>& value) { return value.first; });

		for (const auto& [id, entity] : firing)
			for (const AnimatorComponent::FiredEvent& fired : registry.Get<AnimatorComponent>(entity).GetFiredEvents())
				events->push_back({ entity, fired.layer, fired.clip, *fired.event });
	}

	UpdateAttachments(registry);

	UpdateSkins(registry);
}
