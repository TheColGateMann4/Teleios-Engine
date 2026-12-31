#include "AnimationLayerSampleApplication.h"

#include "Animation/AnimationPose.h"
#include "Graphics/Bindables/RenderTexture.h"
#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/CameraRenderTargetComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Components/ViewModelComponent.h"
#include "Macros/ErrorMacros.h"
#include "Networking/NetworkSampleHeadless.h" // command line words

#include <imgui.h>


namespace
{
	constexpr const char* characterModel = "Assets/Models/glTF/CesiumMan/glTF/CesiumMan.gltf";

	const DirectX::XMFLOAT3 walkCenter = { 0.0f, 0.0f, 4.0f };
	constexpr float walkRadius = 1.6f;
	constexpr float walkSpeed = 0.9f; // metres per second which the clip looks right at

	const DirectX::XMFLOAT3 monitorPosition = { -4.0f, 1.4f, 5.5f };
	const DirectX::XMFLOAT3 mirrorPosition = { 4.0f, 1.3f, 5.5f }; // it faces -x
	constexpr float screenSize = 2.0f;

	constexpr unsigned int textureSize = 768; // of all render textures

	// of the weapon in the space of the camera. Raised, the scope is in the middle of the picture
	const DirectX::XMFLOAT3 weaponAtHip = { 0.15f, -0.16f, 0.42f };
	const DirectX::XMFLOAT3 weaponRaised = { 0.0f, -0.09f, 0.3f };


	DirectX::XMVECTOR GetRotation(DirectX::FXMMATRIX matrix)
	{
		DirectX::XMVECTOR scale, rotation, translation;
		THROW_INTERNAL_ERROR_IF("Joint matrix can't be decomposed", !DirectX::XMMatrixDecompose(&scale, &rotation, &translation, matrix));

		return rotation;
	}

	// quads lie flat. This stands one up to face -z, and turns it then
	DirectX::XMFLOAT4 StandQuad(float yaw)
	{
		DirectX::XMFLOAT4 rotation;
		DirectX::XMStoreFloat4(&rotation, DirectX::XMQuaternionRotationRollPitchYaw(-DirectX::XM_PIDIV2, yaw, 0.0f));

		return rotation;
	}

	// the shortest turn from one direction to the other
	DirectX::XMVECTOR GetTurn(DirectX::FXMVECTOR from, DirectX::FXMVECTOR to)
	{
		const DirectX::XMVECTOR axis = DirectX::XMVector3Cross(from, to);
		const float angle = DirectX::XMVectorGetX(DirectX::XMVector3AngleBetweenVectors(from, to));

		if (DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(axis)) < 0.000001f)
			return DirectX::XMQuaternionIdentity();

