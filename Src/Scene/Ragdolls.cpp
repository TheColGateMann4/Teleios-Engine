#include "Ragdolls.h"

#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Macros/ErrorMacros.h"

#include "Animation/AnimationSets.h"
#include "Assets/ModelContent.h"
#include "Ecs/Registry.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/RagdollComponent.h"
#include "Scene/Components/SkinComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/ModelData.h"
#include "Scene/Scene.h"
#include "Scene/Systems/PhysicsSystem.h"
#include "Scene/Systems/TransformSystem.h"

#include <algorithm>
#include <map>
#include <tuple>

using DirectX::XMFLOAT3;
using DirectX::XMFLOAT4;
using DirectX::XMFLOAT4X4;
using DirectX::XMMATRIX;
using DirectX::XMVECTOR;

namespace
{
	using Bone = RagdollComponent::Bone;

	// mass normalized kinetic energy below which a body falls asleep, high enough that lying bodies do not creep
	constexpr float sleepThreshold = 0.05f;
	// limits which the pose at the start is outside of are widened to it with this much more, so that nothing snaps
	constexpr float limitMargin = 0.05f;
	constexpr float maxAngularSpeed = 25.0f;

	XMVECTOR Load(const XMFLOAT3& value) { return DirectX::XMLoadFloat3(&value); }
	XMVECTOR Load(const XMFLOAT4& value) { return DirectX::XMLoadFloat4(&value); }

	XMFLOAT3 ToFloat3(XMVECTOR value)
	{
		XMFLOAT3 result;
		DirectX::XMStoreFloat3(&result, value);

		return result;
	}

	XMFLOAT4 ToFloat4(XMVECTOR value)
	{
		XMFLOAT4 result;
		DirectX::XMStoreFloat4(&result, value);

		return result;
	}

	XMMATRIX GetWorld(Registry& registry, Entity entity)
	{
		return TransformSystem::CalculateWorldMatrix(registry, entity);
	}

	float GetUniformScale(DirectX::FXMMATRIX matrix)
	{
		return (DirectX::XMVectorGetX(DirectX::XMVector3Length(matrix.r[0])) + DirectX::XMVectorGetX(DirectX::XMVector3Length(matrix.r[1])) +
			DirectX::XMVectorGetX(DirectX::XMVector3Length(matrix.r[2]))) / 3.0f;
	}

	XMVECTOR GetRotation(DirectX::FXMMATRIX matrix)
	{
		XMMATRIX frame = GetJointFrame(matrix);
		frame.r[3] = DirectX::g_XMIdentityR3;

		return DirectX::XMQuaternionNormalize(DirectX::XMQuaternionRotationMatrix(frame));
	}

	XMMATRIX Compose(const JointTransform& joint)
	{
		XMMATRIX matrix = DirectX::XMMatrixScaling(joint.scale.x, joint.scale.y, joint.scale.z) * DirectX::XMMatrixRotationQuaternion(Load(joint.rotation));
		matrix.r[3] = DirectX::XMVectorSet(joint.position.x, joint.position.y, joint.position.z, 1.0f);

		return matrix;
	}

	// of the body of a bone, for a joint at the place of the matrix in the world
	PhysicsPose GetBodyPose(const Bone& bone, DirectX::FXMMATRIX jointWorld)
	{
		const XMVECTOR frame = GetRotation(jointWorld);

		PhysicsPose pose;
		pose.position = ToFloat3(DirectX::XMVectorAdd(jointWorld.r[3], DirectX::XMVector3Rotate(Load(bone.position), frame)));
		pose.rotation = ToFloat4(DirectX::XMQuaternionNormalize(DirectX::XMQuaternionMultiply(Load(bone.rotation), frame)));

		return pose;
	}

	bool IsAsleep(const RagdollComponent& ragdoll)
	{
		for (const Bone& bone : ragdoll.bones)
			if (bone.body != nullptr && !bone.isAnchor && !bone.body->IsSleeping())
				return false;

		return true;
	}

	void RemoveBodies(RagdollComponent& ragdoll)
	{
		ragdoll.joints.clear();

		for (Bone& bone : ragdoll.bones)
		{
			bone.body.reset();
			bone.isAnchor = false;
		}

		ragdoll.hasRecord = false;
		ragdoll.recordedTime = 0.0f;
	}

	RagdollComponent& GetRagdoll(Registry& registry, Entity entity)
	{
		RagdollComponent* ragdoll = registry.TryGet<RagdollComponent>(entity);

		THROW_OBJECT_STATE_ERROR_IF("Entity has no ragdoll", ragdoll == nullptr);

		return *ragdoll;
	}

	AnimatorComponent& GetAnimator(Registry& registry, Entity entity)
	{
		AnimatorComponent* animator = registry.TryGet<AnimatorComponent>(entity);

		THROW_OBJECT_STATE_ERROR_IF("A ragdoll needs an entity with an animator", animator == nullptr || animator->GetAnimations() == nullptr);

		return *animator;
	}

