// ragdolls, headless
#include "TestApplication.h"

#include "Animation/AnimationSets.h"
#include "Animation/RagdollDescription.h"
#include "Assets/DataFile.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/RagdollComponent.h"
#include "Scene/Ragdolls.h"
#include "Scene/SceneFile.h"
#include "Scene/Systems/TransformSystem.h"

#include <doctest/doctest.h>

#include <filesystem>

namespace
{
	using namespace DirectX;

	constexpr const char* fox = "Assets/Models/glTF/Fox/glTF/Fox.gltf";
	constexpr const char* man = "Assets/Models/glTF/CesiumMan/glTF/CesiumMan.gltf";
	constexpr float frame = 0.02f;

	// a ground at height 0 and characters on it
	struct World
	{
		TestApplication application;
		std::unique_ptr<PhysicsBody> ground;

		World()
		{
			application.Step(0.001f);

			PhysicsBodyDescription description;
			description.shape = std::make_shared<PhysicsBoxShape>(XMFLOAT3{ 100.0f, 1.0f, 100.0f });
			description.motionType = PhysicsMotionType::Static;
			description.position = { 0.0f, -1.0f, 0.0f };
			ground = application.physics->CreateBody(description);
		}

		Entity Add(const char* model, float scale, XMFLOAT3 position, const char* clip = "", float speed = 1.0f)
		{
			const Entity root = application.scene.AddModelFromFile(model, scale);
			application.GetTransform(root).SetPosition(position);

			AnimatorComponent& animator = Animator(root);
			animator.Play(*clip == '\0' ? 0u : animator.GetAnimations()->FindClip(clip), 0.0f, true, speed);

			return root;
		}

		AnimatorComponent& Animator(Entity entity)
		{
			return application.scene.GetRegistry().Get<AnimatorComponent>(entity);
		}

		RagdollComponent& Ragdoll(Entity entity)
		{
			return application.scene.GetRegistry().Get<RagdollComponent>(entity);
		}

		void Run(float seconds)
		{
			for (float time = 0.0f; time < seconds - 0.001f; time += frame)
				application.Step(frame);
		}

		void Start(Entity entity, const Ragdolls::StartOptions& options = {})
		{
			Ragdolls::Start(application.scene, entity, *application.physics, options);
		}

		void GetUp(Entity entity, const char* clip = "", float duration = 0.5f)
		{
			Ragdolls::GetUp(application.scene, entity, *application.physics, { clip, duration });
		}

		// positions of all joints in the world
		std::vector<XMFLOAT3> GetJoints(Entity entity)
		{
			const XMMATRIX world = TransformSystem::CalculateWorldMatrix(application.scene.GetRegistry(), entity);

			std::vector<XMFLOAT3> positions;

			for (const XMMATRIX& joint : Animator(entity).GetModelMatrices())
			{
				positions.emplace_back();
				XMStoreFloat3(&positions.back(), XMVector3Transform(joint.r[3], world));
			}

			return positions;
		}

		// of the joints which have a body
		std::vector<XMFLOAT3> GetBodyJoints(Entity entity)
		{
			const std::vector<XMFLOAT3> joints = GetJoints(entity);
			std::vector<XMFLOAT3> positions;

			for (const RagdollComponent::Bone& bone : Ragdoll(entity).bones)
				positions.push_back(joints[bone.joint]);

			return positions;
		}

		float GetLowestBody(Entity entity)
		{
			float lowest = FLT_MAX;

			for (const RagdollComponent::Bone& bone : Ragdoll(entity).bones)
				lowest = std::min(lowest, bone.body->GetPose().position.y);

			return lowest;
		}

		float GetHighestSpeed(Entity entity)
		{
			float highest = 0.0f;

			for (const RagdollComponent::Bone& bone : Ragdoll(entity).bones)
				if (bone.body != nullptr)
				{
					const XMFLOAT3 velocity = bone.body->GetLinearVelocity();
					highest = std::max(highest, std::hypot(velocity.x, velocity.y, velocity.z));
				}

			return highest;
		}

		// seconds until it is at rest, or a large number
		float Settle(Entity entity, float most = 15.0f)
		{
			for (float time = 0.0f; time < most; time += frame)
			{
				application.Step(frame);

				if (Ragdolls::IsAtRest(application.scene, entity))
					return time;
			}

			return FLT_MAX;
		}
	};