		return DirectX::XMQuaternionRotationAxis(axis, angle);
	}

	DirectX::XMFLOAT3 ToFloat3(DirectX::FXMVECTOR vector)
	{
		DirectX::XMFLOAT3 result;
		DirectX::XMStoreFloat3(&result, vector);

		return result;
	}

	// the assets have no clip for the arms alone, so one is made from the bind pose: the right arm points to the front,
	// the left one waves
	AnimationClip BuildArmClip(const Skeleton& skeleton, const std::vector<DirectX::XMMATRIX>& bind, DirectX::FXMVECTOR front, DirectX::FXMVECTOR left)
	{
		const DirectX::XMVECTOR up = DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);

		const auto combine = [&](float frontPart, float upPart, float leftPart)
			{
				DirectX::XMVECTOR result = DirectX::XMVectorScale(front, frontPart);
				result = DirectX::XMVectorAdd(result, DirectX::XMVectorScale(up, upPart));
				result = DirectX::XMVectorAdd(result, DirectX::XMVectorScale(left, leftPart));

				return DirectX::XMVector3Normalize(result);
			};

		AnimationClip clip;
		clip.name = "Arms";
		clip.duration = 1.2f;

		// shoulder and elbow get the rotations which turn their bones into the wanted directions
		const auto addArm = [&](const char* shoulderName, const char* elbowName, const char* handName,
			DirectX::FXMVECTOR upperArm, std::initializer_list<DirectX::XMVECTOR> forearms)
			{
				const std::uint32_t shoulder = skeleton.FindJoint(shoulderName);
				const std::uint32_t elbow = skeleton.FindJoint(elbowName);
				const std::uint32_t hand = skeleton.FindJoint(handName);
				THROW_INTERNAL_ERROR_IF("Character has no arm joints", shoulder == Joint::none || elbow == Joint::none || hand == Joint::none);

				const DirectX::XMVECTOR parent = GetRotation(bind[skeleton.GetJoints()[shoulder].parent]);
				const DirectX::XMVECTOR shoulderTurn = GetTurn(DirectX::XMVectorSubtract(bind[elbow].r[3], bind[shoulder].r[3]), upperArm);
				const DirectX::XMVECTOR shoulderRotation = DirectX::XMQuaternionMultiply(GetRotation(bind[shoulder]), shoulderTurn);
				const DirectX::XMVECTOR forearmBone = DirectX::XMVector3Rotate(DirectX::XMVectorSubtract(bind[hand].r[3], bind[elbow].r[3]), shoulderTurn);
				const DirectX::XMVECTOR elbowStart = DirectX::XMQuaternionMultiply(GetRotation(bind[elbow]), shoulderTurn);

				JointTrack shoulderTrack;
				shoulderTrack.joint = shoulder;

				DirectX::XMFLOAT4 rotation;
				DirectX::XMStoreFloat4(&rotation, DirectX::XMQuaternionMultiply(shoulderRotation, DirectX::XMQuaternionConjugate(parent)));
				shoulderTrack.rotations.times = { 0.0f };
				shoulderTrack.rotations.values = { rotation };

				JointTrack elbowTrack;
				elbowTrack.joint = elbow;

				for (const DirectX::XMVECTOR& forearm : forearms)
				{
					const DirectX::XMVECTOR elbowRotation = DirectX::XMQuaternionMultiply(elbowStart, GetTurn(forearmBone, forearm));
					DirectX::XMStoreFloat4(&rotation, DirectX::XMQuaternionMultiply(elbowRotation, DirectX::XMQuaternionConjugate(shoulderRotation)));

					elbowTrack.rotations.times.push_back(forearms.size() > 1 ? clip.duration * float(elbowTrack.rotations.values.size()) / float(forearms.size() - 1) : 0.0f);
					elbowTrack.rotations.values.push_back(rotation);
				}

				clip.tracks.push_back(std::move(shoulderTrack));
				clip.tracks.push_back(std::move(elbowTrack));
			};

		addArm("Skeleton_arm_joint_R", "Skeleton_arm_joint_R__2_", "Skeleton_arm_joint_R__3_",
			combine(1.0f, -0.15f, -0.15f), { combine(1.0f, 0.05f, 0.0f) });
		addArm("Skeleton_arm_joint_L__4_", "Skeleton_arm_joint_L__3_", "Skeleton_arm_joint_L__2_",
			combine(0.0f, 0.1f, 1.0f), { combine(0.0f, 1.0f, 0.5f), combine(0.0f, 1.0f, -0.6f), combine(0.0f, 1.0f, 0.5f) });

		return clip;
	}
}

AnimationLayerSampleApplication::AnimationLayerSampleApplication(unsigned int width, unsigned int height, const char* name, const char* commandLine)
	:
	Application(width, height, name)
{
	const std::vector<std::string> words = SplitCommandLine(commandLine);

	for (size_t i = 0; i < words.size(); i++)
	{
		const std::string value = i + 1 < words.size() ? words[i + 1] : std::string();

		if (words[i] == "-view")
		{
			constexpr std::string_view names[] = { "character", "scope", "wall", "mirror" };
			const auto found = std::ranges::find(names, value);

			THROW_INTERNAL_ERROR_IF("\"-view\" needs one of character, scope, wall, mirror", found == std::end(names));

			m_view = static_cast<View>(found - std::begin(names));
		}
		else if (words[i] == "-textures")
			m_areTexturesOn = value != "off";
	}

	m_isScopeRaised = m_view == View::Scope;
}