	// finds the joints of the bodies and their places for an entity of that scale, bodies of the bones stay as they are
	std::vector<Bone> ResolveBones(const RagdollDescription& description, const AnimationSet& animations, float entityScale)
	{
		const Skeleton& skeleton = animations.skeleton;

		THROW_INTERNAL_ERROR_IF("A ragdoll needs at least one body", description.bodies.empty());
		THROW_INTERNAL_ERROR_IF("Scale of a ragdoll description has to be positive", !(description.scale > 0.0f));

		const float scale = entityScale * animations.scale / description.scale;

		std::vector<int> bodyOfJoint(skeleton.GetJointCount(), -1);
		std::vector<std::uint32_t> joints(description.bodies.size());

		for (std::size_t i = 0; i < description.bodies.size(); i++)
		{
			joints[i] = skeleton.FindJoint(description.bodies[i].joint);

			THROW_INTERNAL_ERROR_IF(("The skeleton has no joint for the ragdoll body \"" + description.bodies[i].joint + "\"").c_str(),
				joints[i] == Joint::none);
			THROW_INTERNAL_ERROR_IF("A joint has two ragdoll bodies", bodyOfJoint[joints[i]] != -1);

			bodyOfJoint[joints[i]] = static_cast<int>(i);
		}

		const auto findAbove = [&](std::uint32_t joint)
			{
				for (std::uint32_t above = skeleton.GetJoints()[joint].parent; above != Joint::none; above = skeleton.GetJoints()[above].parent)
					if (bodyOfJoint[above] != -1)
						return bodyOfJoint[above];

				return -1;
			};

		// the first body without one above it is the root, which goes first
		std::vector<std::size_t> order;

		for (std::size_t i = 0; i < description.bodies.size() && order.empty(); i++)
			if (findAbove(joints[i]) == -1)
				order.push_back(i);

		for (std::size_t i = 0; i < description.bodies.size(); i++)
			if (i != order.front())
				order.push_back(i);

		std::vector<int> boneOfBody(order.size());

		for (std::size_t i = 0; i < order.size(); i++)
			boneOfBody[order[i]] = static_cast<int>(i);

		std::vector<Bone> bones(order.size());

		for (std::size_t i = 0; i < order.size(); i++)
		{
			const RagdollBody& body = description.bodies[order[i]];
			Bone& bone = bones[i];
			bone.joint = joints[order[i]];
			bone.description = static_cast<std::uint32_t>(order[i]);

			const int above = findAbove(bone.joint);
			bone.followsJoint = above != -1;
			bone.parent = above != -1 ? boneOfBody[static_cast<std::size_t>(above)] : (i == 0 ? -1 : 0);
			bone.position = { body.position.x * scale, body.position.y * scale, body.position.z * scale };
			bone.rotation = ToFloat4(DirectX::XMQuaternionNormalize(Load(body.rotation)));
		}

		return bones;
	}

	std::shared_ptr<const PhysicsShape> CreateShape(const RagdollBody& body, float scale)
	{
		if (body.shape == RagdollShape::Box)
			return std::make_shared<PhysicsBoxShape>(XMFLOAT3{ body.halfExtents.x * scale, body.halfExtents.y * scale, body.halfExtents.z * scale });

		if (body.shape == RagdollShape::Sphere)
			return std::make_shared<PhysicsSphereShape>(body.radius * scale);

		return std::make_shared<PhysicsCapsuleShape>(body.radius * scale, (std::max)(body.height, body.radius * 2.001f) * scale);
	}

	// every shape as a thick line, for the tests which need no more than that
	struct Segment
	{
		XMVECTOR from;
		XMVECTOR to;
		float radius;
	};

	Segment GetSegment(const RagdollBody& body, float scale, const PhysicsPose& pose)
	{
		XMFLOAT3 half = { 0.0f, 0.0f, 0.0f };
		float radius = body.radius;

		if (body.shape == RagdollShape::Capsule)
			half.y = (std::max)(body.height * 0.5f - body.radius, 0.0f);
		else if (body.shape == RagdollShape::Box)
		{
			const XMFLOAT3& size = body.halfExtents;

			if (size.x >= size.y && size.x >= size.z)
				radius = (size.y + size.z) * 0.5f, half.x = (std::max)(size.x - radius, 0.0f);
			else if (size.y >= size.z)
				radius = (size.x + size.z) * 0.5f, half.y = (std::max)(size.y - radius, 0.0f);
			else
				radius = (size.x + size.y) * 0.5f, half.z = (std::max)(size.z - radius, 0.0f);
		}

		const XMVECTOR offset = DirectX::XMVector3Rotate(DirectX::XMVectorScale(Load(half), scale), Load(pose.rotation));

		return { DirectX::XMVectorSubtract(Load(pose.position), offset), DirectX::XMVectorAdd(Load(pose.position), offset), radius * scale };
	}

	// closest points of two segments, as parameters from 0 to 1
	std::pair<float, float> FindClosest(XMVECTOR fromA, XMVECTOR toA, XMVECTOR fromB, XMVECTOR toB)
	{
		const XMVECTOR a = DirectX::XMVectorSubtract(toA, fromA);
		const XMVECTOR b = DirectX::XMVectorSubtract(toB, fromB);
		const XMVECTOR offset = DirectX::XMVectorSubtract(fromA, fromB);

		const auto dot = [](XMVECTOR x, XMVECTOR y) { return DirectX::XMVectorGetX(DirectX::XMVector3Dot(x, y)); };

		const float aa = dot(a, a);
		const float bb = dot(b, b);
		const float ab = dot(a, b);
		const float ao = dot(a, offset);
		const float bo = dot(b, offset);

		const float determinant = aa * bb - ab * ab;

		float s = determinant > 1.0e-12f ? std::clamp((ab * bo - ao * bb) / determinant, 0.0f, 1.0f) : 0.0f;
		const float t = bb > 1.0e-12f ? std::clamp((ab * s + bo) / bb, 0.0f, 1.0f) : 0.0f;

		if (aa > 1.0e-12f)
			s = std::clamp((ab * t - ao) / aa, 0.0f, 1.0f);

		return { s, t };
	}

	float GetGap(const Segment& a, const Segment& b)
	{
		const auto [s, t] = FindClosest(a.from, a.to, b.from, b.to);

		const XMVECTOR offset = DirectX::XMVectorSubtract(DirectX::XMVectorLerp(a.from, a.to, s), DirectX::XMVectorLerp(b.from, b.to, t));

		return DirectX::XMVectorGetX(DirectX::XMVector3Length(offset)) - a.radius - b.radius;
	}

	// the joint frame as the physics builds it: x along the axis, y towards the swing axis
	XMVECTOR GetLimitFrame(XMVECTOR axis, XMVECTOR swingAxis)
	{
		XMMATRIX frame = DirectX::XMMatrixIdentity();
		frame.r[0] = DirectX::XMVector3Normalize(axis);

		XMVECTOR second = DirectX::XMVectorSubtract(swingAxis, DirectX::XMVectorMultiply(frame.r[0], DirectX::XMVector3Dot(frame.r[0], swingAxis)));

		if (DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(second)) < 1.0e-10f)
			second = DirectX::XMVector3Orthogonal(frame.r[0]);