	float GetDistance(const XMFLOAT3& a, const XMFLOAT3& b)
	{
		return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z);
	}

	// how far the joints are turned out of their limits, in radians. The limits are those of the description,
	// measured from the bind pose
	float GetLimitError(World& world, Entity entity, std::string* worst = nullptr)
	{
		const RagdollComponent& ragdoll = world.Ragdoll(entity);
		const Skeleton& skeleton = world.Animator(entity).GetAnimations()->skeleton;

		AnimationPose bind;
		bind.SetBindPose(skeleton);

		std::vector<XMMATRIX> matrices;
		bind.CalculateModelMatrices(skeleton, matrices);

		const auto getRotation = [](XMMATRIX matrix)
			{
				matrix = GetJointFrame(matrix);
				matrix.r[3] = g_XMIdentityR3;

				return XMQuaternionRotationMatrix(matrix);
			};

		// of the joint of a bone, as its body has it
		const auto getNow = [](const RagdollComponent::Bone& bone)
			{
				const PhysicsPose pose = bone.body->GetPose();

				return XMQuaternionMultiply(XMQuaternionInverse(XMLoadFloat4(&bone.rotation)), XMLoadFloat4(&pose.rotation));
			};

		float error = 0.0f;

		for (std::size_t i = 1; i < ragdoll.bones.size(); i++)
		{
			const RagdollComponent::Bone& bone = ragdoll.bones[i];
			const RagdollComponent::Bone& parent = ragdoll.bones[static_cast<std::size_t>(bone.parent)];
			const RagdollBody& body = ragdoll.description->bodies[bone.description];

			const auto inParent = [&](XMVECTOR direction, XMVECTOR child, XMVECTOR above)
				{
					return XMVector3Rotate(XMVector3Rotate(direction, child), XMQuaternionInverse(above));
				};

			const XMVECTOR axis = XMLoadFloat3(&body.twistAxis);
			const XMVECTOR swingAxis = XMLoadFloat3(&body.swingAxis);
			const XMVECTOR bound = getRotation(matrices[bone.joint]);
			const XMVECTOR boundParent = getRotation(matrices[parent.joint]);

			const XMVECTOR before = inParent(axis, bound, boundParent);
			const XMVECTOR after = inParent(axis, getNow(bone), getNow(parent));
			const XMVECTOR around = inParent(swingAxis, bound, boundParent);

			// hinges are checked with their direction, other joints by the angle of the swing
			float excess = 0.0f;

			if (body.swingZ.upper < 0.2f)
			{
				const XMVECTOR flat = XMVector3Normalize(after - around * XMVectorGetX(XMVector3Dot(after, around)));
				const float angle = std::atan2(XMVectorGetX(XMVector3Dot(XMVector3Cross(before, flat), around)), XMVectorGetX(XMVector3Dot(before, flat)));

				excess = std::max(angle - body.swingY.upper, body.swingY.lower - angle);
			}
			else
			{
				const float angle = std::acos(std::clamp(XMVectorGetX(XMVector3Dot(before, after)), -1.0f, 1.0f));
				const float most = std::hypot(std::max(-body.swingY.lower, body.swingY.upper), std::max(-body.swingZ.lower, body.swingZ.upper));

				excess = angle - most;
			}

			if (excess > error)
			{
				error = excess;

				if (worst != nullptr)
					*worst = body.joint;
			}
		}

		return error;
	}
}