void AnimationLayerSampleApplication::InitializeScene()
{
	// position and pitch, yaw of each view. The wall view is where the sample starts
	struct Station
	{
		DirectX::XMFLOAT3 position;
		DirectX::XMFLOAT3 rotation;
	};

	const Station stations[] =
	{
		{ { 0.0f, 1.7f, 0.6f }, { 0.22f, 0.0f, 0.0f } },
		{ { 0.0f, 1.6f, -3.0f }, { 0.11f, 0.0f, 0.0f } },
		{ { 0.0f, 1.6f, -4.05f }, { 0.0f, 0.0f, 0.0f } },
		{ { 1.0f, 1.6f, 6.9f }, { 0.09f, 2.0f, 0.0f } }
	};

	const Station& station = stations[static_cast<size_t>(m_view)];

	m_camera = EntityFactory::CreateCamera(graphics, scene, station.position, station.rotation);

	CreateSurroundings();
	CreateScreens();
	CreateCharacter();
	CreateWeapon();
}

void AnimationLayerSampleApplication::CreateSurroundings()
{
	const auto add = [this](const char* name, DirectX::XMFLOAT3 color, float roughness, float metalness = 0.0f)
		{
			scene.AddMaterial(name, Material::CreateColored(graphics, color, roughness, metalness));
		};

	add("layerGround", { 0.36f, 0.4f, 0.34f }, 0.9f);
	add("layerWall", { 0.62f, 0.5f, 0.38f }, 0.85f);
	add("layerFrame", { 0.08f, 0.08f, 0.09f }, 0.5f);
	add("layerTarget", { 0.9f, 0.05f, 0.03f }, 0.4f);
	add("layerBlue", { 0.1f, 0.25f, 0.8f }, 0.5f);
	add("layerYellow", { 0.85f, 0.65f, 0.05f }, 0.5f);
	add("layerWhite", { 0.8f, 0.8f, 0.8f }, 0.7f);

	EntityFactory::CreateDirectionalLight(scene, { 0.85f, 0.45f, 0.0f }, { 2.6f, 2.45f, 2.2f });

	SceneEnvironment& environment = scene.GetEnvironment();
	environment.sky.mode = SkyMode::Gradient;
	environment.ambientSky = { 0.3f, 0.36f, 0.46f };
	environment.ambientGround = { 0.14f, 0.13f, 0.11f };

	EntityFactory::CreateCube(graphics, scene, "layerGround", { 60.0f, 1.0f, 60.0f }, { 0.0f, -0.5f, 10.0f }, EntityFactory::noRotation, "Ground");

	// right in front of the start position, closer than the weapon is long
	EntityFactory::CreateCube(graphics, scene, "layerWall", { 1.8f, 2.4f, 0.1f }, { 0.0f, 1.2f, -3.55f }, EntityFactory::noRotation, "Wall");

	// things far away for the scope
	const char* const colors[] = { "layerBlue", "layerYellow", "layerWhite" };

	for (int i = 0; i < 9; i++)
	{
		const float x = -8.0f + 2.0f * float(i);
		const float z = 14.0f + 3.0f * float(i % 3);

		EntityFactory::CreateCube(graphics, scene, colors[i % 3], { 0.4f, 1.0f + 0.5f * float(i % 4), 0.4f }, { x, 0.5f + 0.25f * float(i % 4), z }, EntityFactory::noRotation, "Pillar");
		EntityFactory::CreateSphere(graphics, scene, "layerTarget", 0.45f, { x, 1.25f + 0.5f * float(i % 4), z }, EntityFactory::noRotation, "Ball");
	}

	m_target = EntityFactory::CreateSphere(graphics, scene, "layerTarget", 0.18f, { 0.0f, 1.4f, 4.0f }, EntityFactory::noRotation, "Aim target");
}

Entity AnimationLayerSampleApplication::AddTextureCamera(const char* name, float fovAngleY, float farZ)
{
	const Entity entity = scene.CreateEntity(name);

	CameraSettings& settings = scene.GetRegistry().Add<CameraComponent>(entity).settings;
	settings.fovAngleY = fovAngleY;
	settings.farZ = farZ;

	CameraRenderTargetComponent& target = scene.GetRegistry().Add<CameraRenderTargetComponent>(entity);
	target.texture = RenderTexture::Create(graphics, textureSize, textureSize);
	target.enabled = m_areTexturesOn;

	return entity;
}