		frame.r[1] = DirectX::XMVectorSetW(DirectX::XMVector3Normalize(second), 0.0f);
		frame.r[0] = DirectX::XMVectorSetW(frame.r[0], 0.0f);
		frame.r[2] = DirectX::XMVectorSetW(DirectX::XMVector3Cross(frame.r[0], frame.r[1]), 0.0f);

		return DirectX::XMQuaternionNormalize(DirectX::XMQuaternionRotationMatrix(frame));
	}

	// of a rotation relative to the limit frame, in the way the physics measures them: twist, then swing around y and z
	XMFLOAT3 GetSwingTwist(XMVECTOR rotation)
	{
		XMFLOAT4 q = ToFloat4(rotation);

		if (q.w < 0.0f)
			q = { -q.x, -q.y, -q.z, -q.w };

		const float length = std::hypot(q.x, q.w);
		const XMFLOAT4 twist = length > 1.0e-6f ? XMFLOAT4{ q.x / length, 0.0f, 0.0f, q.w / length } : XMFLOAT4{ 0.0f, 0.0f, 0.0f, 1.0f };
		const XMFLOAT4 swing = ToFloat4(DirectX::XMQuaternionMultiply(DirectX::XMQuaternionConjugate(Load(twist)), Load(q)));

		return { 2.0f * std::atan2(twist.x, twist.w), 4.0f * std::atan2(swing.y, 1.0f + swing.w), 4.0f * std::atan2(swing.z, 1.0f + swing.w) };
	}

	PhysicsJointLimits Widen(const RagdollLimits& limits, float angle)
	{
		constexpr float most = DirectX::XM_PI - 0.05f;

		return { std::clamp((std::min)(limits.lower, angle - limitMargin), -most, most),
			std::clamp((std::max)(limits.upper, angle + limitMargin), -most, most) };
	}

	struct Velocity
	{
		XMFLOAT3 linear = { 0.0f, 0.0f, 0.0f };
		XMFLOAT3 angular = { 0.0f, 0.0f, 0.0f };
	};

	Velocity GetVelocity(const RagdollComponent& ragdoll, const Bone& bone, const Ragdolls::StartOptions& options)
	{
		XMVECTOR linear = DirectX::XMVectorZero();
		XMVECTOR angular = DirectX::XMVectorZero();

		if (ragdoll.hasRecord && ragdoll.recordedTime > 0.0f)
		{
			linear = DirectX::XMVectorScale(DirectX::XMVectorSubtract(Load(bone.currentPose.position), Load(bone.previousPose.position)), 1.0f / ragdoll.recordedTime);

			XMFLOAT4 turn = ToFloat4(DirectX::XMQuaternionMultiply(DirectX::XMQuaternionInverse(Load(bone.previousPose.rotation)), Load(bone.currentPose.rotation)));

			if (turn.w < 0.0f)
				turn = { -turn.x, -turn.y, -turn.z, -turn.w };

			const float sine = std::sqrt(turn.x * turn.x + turn.y * turn.y + turn.z * turn.z);

			if (sine > 1.0e-6f)
				angular = DirectX::XMVectorScale(DirectX::XMVectorSet(turn.x, turn.y, turn.z, 0.0f), 2.0f * std::atan2(sine, turn.w) / (sine * ragdoll.recordedTime));

			// far faster than that is not movement but a jump, such as a teleport
			if (DirectX::XMVectorGetX(DirectX::XMVector3Length(linear)) > options.maxSpeed * 3.0f)
			{
				linear = DirectX::XMVectorZero();
				angular = DirectX::XMVectorZero();
			}
		}

		const auto limit = [](XMVECTOR value, float most)
			{
				const float length = DirectX::XMVectorGetX(DirectX::XMVector3Length(value));

				return ToFloat3(length > most ? DirectX::XMVectorScale(value, most / length) : value);
			};

		return { limit(DirectX::XMVectorAdd(linear, Load(options.velocity)), options.maxSpeed), limit(angular, maxAngularSpeed) };
	}

	// gives the animator the pose of the bodies
	void ApplyBodies(Registry& registry, Entity entity, RagdollComponent& ragdoll, DirectX::FXMMATRIX world, float alpha)
	{
		AnimatorComponent& animator = GetAnimator(registry, entity);
		const Skeleton& skeleton = animator.GetAnimations()->skeleton;
		const std::uint32_t count = skeleton.GetJointCount();

		const XMMATRIX toModel = DirectX::XMMatrixInverse(nullptr, world);
		const bool isPart = !ragdoll.mask.IsEmpty();
		const std::vector<XMMATRIX>& animated = animator.GetModelMatrices();

		std::vector<const Bone*> boneOfJoint(count, nullptr);

		for (const Bone& bone : ragdoll.bones)
			if (bone.body != nullptr && !bone.isAnchor)
				boneOfJoint[bone.joint] = &bone;

		ragdoll.pose = ragdoll.startPose.joints;

		std::vector<XMMATRIX> models(count);

		for (std::uint32_t i = 0; i < count; i++)
		{
			const std::uint32_t parent = skeleton.GetJoints()[i].parent;
			const XMMATRIX parentModel = parent == Joint::none ? DirectX::XMMatrixIdentity() : models[parent];
			const Bone* bone = boneOfJoint[i];
			JointTransform& joint = ragdoll.pose[i];

			// outside of the falling part the animation goes on
			if (isPart && ragdoll.mask.GetWeights()[i] <= 0.0f)
			{
				models[i] = animated[i];
				continue;
			}

			if (bone != nullptr)
			{
				const PhysicsPose current = bone->body->GetPose();

				const XMVECTOR position = DirectX::XMVectorLerp(Load(bone->previousPose.position), Load(current.position), alpha);
				const XMVECTOR rotation = DirectX::XMQuaternionSlerp(Load(bone->previousPose.rotation), Load(current.rotation), alpha);
				const XMVECTOR frame = DirectX::XMQuaternionMultiply(DirectX::XMQuaternionInverse(Load(bone->rotation)), rotation);

				XMMATRIX frameWorld = DirectX::XMMatrixRotationQuaternion(frame);
				frameWorld.r[3] = DirectX::XMVectorSetW(DirectX::XMVectorSubtract(position, DirectX::XMVector3Rotate(Load(bone->position), frame)), 1.0f);

				const XMFLOAT3& scale = ragdoll.modelScales[i];
				const XMMATRIX model = DirectX::XMMatrixScaling(scale.x, scale.y, scale.z) * GetJointFrame(frameWorld * toModel);
				const XMMATRIX local = model * DirectX::XMMatrixInverse(nullptr, parentModel);

				XMVECTOR localScale, localRotation, localPosition;

				if (DirectX::XMMatrixDecompose(&localScale, &localRotation, &localPosition, local))
				{
					joint.rotation = ToFloat4(DirectX::XMQuaternionNormalize(localRotation));

					// other bones keep the length of the skeleton, so that the mesh is never stretched
					if (!bone->followsJoint)
						joint.position = ToFloat3(localPosition);
				}
			}

			models[i] = Compose(joint) * parentModel;
		}

		animator.SetPose(ragdoll.pose, 1.0f, ragdoll.mask);
		DirectX::XMStoreFloat4x4(&ragdoll.appliedWorld, world);
	}

	// vertices which each joint moves most, in its frame
	std::vector<std::vector<XMFLOAT3>> CollectPoints(Registry& registry, Entity entity, const AnimationSet& animations)
	{
		const Skeleton& skeleton = animations.skeleton;

		AnimationPose pose;
		pose.SetBindPose(skeleton);

		std::vector<XMMATRIX> matrices;
		pose.CalculateModelMatrices(skeleton, matrices);

		std::vector<std::vector<XMFLOAT3>> points(skeleton.GetJointCount());

		// from the space of a joint, which may be scaled, to its frame
		std::vector<XMMATRIX> toFrame;

		for (const XMMATRIX& matrix : matrices)
			toFrame.push_back(matrix * DirectX::XMMatrixInverse(nullptr, GetJointFrame(matrix)));

		const auto add = [&](std::uint32_t joint, XMVECTOR jointSpace)
			{
				points[joint].push_back(ToFloat3(DirectX::XMVector3Transform(jointSpace, toFrame[joint])));
			};

		const std::optional<AnimationSets::Source> source = AnimationSets::Find(animations);

		if (source)
		{
			const std::shared_ptr<const ModelData> model = ModelContent::LoadShared(source->path);

			for (const auto& [node, unscaled] : model->skins)
			{
				const SkinData skin = ScaleSkin(unscaled, source->scale);

				for (std::size_t i = 0; i < skin.meshes.size(); i++)
				{
					const MeshData& mesh = model->meshes[model->nodes[node].meshes[i]];

					for (std::size_t vertex = 0; vertex < skin.meshes[i].size(); vertex++)
					{
						const VertexInfluences& influences = skin.meshes[i][vertex];
						const std::size_t most = static_cast<std::size_t>(std::ranges::max_element(influences.weights) - influences.weights.begin());
						const SkinPaletteEntry& entry = skin.palette[influences.indices[most]];
						const XMVECTOR position = DirectX::XMVectorScale(Load(mesh.positions[vertex]), source->scale);

						add(entry.joint, DirectX::XMVector3Transform(position, DirectX::XMLoadFloat4x4(&entry.inverseBind)));
					}
				}
			}
		}
		// animations made by code: the boxes around the vertices of the skins
		else
		{
			registry.ForEach<SkinComponent>([&](Entity, const SkinComponent& skin)
				{
					if (skin.animator != entity)
						return;

					for (std::size_t i = 0; i < skin.palette.size(); i++)
					{
						const BoundingBox& box = skin.jointBounds[i];

						if (box.min.x > box.max.x)
							continue;

						for (int corner = 0; corner < 8; corner++)
							add(skin.palette[i].joint, DirectX::XMVectorSet(corner & 1 ? box.max.x : box.min.x,
								corner & 2 ? box.max.y : box.min.y, corner & 4 ? box.max.z : box.min.z, 1.0f));
					}
				});
		}

		return points;
	}
}