TEST_SUITE("Ragdoll")
{
	TEST_CASE("Bodies are made for two different skeletons")
	{
		World world;

		for (const auto& [model, scale, height] : { std::tuple(man, 1.0f, 1.5f), std::tuple(fox, 0.01f, 0.75f) })
		{
			CAPTURE(model);

			const Entity entity = world.Add(model, scale, { 0.0f, 0.0f, 0.0f });
			const auto description = Ragdolls::CreateDescription(world.application.scene, entity);

			CHECK(description->bodies.size() >= 10);
			CHECK(description->bodies.size() <= 20);

			float mass = 0.0f;

			for (const RagdollBody& body : description->bodies)
			{
				CAPTURE(body.joint);
				CHECK(body.mass > 0.0f);
				CHECK(body.swingY.lower < body.swingY.upper);
				CHECK(body.radius < height * 0.5f);
				mass += body.mass;
			}

			// metres and kilograms
			CHECK(mass > 2.0f);
			CHECK(mass < 200.0f);

			// shared by all of the model
			const Entity other = world.Add(model, scale, { 5.0f, 0.0f, 0.0f });
			CHECK(Ragdolls::CreateDescription(world.application.scene, other) == description);
		}

		// knees and elbows bend one way only
		const Entity entity = world.Add(man, 1.0f, {});
		const auto description = Ragdolls::CreateDescription(world.application.scene, entity);

		CHECK(std::ranges::count_if(description->bodies, [](const RagdollBody& body) { return body.swingY.upper > 1.5f; }) == 4);
	}

	TEST_CASE("A falling character stays above the ground, comes to rest and keeps its joints")
	{
		for (const auto& [model, scale, clip] : { std::tuple(man, 1.0f, ""), std::tuple(fox, 0.01f, "Run") })
		{
			CAPTURE(model);

			World world;
			const Entity entity = world.Add(model, scale, { 0.0f, 0.0f, 0.0f }, clip);
			Ragdolls::Add(world.application.scene, entity);
			world.Run(0.3f);

			const std::vector<XMFLOAT3> standing = world.GetBodyJoints(entity);
			const std::uint64_t revision = world.Animator(entity).GetPoseRevision();

			world.Start(entity);

			// it starts in the pose of the animation
			const std::vector<XMFLOAT3> started = world.GetBodyJoints(entity);

			for (std::size_t i = 0; i < standing.size(); i++)
				CHECK(GetDistance(standing[i], started[i]) < 0.001f);

			float lowest = FLT_MAX;
			float fastest = 0.0f;
			float worstError = 0.0f;
			std::string worst;

			for (int i = 0; i < 150; i++)
			{
				world.application.Step(frame);
				lowest = std::min(lowest, world.GetLowestBody(entity));
				fastest = std::max(fastest, world.GetHighestSpeed(entity));

				if (i > 5)
					worstError = std::max(worstError, GetLimitError(world, entity, &worst));
			}

			CHECK(lowest > -0.02f);
			CHECK(fastest < 10.0f);
			CAPTURE(worst);
			CHECK(worstError < 0.4f);
			CHECK(world.Animator(entity).GetPoseRevision() != revision);

			const float settled = world.Settle(entity);
			MESSAGE("at rest after " << settled + 3.0f << " s");
			CHECK(settled < 8.0f);
			CHECK(GetLimitError(world, entity) < 0.25f);

			// it lies
			CHECK(world.GetBodyJoints(entity).front().y < standing.front().y * 0.7f);

			// the bones keep their lengths, the mesh is not stretched
			const std::vector<XMFLOAT3> lying = world.GetJoints(entity);
			const Skeleton& skeleton = world.Animator(entity).GetAnimations()->skeleton;

			AnimationPose bind;
			bind.SetBindPose(skeleton);
			std::vector<XMMATRIX> matrices;
			bind.CalculateModelMatrices(skeleton, matrices);

			for (const RagdollComponent::Bone& bone : world.Ragdoll(entity).bones)
			{
				if (!bone.followsJoint)
					continue;

				const std::uint32_t parent = skeleton.GetJoints()[bone.joint].parent;
				const float length = XMVectorGetX(XMVector3Length(matrices[bone.joint].r[3] - matrices[parent].r[3]));

				CHECK(GetDistance(lying[bone.joint], lying[parent]) == doctest::Approx(length).epsilon(0.05));
			}

			// asleep it costs nothing more, and nothing moves
			const std::uint64_t asleep = world.Animator(entity).GetPoseRevision();
			world.Run(1.0f);
			CHECK(world.Animator(entity).GetPoseRevision() == asleep);
			CHECK(world.application.scene.GetAnimationEvents().empty());
		}
	}

	TEST_CASE("The same input gives the same fall")
	{
		std::vector<XMFLOAT3> results[2];

		for (std::vector<XMFLOAT3>& result : results)
		{
			World world;
			const Entity entity = world.Add(man, 1.0f, { 0.0f, 0.0f, 0.0f });
			world.Run(0.5f);
			world.Start(entity);
			Ragdolls::AddImpulse(world.application.scene, entity, { 0.0f, 1.3f, 0.0f }, { 40.0f, 10.0f, 30.0f });
			world.Run(2.0f);

			result = world.GetJoints(entity);
		}

		for (std::size_t i = 0; i < results[0].size(); i++)
			CHECK(GetDistance(results[0][i], results[1][i]) < 0.001f);
	}

	TEST_CASE("A fall goes on with the movement, and starting inside of the ground or very fast does not explode")
	{
		World world;

		const Entity walking = world.Add(man, 1.0f, { 0.0f, 0.0f, 0.0f });
		Ragdolls::Add(world.application.scene, walking);

		for (int i = 0; i < 30; i++)
		{
			world.application.GetTransform(walking).SetPosition({ 0.0f, 0.0f, 2.0f * frame * static_cast<float>(i) });
			world.application.Step(frame);
		}

		world.Start(walking);
		CHECK(world.Ragdoll(walking).bones.front().body->GetLinearVelocity().z == doctest::Approx(2.0f).epsilon(0.3));

		// half of it below the surface
		const Entity sunk = world.Add(man, 1.0f, { 5.0f, -0.6f, 0.0f });
		world.application.Step(frame);
		world.Start(sunk);

		const Entity fast = world.Add(fox, 0.01f, { -5.0f, 0.5f, 0.0f });
		world.application.Step(frame);
		world.Start(fast, { .velocity = { 500.0f, -100.0f, 0.0f } });
		CHECK(world.GetHighestSpeed(fast) <= 15.01f);

		float fastest = 0.0f;

		for (int i = 0; i < 100; i++)
		{
			world.application.Step(frame);
			fastest = std::max(fastest, world.GetHighestSpeed(sunk));
			CHECK(world.GetLowestBody(fast) > -0.05f);
		}

		CHECK_LT(fastest, 8.0f);
		CHECK(world.Settle(sunk) < 8.0f);
		CHECK(world.Settle(fast) < 12.0f);
	}

	TEST_CASE("Getting up blends into the clip where the hips lie")
	{
		World world;
		const Entity entity = world.Add(fox, 0.01f, { 1.0f, 0.0f, 2.0f }, "Walk");
		world.Run(0.2f);
		world.Start(entity);
		Ragdolls::AddImpulse(world.application.scene, entity, { 1.0f, 0.5f, 2.0f }, { 20.0f, 0.0f, 0.0f });
		world.Settle(entity);

		const std::vector<XMFLOAT3> lying = world.GetBodyJoints(entity);

		world.GetUp(entity, "Survey", 0.5f);

		CHECK(Ragdolls::IsGettingUp(world.application.scene, entity));
		CHECK_FALSE(Ragdolls::IsFalling(world.application.scene, entity));

		// at the start it looks the same
		const std::vector<XMFLOAT3> started = world.GetBodyJoints(entity);

		for (std::size_t i = 0; i < lying.size(); i++)
		{
			CAPTURE(i);
			CHECK(GetDistance(lying[i], started[i]) < 0.01f);
		}

		const XMFLOAT3 position = world.application.GetTransform(entity).GetPosition();
		CHECK(std::hypot(position.x - lying.front().x, position.z - lying.front().z) < 0.8f);
		CHECK(position.y == doctest::Approx(0.0f).epsilon(0.01));

		world.Run(0.6f);

		CHECK_FALSE(Ragdolls::IsGettingUp(world.application.scene, entity));
		CHECK_FALSE(world.Animator(entity).HasPose());

		// exactly the clip
		const AnimationSet& set = *world.Animator(entity).GetAnimations();
		AnimationPose expected;
		expected.Sample(set.skeleton, set.clips[set.FindClip("Survey")], world.Animator(entity).GetTime());
		std::vector<XMMATRIX> matrices;
		expected.CalculateModelMatrices(set.skeleton, matrices);

		for (std::size_t i = 0; i < matrices.size(); i++)
			CHECK(XMVectorGetX(XMVector3Length(matrices[i].r[3] - world.Animator(entity).GetModelMatrices()[i].r[3])) < 0.001f);

		// and it can fall again
		world.Start(entity);
		world.Run(0.5f);
		CHECK(Ragdolls::IsFalling(world.application.scene, entity));
		Ragdolls::Stop(world.application.scene, entity);
		CHECK_FALSE(Ragdolls::IsFalling(world.application.scene, entity));
	}

	TEST_CASE("A part can fall while the rest goes on")
	{
		World world;
		const Entity entity = world.Add(man, 1.0f, { 0.0f, 0.0f, 0.0f });
		world.Run(0.2f);

		// the upper joint of one arm
		const auto description = Ragdolls::CreateDescription(world.application.scene, entity);
		const Skeleton& skeleton = world.Animator(entity).GetAnimations()->skeleton;
		const char* arm = "Skeleton_arm_joint_L__4_";
		REQUIRE(description->Find(arm) != nullptr);

		world.Start(entity, { .joint = arm });

		const std::uint32_t hand = skeleton.FindJoint("Skeleton_arm_joint_L__2_");
		const std::uint32_t foot = skeleton.FindJoint("leg_joint_R_3");
		const XMFLOAT3 handBefore = world.GetJoints(entity)[hand];
		const XMFLOAT3 footBefore = world.GetJoints(entity)[foot];

		world.Run(0.5f);
		Ragdolls::AddImpulse(world.application.scene, entity, handBefore, { 0.0f, 5.0f, 5.0f });
		world.Run(0.5f);

		CHECK(GetDistance(world.GetJoints(entity)[hand], handBefore) > 0.05f);
		CHECK(GetDistance(world.GetJoints(entity)[foot], footBefore) > 0.02f); // still walking
		CHECK(world.GetJoints(entity)[skeleton.FindJoint("Skeleton_torso_joint_2")].y > 0.6f); // still standing

		world.GetUp(entity);
		world.Run(0.7f);
		CHECK_FALSE(world.Animator(entity).HasPose());
	}

	TEST_CASE("Rays hit characters, falling or not")
	{
		World world;
		const Entity entity = world.Add(man, 1.0f, { 0.0f, 0.0f, 0.0f });
		Ragdolls::Add(world.application.scene, entity);
		world.Run(0.1f);

		const auto hit = Ragdolls::Raycast(world.application.scene, { 0.0f, 1.0f, -5.0f }, { 0.0f, 0.0f, 1.0f }, 20.0f);
		REQUIRE(hit);
		CHECK(hit->entity == entity);
		CHECK(hit->distance == doctest::Approx(4.85f).epsilon(0.05));

		CHECK_FALSE(Ragdolls::Raycast(world.application.scene, { 0.0f, 3.0f, -5.0f }, { 0.0f, 0.0f, 1.0f }, 20.0f));
		CHECK_FALSE(Ragdolls::Raycast(world.application.scene, { 0.0f, 1.0f, -5.0f }, { 0.0f, 0.0f, 1.0f }, 2.0f));

		world.Start(entity);
		CHECK(Ragdolls::Raycast(world.application.scene, { 0.0f, 1.0f, -5.0f }, { 0.0f, 0.0f, 1.0f }, 20.0f));

		// a hit on the physics body leads to the entity
		const auto body = world.application.physics->Raycast({ 0.0f, 1.0f, -5.0f }, { 0.0f, 0.0f, 1.0f }, 20.0f);
		REQUIRE(body);
		CHECK(Entity::FromUserData(body->body->GetUserData()) == entity);
	}

	TEST_CASE("Destroying during a fall removes the bodies")
	{
		World world;
		const Entity entity = world.Add(man, 1.0f, { 0.0f, 0.0f, 0.0f });
		world.Run(0.1f);
		world.Start(entity);
		world.Run(0.1f);

		world.application.scene.DestroyEntity(entity);
		world.Run(0.1f);

		CHECK(world.application.physics->OverlapSphere({ 0.0f, 1.0f, 0.0f }, 2.0f).size() == 1); // the ground
	}

	TEST_CASE("A running ragdoll is not saved, and descriptions are definitions")
	{
		World world;
		const Entity entity = world.Add(man, 1.0f, { 0.0f, 0.0f, 0.0f });
		world.Run(0.1f);
		world.Start(entity);

		const SceneSaveResult result = SceneFile::Save(world.application.scene, &AssetLibrary::GetShared());
		CHECK(std::ranges::any_of(result.issues, [](const std::string& issue) { return issue.find("ragdoll") != std::string::npos; }));

		RagdollDescription description = *world.Ragdoll(entity).description;
		description.bodies.front().mass = 12.5f;

		const std::vector<std::byte> content = DataFile::Write(description);
		const RagdollDescription read = DataFile::Read<RagdollDescription>(content);

		REQUIRE(read.bodies.size() == description.bodies.size());
		CHECK(read.bodies.front().mass == 12.5f);
		CHECK(read.bodies.back().joint == description.bodies.back().joint);
		CHECK(read.bodies.back().swingY.upper == description.bodies.back().swingY.upper);
	}

	TEST_CASE("Fifty ragdolls fall, sleep and are removed")
	{
		World world;
		std::vector<Entity> entities;

		for (int i = 0; i < 50; i++)
			entities.push_back(world.Add(i % 2 == 0 ? man : fox, i % 2 == 0 ? 1.0f : 0.01f, { 2.5f * static_cast<float>(i % 10), 0.0f, 2.5f * static_cast<float>(i / 10) }));

		world.Run(0.1f);

		for (const Entity entity : entities)
			world.Start(entity);

		world.Run(8.0f);

		int asleep = 0;

		for (const Entity entity : entities)
		{
			CHECK(world.GetLowestBody(entity) > -0.05f);
			CHECK(world.GetHighestSpeed(entity) < 0.5f);
			asleep += Ragdolls::IsAtRest(world.application.scene, entity) ? 1 : 0;
		}

		CHECK(asleep >= 48);

		for (const Entity entity : entities)
			world.application.scene.DestroyEntity(entity);

		world.Run(0.1f);
	}
}