void AnimationLayerSampleApplication::CreateScreens()
{
	Registry& registry = scene.GetRegistry();

	const DirectX::XMFLOAT2 size = { screenSize, screenSize };

	const DirectX::XMFLOAT4 facesRight = StandQuad(-DirectX::XM_PIDIV2);
	const DirectX::XMFLOAT4 facesLeft = StandQuad(DirectX::XM_PIDIV2);

	// the monitor shows the character from above, every few frames
	{
		m_monitorCamera = AddTextureCamera("Monitor camera", DirectX::XMConvertToRadians(42.0f), 100.0f);

		TransformComponent& transform = registry.Get<TransformComponent>(m_monitorCamera);
		transform.SetPosition({ 2.5f, 3.0f, 0.5f });
		transform.SetEulerRotation({ 0.47f, -0.62f, 0.0f });

		CameraRenderTargetComponent& target = registry.Get<CameraRenderTargetComponent>(m_monitorCamera);
		target.updateInterval = static_cast<unsigned int>(m_monitorInterval);

		scene.AddMaterial("layerMonitor", Material::CreateFromRenderTexture(graphics, target.texture, 0.5f, 0.0f, true));

		EntityFactory::CreateQuad(graphics, scene, "layerMonitor", size, monitorPosition, facesRight, "Monitor");
		EntityFactory::CreateCube(graphics, scene, "layerFrame", { 0.08f, screenSize + 0.16f, screenSize + 0.16f },
			{ monitorPosition.x - 0.05f, monitorPosition.y, monitorPosition.z }, EntityFactory::noRotation, "Monitor frame");
	}

	// the mirror camera follows the viewer
	{
		m_mirrorCamera = AddTextureCamera("Mirror camera", DirectX::XM_PIDIV4, 100.0f);

		const CameraRenderTargetComponent& target = registry.Get<CameraRenderTargetComponent>(m_mirrorCamera);

		scene.AddMaterial("layerMirror", Material::CreateFromRenderTexture(graphics, target.texture, 0.5f, 0.0f, true, true));

		EntityFactory::CreateQuad(graphics, scene, "layerMirror", size, mirrorPosition, facesLeft, "Mirror");
		EntityFactory::CreateCube(graphics, scene, "layerFrame", { 0.08f, screenSize + 0.16f, screenSize + 0.16f },
			{ mirrorPosition.x + 0.05f, mirrorPosition.y, mirrorPosition.z }, EntityFactory::noRotation, "Mirror frame");
	}
}

void AnimationLayerSampleApplication::CreateCharacter()
{
	m_character = scene.AddModelFromFile(graphics, characterModel);

	AnimatorComponent& animator = scene.GetRegistry().Get<AnimatorComponent>(m_character);

	// a copy of the animations of the file, with the clip of the arms added
	const std::shared_ptr<AnimationSet> animations = std::make_shared<AnimationSet>(*animator.GetAnimations());
	const Skeleton& skeleton = animations->skeleton;

	AnimationPose pose;
	pose.SetBindPose(skeleton);

	std::vector<DirectX::XMMATRIX> bind;
	pose.CalculateModelMatrices(skeleton, bind);

	const auto find = [&](const char* joint)
		{
			const std::uint32_t index = skeleton.FindJoint(joint);
			THROW_INTERNAL_ERROR_IF("Character lacks a joint", index == Joint::none);

			return index;
		};

	// horizontal, from the ankle to the toes, and from the right shoulder to the left one
	const auto between = [&](const char* from, const char* to)
		{
			const DirectX::XMVECTOR direction = DirectX::XMVectorSubtract(bind[find(to)].r[3], bind[find(from)].r[3]);

			return DirectX::XMVector3Normalize(DirectX::XMVectorSetY(direction, 0.0f));
		};

	const DirectX::XMVECTOR front = between("leg_joint_L_3", "leg_joint_L_5");
	const DirectX::XMVECTOR left = between("Skeleton_arm_joint_R", "Skeleton_arm_joint_L__4_");

	m_frontYaw = std::atan2(DirectX::XMVectorGetX(front), DirectX::XMVectorGetZ(front));

	m_chestJoint = find("torso_joint_3");
	m_headJoint = find("Skeleton_neck_joint_2");
	m_chestAxis = ToFloat3(DirectX::XMVector3InverseRotate(front, GetRotation(bind[m_chestJoint])));
	m_headAxis = ToFloat3(DirectX::XMVector3InverseRotate(front, GetRotation(bind[m_headJoint])));

	const std::uint32_t armClip = static_cast<std::uint32_t>(animations->clips.size());
	animations->clips.push_back(BuildArmClip(skeleton, bind, front, left));

	BoneMask arms(skeleton);
	arms.Include(skeleton, "Skeleton_arm_joint_R");
	arms.Include(skeleton, "Skeleton_arm_joint_L__4_");

	animator = AnimatorComponent(animations);
	animator.Play(0u);

	m_armLayer = animator.AddLayer("Arms", std::move(arms));
	animator.PlayOnLayer(m_armLayer, armClip);
}