std::shared_ptr<const RagdollDescription> Ragdolls::CreateDescription(Scene& scene, Entity entity, const RagdollGenerationOptions& options)
{
	Registry& registry = scene.GetRegistry();
	const std::shared_ptr<const AnimationSet> animations = GetAnimator(registry, entity).GetAnimations();

	RagdollGenerationOptions sized = options;
	sized.worldScale *= GetUniformScale(GetWorld(registry, entity));

	struct Cached
	{
		std::weak_ptr<const AnimationSet> animations;
		std::weak_ptr<const RagdollDescription> description;
	};

	// main thread only, like the animation sets themselves
	static std::map<std::tuple<const AnimationSet*, float, float, std::size_t, float>, Cached> cache;

	Cached& cached = cache[{ animations.get(), sized.worldScale, sized.minPartSize, sized.maxBodies, sized.density }];

	if (cached.animations.lock() == animations)
		if (std::shared_ptr<const RagdollDescription> description = cached.description.lock())
			return description;

	const std::vector<std::vector<XMFLOAT3>> points = CollectPoints(registry, entity, *animations);
	auto description = std::make_shared<const RagdollDescription>(CreateRagdollDescription(*animations, points, sized));

	cached = { animations, description };

	return description;
}

void Ragdolls::Add(Scene& scene, Entity entity, std::shared_ptr<const RagdollDescription> description)
{
	Registry& registry = scene.GetRegistry();

	THROW_INTERNAL_ERROR_IF("Tried to add a ragdoll to a destroyed entity", !scene.IsAlive(entity));
	THROW_OBJECT_STATE_ERROR_IF("Entity already has a ragdoll", registry.Has<RagdollComponent>(entity));

	const std::shared_ptr<const AnimationSet> animations = GetAnimator(registry, entity).GetAnimations();

	if (description == nullptr)
		description = CreateDescription(scene, entity);

	RagdollComponent ragdoll;
	ragdoll.entityScale = GetUniformScale(GetWorld(registry, entity));
	ragdoll.bones = ResolveBones(*description, *animations, ragdoll.entityScale);
	ragdoll.description = std::move(description);

	registry.Add<RagdollComponent>(entity, std::move(ragdoll));
}

void Ragdolls::Start(Scene& scene, Entity entity, PhysicsWorld& physics, const StartOptions& options)
{
	Registry& registry = scene.GetRegistry();

	THROW_INTERNAL_ERROR_IF("Tried to start a ragdoll of a destroyed entity", !scene.IsAlive(entity));

	if (!registry.Has<RagdollComponent>(entity))
		Add(scene, entity);

	RagdollComponent& ragdoll = GetRagdoll(registry, entity);
	AnimatorComponent& animator = GetAnimator(registry, entity);
	const AnimationSet& animations = *animator.GetAnimations();
	const Skeleton& skeleton = animations.skeleton;
	const RagdollDescription& description = *ragdoll.description;

	THROW_OBJECT_STATE_ERROR_IF("Ragdoll is falling already", ragdoll.state == RagdollComponent::State::Falling);

	// matrices of the pose as it is now, without advancing
	animator.Refresh();

	const XMMATRIX world = GetWorld(registry, entity);

	if (const float scale = GetUniformScale(world); std::abs(scale - ragdoll.entityScale) > 0.0001f * scale)
	{
		ragdoll.entityScale = scale;
		ragdoll.bones = ResolveBones(description, animations, scale);
		ragdoll.hasRecord = false;
	}

	std::vector<Bone>& bones = ragdoll.bones;

	// what falls
	std::vector<bool> falls(bones.size(), true);
	int anchor = -1;
	BoneMask mask;

	if (!options.joint.empty())
	{
		const std::uint32_t from = skeleton.FindJoint(options.joint);

		THROW_INTERNAL_ERROR_IF(("There is no joint \"" + options.joint + "\"").c_str(), from == Joint::none);

		BoneMask part(skeleton, 0.0f);
		part.Include(skeleton, options.joint);

		for (std::size_t i = 0; i < bones.size(); i++)
			falls[i] = part.GetWeights()[bones[i].joint] > 0.0f;

		THROW_INTERNAL_ERROR_IF("No ragdoll body is on the joint or below it", std::ranges::find(falls, true) == falls.end());

		for (std::size_t i = 0; i < bones.size(); i++)
			if (falls[i] && bones[i].parent != -1 && !falls[static_cast<std::size_t>(bones[i].parent)])
				anchor = bones[i].parent;

		// without a body which stays it is the whole character
		if (anchor != -1)
			mask = std::move(part);
		else
			falls.assign(bones.size(), true);
	}

	ragdoll.startPose = animator.GetPose();

	const std::vector<XMMATRIX>& matrices = animator.GetModelMatrices();

	ragdoll.modelScales.clear();

	for (const XMMATRIX& matrix : matrices)
		ragdoll.modelScales.push_back({ DirectX::XMVectorGetX(DirectX::XMVector3Length(matrix.r[0])),
			DirectX::XMVectorGetX(DirectX::XMVector3Length(matrix.r[1])), DirectX::XMVectorGetX(DirectX::XMVector3Length(matrix.r[2])) });

	// the pose in which the joints are made: the current one, with the bones as they are bound. Its angles are 0
	AnimationPose reference = ragdoll.startPose;

	for (std::size_t i = 0; i < bones.size(); i++)
		if (falls[i] || static_cast<int>(i) == anchor)
			reference.joints[bones[i].joint].rotation = skeleton.GetJoints()[bones[i].joint].bindTransform.rotation;

	std::vector<XMMATRIX> referenceMatrices;
	reference.CalculateModelMatrices(skeleton, referenceMatrices);

	const float lengthScale = ragdoll.entityScale * animations.scale / description.scale;

	std::vector<PhysicsPose> referencePoses(bones.size());
	std::vector<PhysicsPose> poses(bones.size());

	// removes what was made if something throws
	try
	{
		for (std::size_t i = 0; i < bones.size(); i++)
		{
			Bone& bone = bones[i];

			if (!falls[i] && static_cast<int>(i) != anchor)
				continue;

			const RagdollBody& source = description.bodies[bone.description];
			referencePoses[i] = GetBodyPose(bone, referenceMatrices[bone.joint] * world);
			poses[i] = GetBodyPose(bone, matrices[bone.joint] * world);

			PhysicsBodyDescription body;
			body.shape = CreateShape(source, lengthScale);
			body.motionType = falls[i] ? PhysicsMotionType::Dynamic : PhysicsMotionType::Kinematic;
			body.position = referencePoses[i].position;
			body.rotation = referencePoses[i].rotation;
			body.mass = source.mass;
			body.linearDamping = description.linearDamping;
			body.angularDamping = description.angularDamping;
			body.layer = options.layer;
			body.friction = description.friction;
			body.sleepThreshold = sleepThreshold;
			body.maxDepenetrationVelocity = options.maxDepenetrationVelocity;
			body.userData = entity.ToUserData();

			bone.body = physics.CreateBody(body);
			bone.isAnchor = !falls[i];
		}

		std::vector<std::pair<std::size_t, std::size_t>> joined;

		for (std::size_t i = 0; i < bones.size(); i++)
		{
			const Bone& bone = bones[i];

			if (!falls[i] || bone.parent == -1 || bones[static_cast<std::size_t>(bone.parent)].body == nullptr)
				continue;

			const std::size_t parent = static_cast<std::size_t>(bone.parent);
			const RagdollBody& source = description.bodies[bone.description];
			const XMMATRIX jointWorld = referenceMatrices[bone.joint] * world;
			const XMVECTOR jointRotation = GetRotation(jointWorld);

			const XMVECTOR axis = DirectX::XMVector3Rotate(Load(source.twistAxis), jointRotation);
			const XMVECTOR swingAxis = DirectX::XMVector3Rotate(Load(source.swingAxis), jointRotation);

			// where the current pose is relative to the limits
			const XMVECTOR frame = GetLimitFrame(axis, swingAxis);

			const auto frameNow = [&](std::size_t index)
				{
					const XMVECTOR inBody = DirectX::XMQuaternionMultiply(frame, DirectX::XMQuaternionInverse(Load(referencePoses[index].rotation)));

					return DirectX::XMQuaternionMultiply(inBody, Load(poses[index].rotation));
				};

			const XMFLOAT3 angles = GetSwingTwist(DirectX::XMQuaternionMultiply(frameNow(i), DirectX::XMQuaternionInverse(frameNow(parent))));

			PhysicsBallJointDescription joint;
			joint.bodyA = bone.body.get();
			joint.bodyB = bones[parent].body.get();
			joint.anchor = ToFloat3(jointWorld.r[3]);
			joint.axis = ToFloat3(axis);
			joint.swingAxis = ToFloat3(swingAxis);
			joint.twistLimits = Widen(source.twist, angles.x);
			joint.swingLimits = PhysicsSwingLimits{ Widen(source.swingY, angles.y), Widen(source.swingZ, angles.z) };

			ragdoll.joints.push_back(physics.CreateBallJoint(joint));
			joined.emplace_back(parent, i);
		}

		// Bodies which are close in the skeleton or overlap would push each other apart forever. A joint without limits
		// keeps them from colliding
		const auto isNear = [&](std::size_t a, std::size_t b)
			{
				const int parentA = bones[a].parent;
				const int parentB = bones[b].parent;

				return (parentA != -1 && (parentA == parentB || bones[static_cast<std::size_t>(parentA)].parent == static_cast<int>(b))) ||
					(parentB != -1 && bones[static_cast<std::size_t>(parentB)].parent == static_cast<int>(a));
			};

		for (std::size_t a = 0; a < bones.size(); a++)
			for (std::size_t b = a + 1; b < bones.size(); b++)
			{
				if (bones[a].body == nullptr || bones[b].body == nullptr || (bones[a].isAnchor && bones[b].isAnchor))
					continue;

				if (std::ranges::find(joined, std::pair(a, b)) != joined.end() || std::ranges::find(joined, std::pair(b, a)) != joined.end())
					continue;

				const auto overlaps = [&](const std::vector<PhysicsPose>& at)
					{
						return GetGap(GetSegment(description.bodies[bones[a].description], lengthScale, at[a]),
							GetSegment(description.bodies[bones[b].description], lengthScale, at[b])) < 0.0f;
					};

				if (!isNear(a, b) && !overlaps(referencePoses) && !overlaps(poses))
					continue;

				// a distance joint without limits holds nothing, a ball joint would pin them to each other
				PhysicsDistanceJointDescription joint;
				joint.bodyA = bones[a].isAnchor ? bones[b].body.get() : bones[a].body.get();
				joint.bodyB = bones[a].isAnchor ? bones[a].body.get() : bones[b].body.get();
				joint.anchor = joint.bodyA->GetPose().position;
				joint.anchorB = joint.bodyB->GetPose().position;

				ragdoll.joints.push_back(physics.CreateDistanceJoint(joint));
			}

		for (std::size_t i = 0; i < bones.size(); i++)
		{
			Bone& bone = bones[i];

			if (bone.body == nullptr)
				continue;

			const Velocity velocity = GetVelocity(ragdoll, bone, options);

			bone.body->SetPose(poses[i].position, poses[i].rotation);
			bone.previousPose = poses[i];
			bone.currentPose = poses[i];

			if (bone.isAnchor)
				bone.body->SetKinematicTarget(poses[i].position, poses[i].rotation);
			else
			{
				bone.body->SetLinearVelocity(velocity.linear);
				bone.body->SetAngularVelocity(velocity.angular);
			}
		}
	}
	catch (...)
	{
		RemoveBodies(ragdoll);
		throw;
	}

	ragdoll.mask = std::move(mask);
	ragdoll.state = RagdollComponent::State::Falling;
	ragdoll.isApplied = false;
	ragdoll.hasRecord = false;
	DirectX::XMStoreFloat4x4(&ragdoll.appliedWorld, world);

	animator.SetPose(ragdoll.startPose.joints, 1.0f, ragdoll.mask);
}