Entity AnimationLayerSampleApplication::AddPart(const char* name, const char* material, DirectX::XMFLOAT3 size, DirectX::XMFLOAT3 position, float pitch)
{
	DirectX::XMFLOAT4 rotation;
	DirectX::XMStoreFloat4(&rotation, DirectX::XMQuaternionRotationRollPitchYaw(pitch, 0.0f, 0.0f));

	const Entity part = EntityFactory::CreateCube(graphics, scene, material, size, position, rotation, name);
	scene.SetParent(part, m_weapon);

	return part;
}

void AnimationLayerSampleApplication::CreateWeapon()
{
	Registry& registry = scene.GetRegistry();

	scene.AddMaterial("layerMetal", Material::CreateColored(graphics, { 0.3f, 0.32f, 0.36f }, 0.4f, 0.4f));
	scene.AddMaterial("layerWood", Material::CreateColored(graphics, { 0.32f, 0.16f, 0.06f }, 0.6f, 0.0f));

	// all children of the weapon are view models with it
	m_weapon = scene.CreateEntity("Weapon");
	registry.Add<ViewModelComponent>(m_weapon);
	scene.SetParent(m_weapon, m_camera);
	registry.Get<TransformComponent>(m_weapon).SetPosition(m_isScopeRaised ? weaponRaised : weaponAtHip);

	AddPart("Receiver", "layerMetal", { 0.055f, 0.07f, 0.3f }, { 0.0f, 0.0f, 0.0f });
	AddPart("Barrel", "layerMetal", { 0.024f, 0.024f, 0.34f }, { 0.0f, 0.012f, 0.32f });
	AddPart("Muzzle", "layerYellow", { 0.036f, 0.036f, 0.04f }, { 0.0f, 0.012f, 0.5f });
	AddPart("Grip", "layerWood", { 0.04f, 0.11f, 0.05f }, { 0.0f, -0.08f, -0.08f }, 0.3f);
	AddPart("Magazine", "layerMetal", { 0.038f, 0.1f, 0.06f }, { 0.0f, -0.08f, 0.05f }, -0.2f);
	AddPart("Stock", "layerWood", { 0.048f, 0.08f, 0.12f }, { 0.0f, -0.02f, -0.2f });

	// the scope: a square tube with the lens at its near end
	constexpr float lensY = 0.09f;

	AddPart("Scope mount", "layerMetal", { 0.02f, 0.02f, 0.08f }, { 0.0f, 0.043f, 0.0f });
	AddPart("Scope top", "layerFrame", { 0.092f, 0.008f, 0.11f }, { 0.0f, lensY + 0.042f, 0.0f });
	AddPart("Scope bottom", "layerFrame", { 0.092f, 0.008f, 0.11f }, { 0.0f, lensY - 0.042f, 0.0f });
	AddPart("Scope left", "layerFrame", { 0.008f, 0.076f, 0.11f }, { -0.042f, lensY, 0.0f });
	AddPart("Scope right", "layerFrame", { 0.008f, 0.076f, 0.11f }, { 0.042f, lensY, 0.0f });

	// its camera sees the world without the weapon. At the near end of the tube, further forward it would be inside of the
	// wall at the start position
	m_scopeCamera = AddTextureCamera("Scope camera", DirectX::XMConvertToRadians(20.0f), 200.0f);
	registry.Get<CameraComponent>(m_scopeCamera).settings.nearZ = 0.02f;
	registry.Get<TransformComponent>(m_scopeCamera).SetPosition({ 0.0f, lensY, -0.05f });
	scene.SetParent(m_scopeCamera, m_weapon);

	scene.AddMaterial("layerLens", Material::CreateFromRenderTexture(graphics, registry.Get<CameraRenderTargetComponent>(m_scopeCamera).texture, 0.5f, 0.0f, true));

	const Entity lens = EntityFactory::CreateQuad(graphics, scene, "layerLens", { 0.076f, 0.076f }, { 0.0f, lensY, -0.045f }, StandQuad(0.0f), "Lens");
	scene.SetParent(lens, m_weapon);

	AddPart("Reticle vertical", "layerFrame", { 0.0008f, 0.076f, 0.0008f }, { 0.0f, lensY, -0.047f });
	AddPart("Reticle horizontal", "layerFrame", { 0.076f, 0.0008f, 0.0008f }, { 0.0f, lensY, -0.047f });

	// a small walking figure on the side of the weapon, a skinned view model
	const Entity mascot = scene.AddModelFromFile(graphics, characterModel, 0.055f);
	scene.SetParent(mascot, m_weapon);
	registry.Get<TransformComponent>(mascot).SetPosition({ -0.055f, -0.02f, 0.11f });
	registry.Get<AnimatorComponent>(mascot).Play(0u);

	AddPart("Mascot stand", "layerMetal", { 0.04f, 0.006f, 0.05f }, { -0.047f, -0.023f, 0.11f });
}