void Ragdolls::AddImpulse(Scene& scene, Entity entity, const XMFLOAT3& point, const XMFLOAT3& impulse)
{
	RagdollComponent& ragdoll = GetRagdoll(scene.GetRegistry(), entity);

	const float scale = ragdoll.entityScale * GetAnimator(scene.GetRegistry(), entity).GetAnimations()->scale / ragdoll.description->scale;

	PhysicsBody* nearest = nullptr;
	float smallest = FLT_MAX;

	for (const Bone& bone : ragdoll.bones)
	{
		if (bone.body == nullptr || bone.isAnchor)
			continue;

		const float gap = GetGap(GetSegment(ragdoll.description->bodies[bone.description], scale, bone.body->GetPose()),
			{ Load(point), Load(point), 0.0f });

		if (gap < smallest)
		{
			smallest = gap;
			nearest = bone.body.get();
		}
	}

	THROW_OBJECT_STATE_ERROR_IF("Ragdoll is not falling", nearest == nullptr);

	nearest->AddImpulseAtPosition(impulse, point);
}

void Ragdolls::GetUp(Scene& scene, Entity entity, PhysicsWorld& physics, const GetUpOptions& options)
{
	Registry& registry = scene.GetRegistry();
	RagdollComponent& ragdoll = GetRagdoll(registry, entity);
	AnimatorComponent& animator = GetAnimator(registry, entity);
	const AnimationSet& animations = *animator.GetAnimations();
	const Skeleton& skeleton = animations.skeleton;

	THROW_OBJECT_STATE_ERROR_IF("Ragdoll is not falling", ragdoll.state != RagdollComponent::State::Falling);
	THROW_INTERNAL_ERROR_IF("Time to get up has to be finite, and zero or positive", !(options.duration >= 0.0f) || !std::isfinite(options.duration));

	// checked before anything changes
	std::uint32_t clip = 0;

	if (ragdoll.mask.IsEmpty())
	{
		clip = options.clip.empty() ? 0 : animations.FindClip(options.clip);

		THROW_INTERNAL_ERROR_IF(("There is no animation clip \"" + options.clip + "\"").c_str(), clip >= animations.clips.size());
	}

	ragdoll.state = RagdollComponent::State::GettingUp;
	ragdoll.blendTime = options.duration;
	ragdoll.blendElapsed = 0.0f;

	if (!ragdoll.mask.IsEmpty())
	{
		RemoveBodies(ragdoll);
		return;
	}

	animator.Refresh();

	const XMMATRIX world = GetWorld(registry, entity);
	const std::vector<XMMATRIX> matrices = animator.GetModelMatrices();
	AnimationPose pose = animator.GetPose();

	const std::uint32_t hips = ragdoll.bones.front().joint;
	const XMMATRIX hipsWorld = matrices[hips] * world;

	AnimationPose target;
	target.Sample(skeleton, animations.clips[clip], 0.0f);

	std::vector<XMMATRIX> targetMatrices;
	target.CalculateModelMatrices(skeleton, targetMatrices);

	RemoveBodies(ragdoll);

	// the entity turns around the up axis as far as the hips did from where the clip has them
	XMVECTOR scale, rotation, position;

	THROW_INTERNAL_ERROR_IF("Entity of a ragdoll can't have a scale of zero", !DirectX::XMMatrixDecompose(&scale, &rotation, &position, world));

	const XMFLOAT4 turn = ToFloat4(DirectX::XMQuaternionMultiply(
		DirectX::XMQuaternionInverse(GetRotation(targetMatrices[hips] * world)), GetRotation(hipsWorld)));
	const float length = std::hypot(turn.y, turn.w);

	// upside down there is no direction to take
	if (length > 0.3f)
		rotation = DirectX::XMQuaternionNormalize(DirectX::XMQuaternionMultiply(rotation, DirectX::XMVectorSet(0.0f, turn.y / length, 0.0f, turn.w / length)));

	const XMVECTOR offset = DirectX::XMVector3Rotate(DirectX::XMVectorMultiply(targetMatrices[hips].r[3], scale), rotation);

	XMFLOAT3 place = ToFloat3(DirectX::XMVectorSubtract(hipsWorld.r[3], offset));
	const XMFLOAT3 hipsPlace = ToFloat3(hipsWorld.r[3]);

	{
		PhysicsQueryFilter filter;
		filter.layerMask = options.groundLayers;

		const float height = std::abs(DirectX::XMVectorGetY(offset));
		const std::optional<PhysicsRaycastHit> ground = physics.Raycast({ hipsPlace.x, hipsPlace.y + 0.3f * height, hipsPlace.z },
			{ 0.0f, -1.0f, 0.0f }, 5.0f * height + 1.0f, filter);

		if (ground)
			place.y = ground->point.y;
	}

	TransformComponent& transform = registry.Get<TransformComponent>(entity);

	if (registry.Has<PhysicsComponent>(entity))
		PhysicsSystem::Teleport(registry, entity, place, ToFloat4(rotation));
	else
	{
		const Entity parent = registry.Get<HierarchyComponent>(entity).parent;

		XMMATRIX local = DirectX::XMMatrixAffineTransformation(scale, DirectX::XMVectorZero(), rotation, Load(place));

		if (!parent.IsNull())
			local = local * DirectX::XMMatrixInverse(nullptr, GetWorld(registry, parent));

		XMVECTOR localScale, localRotation, localPosition;

		if (DirectX::XMMatrixDecompose(&localScale, &localRotation, &localPosition, local))
		{
			transform.SetPosition(ToFloat3(localPosition));
			transform.SetQuaternionRotation(localRotation);
		}
	}

	// the same pose in the world, relative to the new place
	const XMMATRIX newWorld = GetWorld(registry, entity);
	const XMMATRIX change = world * DirectX::XMMatrixInverse(nullptr, newWorld);

	std::vector<XMMATRIX> moved(skeleton.GetJointCount());

	for (std::uint32_t i = 0; i < skeleton.GetJointCount(); i++)
	{
		const std::uint32_t parent = skeleton.GetJoints()[i].parent;
		const XMMATRIX parentModel = parent == Joint::none ? DirectX::XMMatrixIdentity() : moved[parent];

		for (const Bone& bone : ragdoll.bones)
			if (bone.joint == i && !bone.followsJoint)
			{
				XMVECTOR localScale, localRotation, localPosition;

				if (DirectX::XMMatrixDecompose(&localScale, &localRotation, &localPosition,
					matrices[i] * change * DirectX::XMMatrixInverse(nullptr, parentModel)))
				{
					pose.joints[i].position = ToFloat3(localPosition);
					pose.joints[i].rotation = ToFloat4(DirectX::XMQuaternionNormalize(localRotation));
				}
			}

		moved[i] = Compose(pose.joints[i]) * parentModel;
	}

	ragdoll.pose = pose.joints;

	animator.Stop();
	animator.Play(clip);
	animator.SetPose(ragdoll.pose, options.duration > 0.0f ? 1.0f : 0.0f);
	// the entity has moved, so the old matrices would show the character elsewhere
	animator.Refresh();
}

void Ragdolls::Stop(Scene& scene, Entity entity)
{
	RagdollComponent& ragdoll = GetRagdoll(scene.GetRegistry(), entity);

	if (ragdoll.state == RagdollComponent::State::Animated)
		return;

	RemoveBodies(ragdoll);
	ragdoll.state = RagdollComponent::State::Animated;
	GetAnimator(scene.GetRegistry(), entity).ClearPose();
}

bool Ragdolls::IsFalling(const Scene& scene, Entity entity)
{
	const RagdollComponent* ragdoll = scene.GetRegistry().TryGet<RagdollComponent>(entity);

	return ragdoll != nullptr && ragdoll->state == RagdollComponent::State::Falling;
}

bool Ragdolls::IsGettingUp(const Scene& scene, Entity entity)
{
	const RagdollComponent* ragdoll = scene.GetRegistry().TryGet<RagdollComponent>(entity);

	return ragdoll != nullptr && ragdoll->state == RagdollComponent::State::GettingUp;
}

bool Ragdolls::IsAtRest(const Scene& scene, Entity entity)
{
	return IsFalling(scene, entity) && IsAsleep(scene.GetRegistry().Get<RagdollComponent>(entity));
}

std::optional<Ragdolls::Hit> Ragdolls::Raycast(Scene& scene, const XMFLOAT3& origin, const XMFLOAT3& direction, float maxDistance)
{
	std::optional<Hit> result;

	const XMVECTOR from = Load(origin);
	const XMVECTOR to = DirectX::XMVectorAdd(from, DirectX::XMVectorScale(Load(direction), maxDistance));

	scene.GetRegistry().ForEach<RagdollComponent, AnimatorComponent>([&](Entity entity, const RagdollComponent& ragdoll, const AnimatorComponent& animator)
		{
			if (!scene.IsAlive(entity))
				return;

			const float scale = ragdoll.entityScale * animator.GetAnimations()->scale / ragdoll.description->scale;

			for (std::size_t i = 0; i < ragdoll.bones.size(); i++)
			{
				const Bone& bone = ragdoll.bones[i];
				const bool isSimulated = bone.body != nullptr && !bone.isAnchor;

				if (!isSimulated && !ragdoll.hasRecord)
					continue;

				const Segment segment = GetSegment(ragdoll.description->bodies[bone.description], scale, isSimulated ? bone.body->GetPose() : bone.currentPose);
				const auto [s, t] = FindClosest(from, to, segment.from, segment.to);

				const XMVECTOR offset = DirectX::XMVectorSubtract(DirectX::XMVectorLerp(from, to, s), DirectX::XMVectorLerp(segment.from, segment.to, t));
				const float square = DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(offset));

				if (square > segment.radius * segment.radius)
					continue;

				const float distance = (std::max)(s * maxDistance - std::sqrt(segment.radius * segment.radius - square), 0.0f);

				if (!result || distance < result->distance)
					result = Hit{ entity, static_cast<std::uint32_t>(i),
						ToFloat3(DirectX::XMVectorAdd(from, DirectX::XMVectorScale(Load(direction), distance))), distance };
			}
		});

	return result;
}