void AnimationLayerSampleApplication::OnUpdate(float deltaTime)
{
	if (window.input.GetKeyDown(KEY_R))
		m_isScopeRaised = !m_isScopeRaised;

	UpdateGamepad(deltaTime);
	DrawPanel();
	UpdateCharacter(deltaTime);

	// the weapon is raised and lowered smoothly
	{
		TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(m_weapon);

		const DirectX::XMFLOAT3 position = transform.GetPosition();
		const DirectX::XMFLOAT3& wanted = m_isScopeRaised ? weaponRaised : weaponAtHip;

		const DirectX::XMVECTOR moved = DirectX::XMVectorLerp(DirectX::XMLoadFloat3(&position), DirectX::XMLoadFloat3(&wanted), 1.0f - std::exp(-12.0f * deltaTime));
		const DirectX::XMFLOAT3 result = ToFloat3(moved);

		if (std::abs(result.x - position.x) + std::abs(result.y - position.y) + std::abs(result.z - position.z) > 0.00001f)
			transform.SetPosition(result);
	}
}

void AnimationLayerSampleApplication::OnLateUpdate(float deltaTime)
{
	UpdateMirrorCamera();
}

void AnimationLayerSampleApplication::UpdateCharacter(float deltaTime)
{
	m_time += deltaTime;

	if (m_isWalking)
		m_walkAngle = std::fmod(m_walkAngle + walkSpeed / walkRadius * deltaTime, DirectX::XM_2PI);

	const DirectX::XMFLOAT3 position = { walkCenter.x + walkRadius * std::cos(m_walkAngle), 0.0f, walkCenter.z + walkRadius * std::sin(m_walkAngle) };
	const float heading = std::atan2(-std::sin(m_walkAngle), std::cos(m_walkAngle));
	const float yaw = heading - m_frontYaw;

	Registry& registry = scene.GetRegistry();

	TransformComponent& transform = registry.Get<TransformComponent>(m_character);
	transform.SetPosition(position);
	transform.SetEulerRotation({ 0.0f, yaw, 0.0f });

	// the target sweeps from side to side and up and down ahead of the character
	const float side = heading + 0.9f * std::sin(m_time * 0.9f);
	const DirectX::XMFLOAT3 target = { position.x + 1.6f * std::sin(side), 1.3f + 0.7f * std::sin(m_time * 1.7f), position.z + 1.6f * std::cos(side) };

	registry.Get<TransformComponent>(m_target).SetPosition(target);

	AnimatorComponent& animator = registry.Get<AnimatorComponent>(m_character);

	animator.SetPaused(!m_isWalking);
	animator.SetLayerWeight(m_armLayer, m_armWeight);

	// overrides are given in the space of the entity
	const DirectX::XMMATRIX world = DirectX::XMMatrixRotationY(yaw) * DirectX::XMMatrixTranslation(position.x, position.y, position.z);
	const DirectX::XMFLOAT3 localTarget = ToFloat3(DirectX::XMVector3Transform(DirectX::XMLoadFloat3(&target), DirectX::XMMatrixInverse(nullptr, world)));

	// parents first, so the chest takes a part of the turn and the head the rest
	if (m_isChestAiming)
		animator.AimJointAt(m_chestJoint, m_chestAxis, localTarget, 0.8f, 0.7f);
	else
		animator.ClearJointOverride(m_chestJoint);

	if (m_isHeadAiming)
		animator.AimJointAt(m_headJoint, m_headAxis, localTarget, 1.0f);
	else
		animator.ClearJointOverride(m_headJoint);
}