void Ragdolls::StorePreviousPoses(Registry& registry)
{
	registry.ForEach<RagdollComponent>([](Entity, RagdollComponent& ragdoll)
		{
			if (ragdoll.state != RagdollComponent::State::Falling || (ragdoll.isApplied && IsAsleep(ragdoll)))
				return;

			for (Bone& bone : ragdoll.bones)
			{
				if (bone.body == nullptr)
					continue;

				if (!bone.isAnchor)
					bone.previousPose = bone.body->GetPose();
				else
				{
					// a target wakes the body, so one which does not move gets none
					const PhysicsPose pose = bone.body->GetPose();

					if (std::memcmp(&pose, &bone.currentPose, sizeof(pose)) != 0)
						bone.body->SetKinematicTarget(bone.currentPose.position, bone.currentPose.rotation);
				}
			}
		});
}

void Ragdolls::ApplyPoses(Registry& registry, float alpha)
{
	registry.ForEach<RagdollComponent>([&](Entity entity, RagdollComponent& ragdoll)
		{
			if (ragdoll.state != RagdollComponent::State::Falling)
				return;

			const bool isAsleep = IsAsleep(ragdoll);
			const XMMATRIX world = GetWorld(registry, entity);

			XMFLOAT4X4 current;
			DirectX::XMStoreFloat4x4(&current, world);

			// sleeping bodies whose pose the animator has cost nothing more
			if (isAsleep && ragdoll.isApplied && ragdoll.mask.IsEmpty() && std::memcmp(&current, &ragdoll.appliedWorld, sizeof(current)) == 0)
				return;

			if (isAsleep)
				for (Bone& bone : ragdoll.bones)
					if (bone.body != nullptr && !bone.isAnchor)
						bone.previousPose = bone.body->GetPose();

			ApplyBodies(registry, entity, ragdoll, world, isAsleep ? 1.0f : alpha);
			ragdoll.isApplied = isAsleep;
		});
}

void Ragdolls::Advance(Registry& registry, float deltaTime)
{
	registry.ForEach<RagdollComponent, AnimatorComponent>([&](Entity, RagdollComponent& ragdoll, AnimatorComponent& animator)
		{
			if (ragdoll.state != RagdollComponent::State::GettingUp)
				return;

			ragdoll.blendElapsed += (std::max)(deltaTime, 0.0f);

			const float progress = ragdoll.blendTime > 0.0f ? (std::min)(ragdoll.blendElapsed / ragdoll.blendTime, 1.0f) : 1.0f;

			if (progress < 1.0f && animator.HasPose())
				animator.SetPoseWeight(1.0f - progress * progress * (3.0f - 2.0f * progress));
			else
			{
				animator.ClearPose();
				ragdoll.state = RagdollComponent::State::Animated;
				ragdoll.mask = {};
			}
		});
}

void Ragdolls::Record(Registry& registry, float deltaTime)
{
	if (!(deltaTime > 0.0f))
		return;

	registry.ForEach<RagdollComponent, AnimatorComponent>([&](Entity entity, RagdollComponent& ragdoll, const AnimatorComponent& animator)
		{
			// a whole character which falls has no animated bones
			if (animator.GetPoseRevision() == 0 || (ragdoll.state == RagdollComponent::State::Falling && ragdoll.mask.IsEmpty()))
				return;

			const XMMATRIX world = GetWorld(registry, entity);

			for (Bone& bone : ragdoll.bones)
			{
				if (bone.body != nullptr && !bone.isAnchor)
					continue;

				bone.previousPose = bone.currentPose;
				bone.currentPose = GetBodyPose(bone, animator.GetModelMatrices()[bone.joint] * world);
			}

			ragdoll.recordedTime = ragdoll.hasRecord ? deltaTime : 0.0f;
			ragdoll.hasRecord = true;
		});
}