void AnimationLayerSampleApplication::UpdateGamepad(float deltaTime)
{
	Input& input = window.input;

	if (m_recoilTime > 0.0f)
	{
		m_recoilTime = std::max(m_recoilTime - deltaTime, 0.0f);

		if (m_recoilTime <= 0.0f)
			input.SetGamepadVibration(0.0f, 0.0f);
	}

	if (!input.IsGamepadConnected())
		return;

	if (input.GetGamepadButtonDown(GamepadButton::A))
		m_isWalking = !m_isWalking;

	// L2 raises the scope with light continuous resistance; R2 fires once past the half-pull break point
	const float leftPressure = input.GetGamepadTriggerPressure(GamepadTrigger::Left);
	m_isScopeRaised = leftPressure > 0.25f || input.GetKey(KEY_R) ? true : m_isScopeRaised;

	if (leftPressure <= 0.25f && !input.GetKey(KEY_R) && input.GetGamepadAxis(GamepadAxis::LeftTrigger) == 0.0f && input.GetPreviousGamepadAxis(GamepadAxis::LeftTrigger) > 0.0f)
		m_isScopeRaised = false;

	input.SetGamepadTriggerEffect(GamepadTrigger::Left, GamepadTriggerEffect::Feedback(0.15f, 0.6f));

	const GamepadTriggerFeedback rightFeedback = input.GetGamepadTriggerFeedback(GamepadTrigger::Right, 0);
	const bool pastBreakPoint = input.GamepadSupportsAdaptiveTriggers()
		? rightFeedback.state == GamepadTriggerFeedbackState::Completed
		: rightFeedback.pressure > 0.65f;

	if (!m_hasFiredShot)
	{
		input.SetGamepadTriggerEffect(GamepadTrigger::Right, GamepadTriggerEffect::Weapon(0.45f, 0.55f, 1.0f));

		if (pastBreakPoint)
		{
			m_hasFiredShot = true;
			m_shotsFired++;
			m_recoilTime = 0.12f;
			input.SetGamepadVibration(0.8f, 0.4f);
			// release resistance right after firing so the trigger stops holding
			input.SetGamepadTriggerEffect(GamepadTrigger::Right, GamepadTriggerEffect::Off());
		}
	}
	else if (rightFeedback.pressure < 0.2f)
	{
		m_hasFiredShot = false;
	}
}

// the camera is at the mirrored eye and looks at the middle of the mirror. Without an off-center projection this is only
// close to a real reflection, when the mirror is seen from the side
void AnimationLayerSampleApplication::UpdateMirrorCamera()
{
	Registry& registry = scene.GetRegistry();

	const Entity viewer = scene.GetActiveCamera();

	if (!scene.IsAlive(m_mirrorCamera) || viewer == m_mirrorCamera)
		return;

	DirectX::XMFLOAT3 eye = registry.Get<TransformComponent>(viewer).GetPosition();

	const float distanceToPlane = mirrorPosition.x - eye.x;

	// the back side shows nothing
	if (distanceToPlane < 0.1f)
		return;

	eye.x = mirrorPosition.x + distanceToPlane;

	const DirectX::XMVECTOR direction = DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&mirrorPosition), DirectX::XMLoadFloat3(&eye));
	const float distance = DirectX::XMVectorGetX(DirectX::XMVector3Length(direction));
	const DirectX::XMFLOAT3 forward = ToFloat3(DirectX::XMVectorScale(direction, 1.0f / distance));

	TransformComponent& transform = registry.Get<TransformComponent>(m_mirrorCamera);
	transform.SetPosition(eye);
	transform.SetEulerRotation({ std::asin(-forward.y), std::atan2(forward.x, forward.z), 0.0f });

	CameraSettings& settings = registry.Get<CameraComponent>(m_mirrorCamera).settings;
	settings.fovAngleY = 2.0f * std::atan(0.5f * screenSize / distance);

	// behind the mirror and its frame, which would be in the way
	const float cosine = distanceToPlane / distance;
	settings.nearZ = distance + 0.15f + 0.5f * screenSize * std::sqrt(std::max(1.0f - cosine * cosine, 0.0f));
}

void AnimationLayerSampleApplication::DrawPanel()
{
	if (!graphics.GetRenderer().GetImguiLayer().IsVisible())
		return;

	ImGui::SetNextWindowPos(ImVec2(float(graphics.GetWidth()) - 370.0f, 10.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(360.0f, 300.0f), ImGuiCond_FirstUseEver);

	if (ImGui::Begin("Animation layers"))
	{
		ImGui::Text("R - raise the scope   Esc - mouse look");
		ImGui::Text("W S A E Space Ctrl Shift - move the camera");
		ImGui::Separator();

		ImGui::Checkbox("Walk (base layer)", &m_isWalking);
		ImGui::SliderFloat("Arm layer", &m_armWeight, 0.0f, 1.0f, "%.2f");
		ImGui::Checkbox("Chest aims", &m_isChestAiming);
		ImGui::Checkbox("Head aims", &m_isHeadAiming);
		ImGui::Separator();

		ImGui::Checkbox("Raise the scope", &m_isScopeRaised);

		if (ImGui::Checkbox("Render textures", &m_areTexturesOn))
			for (const Entity camera : { m_scopeCamera, m_monitorCamera, m_mirrorCamera })
				if (scene.IsAlive(camera))
					scene.GetRegistry().Get<CameraRenderTargetComponent>(camera).enabled = m_areTexturesOn;

		if (ImGui::SliderInt("Monitor every n-th frame", &m_monitorInterval, 1, 60) && scene.IsAlive(m_monitorCamera))
			scene.GetRegistry().Get<CameraRenderTargetComponent>(m_monitorCamera).updateInterval = static_cast<unsigned int>(std::max(m_monitorInterval, 1));

		ImGui::Separator();

		const Input& input = window.input;

		if (input.IsGamepadConnected())
		{
			const GamepadType type = input.GetGamepadType(0);
			const char* typeName = type == GamepadType::DualSenseEdge ? "DualSense Edge"
				: (type == GamepadType::DualSense ? "DualSense" : "XInput");

			ImGui::Text("Gamepad: %s (adaptive: %s)", typeName, input.GamepadSupportsAdaptiveTriggers() ? "yes" : "no");
			ImGui::Text("L2: %.2f | R2: %.2f | Shots: %u",
				input.GetGamepadTriggerPressure(GamepadTrigger::Left),
				input.GetGamepadTriggerPressure(GamepadTrigger::Right),
				m_shotsFired);

			if (ImGui::Button("Reset trigger effects"))
				window.input.ResetGamepadTriggerEffects();
		}
		else
		{
			ImGui::TextUnformatted("Gamepad: none");
		}
	}

	ImGui::End();
}

std::string AnimationLayerSampleApplication::GetReportDetails()
{
	return m_areTexturesOn ? "render textures on" : "render textures off";
}
