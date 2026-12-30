#include "NetworkSampleSession.h"

#include "Ecs/Registry.h"
#include "Error/ErrorHandler.h"
#include "Physics/PhysicsBody.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Scene.h"
#include "Scene/Systems/PhysicsSystem.h"

namespace
{
	constexpr unsigned int worldLayer = 0;
	constexpr unsigned int playerLayer = 1;
	constexpr unsigned int propLayer = 2;
	constexpr unsigned int projectileLayer = 3;

	constexpr float playerRadius = 0.4f;
	constexpr float playerHeight = 1.8f;
	constexpr float playerSpeed = 5.0f;
	constexpr float jumpSpeed = 5.5f;
	constexpr float shotCooldown = 0.4f;
	constexpr float projectileRadius = 0.15f;
	constexpr float projectileSpeed = 22.0f;
	constexpr float projectileLifetime = 6.0f;
	constexpr float pushImpulse = 6.0f;
	constexpr float fallLimit = -20.0f;
	constexpr std::size_t maxLamps = 8; // the engine has room for 10 point lights

	constexpr unsigned int GetLayerBit(unsigned int layer)
	{
		return 1u << layer;
	}

	const char* GetPrefabName(NetworkSampleObjectKind kind)
	{
		switch (kind)
		{
			case NetworkSampleObjectKind::Lift: return "Lift";
			case NetworkSampleObjectKind::Player: return "Player";
			case NetworkSampleObjectKind::Prop: return "Prop";
			case NetworkSampleObjectKind::Lamp: return "Lamp";
			case NetworkSampleObjectKind::Speaker: return "Speaker";
			case NetworkSampleObjectKind::Projectile: return "Projectile";
			case NetworkSampleObjectKind::Ground:
			case NetworkSampleObjectKind::Wall:
			case NetworkSampleObjectKind::Ramp:
			case NetworkSampleObjectKind::Count:
			default: return "";
		}
	}

	bool IsSpawnedByRequest(NetworkSampleObjectKind kind)
	{
		return kind == NetworkSampleObjectKind::Prop || kind == NetworkSampleObjectKind::Lamp || kind == NetworkSampleObjectKind::Speaker;
	}

	bool IsInside(float value, float minimum, float maximum)
	{
		return value >= minimum && value <= maximum;
	}

	bool IsValidPropShape(const NetworkSampleSpawnData& data)
	{
		const DirectX::XMFLOAT3& size = data.size;

		switch (static_cast<PrimitiveType>(data.shape))
		{
			case PrimitiveType::Box:
			case PrimitiveType::Pyramid:
				return IsInside(size.x, 0.1f, 2.0f) && IsInside(size.y, 0.1f, 2.0f) && IsInside(size.z, 0.1f, 2.0f);

			case PrimitiveType::Sphere:
				return IsInside(size.x, 0.1f, 2.0f);

			case PrimitiveType::Capsule:
				return IsInside(size.x, 0.1f, 1.0f) && IsInside(size.y, 2.0f * size.x + 0.01f, 4.0f);

			case PrimitiveType::Plane:
			default:
				return false;
		}
	}

	bool IsValidSpawnData(const NetworkSampleSpawnData& data)
	{
		if (data.kind >= NetworkSampleObjectKind::Count || data.sound >= NetworkSampleSound::Count || !IsValidSampleColor(data.color))
			return false;

		if (data.kind != NetworkSampleObjectKind::Lift && !data.creator)
			return false;

		if (data.kind == NetworkSampleObjectKind::Player)
			return IsValidSampleText(data.name, maxSampleNameLength);

		if (!data.name.empty())
			return false;

		return data.kind != NetworkSampleObjectKind::Prop || IsValidPropShape(data);
	}

	PrimitiveDescription GetShape(const NetworkSampleSpawnData& data)
	{
		PrimitiveDescription shape;

		switch (data.kind)
		{
			case NetworkSampleObjectKind::Player:
				shape.type = PrimitiveType::Capsule;
				shape.radius = playerRadius;
				shape.height = playerHeight;
				break;

			case NetworkSampleObjectKind::Lamp:
				shape.type = PrimitiveType::Sphere;
				shape.radius = 0.15f;
				break;

			case NetworkSampleObjectKind::Speaker:
				shape.halfExtents = { 0.25f, 0.35f, 0.25f };
				break;

			case NetworkSampleObjectKind::Projectile:
				shape.type = PrimitiveType::Sphere;
				shape.radius = projectileRadius;
				break;

			case NetworkSampleObjectKind::Lift:
				shape.halfExtents = { 1.5f, 0.2f, 1.5f };
				break;

			case NetworkSampleObjectKind::Ground:
			case NetworkSampleObjectKind::Wall:
			case NetworkSampleObjectKind::Ramp:
			case NetworkSampleObjectKind::Prop:
			case NetworkSampleObjectKind::Count:
			default:
				shape.type = static_cast<PrimitiveType>(data.shape);
				shape.halfExtents = data.size;
				shape.radius = data.size.x;
				shape.height = data.size.y;
				break;
		}

		return shape;
	}

	std::shared_ptr<const PhysicsShape> MakePhysicsShape(const PrimitiveDescription& description)
	{
		switch (description.type)
		{
			case PrimitiveType::Sphere: return std::make_shared<PhysicsSphereShape>(description.radius);
			case PrimitiveType::Capsule: return std::make_shared<PhysicsCapsuleShape>(description.radius, description.height);
			case PrimitiveType::Pyramid: return std::make_shared<PhysicsPyramidShape>(description.halfExtents);
			case PrimitiveType::Box:
			case PrimitiveType::Plane:
			default: return std::make_shared<PhysicsBoxShape>(description.halfExtents);
		}
	}

	DirectX::XMFLOAT4 GetRotation(float yaw, float roll = 0.0f)
	{
		DirectX::XMFLOAT4 rotation;
		DirectX::XMStoreFloat4(&rotation, DirectX::XMQuaternionRotationRollPitchYaw(0.0f, yaw, roll));

		return rotation;
	}

	// false for directions which can't be used, otherwise it gets the length 1
	bool Normalize(DirectX::XMFLOAT3& direction)
	{
		const float length = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);

		if (!(length > 0.001f && length < 1000.0f))
			return false;

		direction = { direction.x / length, direction.y / length, direction.z / length };
		return true;
	}
}

void NetworkSampleSession::BuildWorld()
{
	m_physics.SetLayerCollision(projectileLayer, playerLayer, false);
	m_physics.SetLayerCollision(projectileLayer, propLayer, false);
	m_physics.SetLayerCollision(projectileLayer, projectileLayer, false);

	const DirectX::XMFLOAT3 wallColor = { 0.55f, 0.3f, 0.25f };

	CreateStaticBox(NetworkSampleObjectKind::Ground, { 0.0f, -0.5f, 0.0f }, { 25.0f, 0.5f, 25.0f }, { 0.35f, 0.4f, 0.35f });

	// a wall with a doorway, and one at the side
	CreateStaticBox(NetworkSampleObjectKind::Wall, { -4.6f, 1.5f, 8.0f }, { 3.4f, 1.5f, 0.2f }, wallColor);
	CreateStaticBox(NetworkSampleObjectKind::Wall, { 4.6f, 1.5f, 8.0f }, { 3.4f, 1.5f, 0.2f }, wallColor);
	CreateStaticBox(NetworkSampleObjectKind::Wall, { 0.0f, 2.7f, 8.0f }, { 1.2f, 0.3f, 0.2f }, wallColor);
	CreateStaticBox(NetworkSampleObjectKind::Wall, { -10.0f, 1.5f, 0.0f }, { 0.2f, 1.5f, 6.0f }, wallColor);

	CreateStaticBox(NetworkSampleObjectKind::Ramp, { 7.0f, 0.7f, -5.0f }, { 3.0f, 0.15f, 1.5f }, { 0.3f, 0.35f, 0.6f }, 0.25f);
}

Entity NetworkSampleSession::CreateStaticBox(NetworkSampleObjectKind kind, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT3& halfExtents,
	const DirectX::XMFLOAT3& color, float roll)
{
	const Entity entity = m_scene.CreateEntity("networkWorld");
	Registry& registry = m_scene.GetRegistry();

	NetworkSampleObject object;
	object.kind = kind;
	object.shape.halfExtents = halfExtents;
	object.color = color;
	object.isStatic = true;

	const DirectX::XMFLOAT4 rotation = GetRotation(0.0f, roll);

	TransformComponent& transform = registry.Get<TransformComponent>(entity);
	transform.SetPosition(position);
	transform.SetQuaternionRotation(DirectX::XMLoadFloat4(&rotation));

	PhysicsBodyDescription body;
	body.shape = MakePhysicsShape(object.shape);
	body.motionType = PhysicsMotionType::Static;
	body.layer = worldLayer;
	m_scene.AddPhysicsBody(entity, m_physics, body);

	registry.Add<NetworkSampleObject>(entity, object);
	m_world.push_back(entity);

	if (m_pVisuals != nullptr)
		m_pVisuals->OnEntityCreated(m_scene, entity, object);

	return entity;
}

Entity NetworkSampleSession::CreateObject(const NetworkSampleSpawnData& data, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation, bool isReplica)
{
	NetworkSampleObject object;
	object.kind = data.kind;
	object.shape = GetShape(data);
	object.color = data.color;
	object.sound = data.sound;
	object.creator = data.creator;
	object.name = data.name;
	object.isReplica = isReplica;
	object.lastPosition = position;

	const Entity entity = m_scene.CreateEntity(data.kind == NetworkSampleObjectKind::Player ? "player " + data.name : GetPrefabName(data.kind));
	Registry& registry = m_scene.GetRegistry();

	TransformComponent& transform = registry.Get<TransformComponent>(entity);
	transform.SetPosition(position);
	transform.SetQuaternionRotation(DirectX::XMLoadFloat4(&rotation));

	if (data.kind != NetworkSampleObjectKind::Lamp && data.kind != NetworkSampleObjectKind::Speaker)
	{
		PhysicsBodyDescription body;
		body.shape = MakePhysicsShape(object.shape);
		body.motionType = isReplica || data.kind == NetworkSampleObjectKind::Lift ? PhysicsMotionType::Kinematic : PhysicsMotionType::Dynamic;
		body.layer = propLayer;

		if (data.kind == NetworkSampleObjectKind::Player)
		{
			body.layer = playerLayer;
			body.mass = 80.0f;
			body.friction = 0.0f; // the velocity is set every step, friction would only stick it to walls
		}
		else if (data.kind == NetworkSampleObjectKind::Projectile)
		{
			body.layer = projectileLayer;
			body.mass = 0.2f;
			body.restitution = 0.5f;
		}
		else if (data.kind == NetworkSampleObjectKind::Lift)
			body.layer = worldLayer;

		m_scene.AddPhysicsBody(entity, m_physics, body);
	}

	registry.Add<NetworkSampleObject>(entity, object);

	if (m_pVisuals != nullptr)
		m_pVisuals->OnEntityCreated(m_scene, entity, object);

	return entity;
}

void NetworkSampleSession::RegisterPrefabs()
{
	for (const NetworkSampleObjectKind kind : { NetworkSampleObjectKind::Lift, NetworkSampleObjectKind::Player, NetworkSampleObjectKind::Prop,
		NetworkSampleObjectKind::Lamp, NetworkSampleObjectKind::Speaker, NetworkSampleObjectKind::Projectile })
	{
		m_replicator->RegisterPrefab(GetPrefabName(kind), [this, kind](Scene&, const NetworkSpawn& spawn) -> Entity
			{
				PacketReader reader(spawn.data);
				NetworkSampleSpawnData data;
				data.Read(reader);

				// peers only own what they created themselves
				const bool isForeign = m_pPeer != nullptr && kind != NetworkSampleObjectKind::Lift && data.creator != spawn.owner;

				if (!reader.IsValid() || !reader.IsAtEnd() || data.kind != kind || !IsValidSpawnData(data) || isForeign)
				{
					Log(std::string("refused bad spawn data for the prefab ") + GetPrefabName(kind));
					return {};
				}

				return CreateObject(data, spawn.position, spawn.rotation, true);
			});
	}
}

Entity NetworkSampleSession::SpawnOwned(const NetworkSampleSpawnData& data, const DirectX::XMFLOAT3& position)
{
	const Entity entity = CreateObject(data, position, GetRotation(0.0f), false);

	if (m_replicator)
	{
		PacketWriter writer;
		data.Write(writer);
		m_replicator->Replicate(entity, GetPrefabName(data.kind), writer.GetData());
	}

	return entity;
}

DirectX::XMFLOAT3 NetworkSampleSession::GetSpawnPoint(MachineId machine) const
{
	const float angle = static_cast<float>(machine.value) * 1.3f;

	return { 3.0f * std::sin(angle), 1.2f, 3.0f * std::cos(angle) };
}

void NetworkSampleSession::SpawnLocalPlayer()
{
	NetworkSampleSpawnData data;
	data.kind = NetworkSampleObjectKind::Player;
	data.color = m_options.color;
	data.creator = GetMachineId();
	data.name = m_options.name;

	if (!IsValidSpawnData(data))
	{
		Log("the player name or color can't be used");
		data.name = "player";
		data.color = { 1.0f, 1.0f, 1.0f };
	}

	SpawnOwned(data, GetSpawnPoint(data.creator));
}

std::uint32_t NetworkSampleSession::TrySpawn(const NetworkSampleSpawnData& data, const DirectX::XMFLOAT3& position, MachineId creator,
	Entity& entity, std::string& error)
{
	NetworkSampleSpawnData checked = data;
	checked.creator = creator;
	checked.name.clear();

	if (!IsSpawnedByRequest(checked.kind) || !IsValidSpawnData(checked) || !IsValidSamplePosition(position))
	{
		error = "bad kind, shape, size, color or position";
		return NetworkSampleRejection::BadRequest;
	}

	std::size_t count = 0;

	m_scene.GetRegistry().ForEach<NetworkSampleObject>([&](Entity other, const NetworkSampleObject& object)
		{
			if (object.creator == creator && IsSpawnedByRequest(object.kind) && m_scene.IsAlive(other))
				count++;
		});

	if (count >= m_options.maxObjectsPerPlayer)
	{
		error = "too many objects of one player";
		return NetworkSampleRejection::ObjectLimit;
	}

	if (checked.kind == NetworkSampleObjectKind::Lamp && GetObjects(NetworkSampleObjectKind::Lamp).size() >= maxLamps)
	{
		error = "too many lamps";
		return NetworkSampleRejection::LampLimit;
	}

	entity = SpawnOwned(checked, position);
	return 0;
}

std::uint32_t NetworkSampleSession::TryRemove(Entity entity, MachineId creator, std::string& error)
{
	const NetworkSampleObject* pObject = m_scene.IsAlive(entity) ? m_scene.GetRegistry().TryGet<NetworkSampleObject>(entity) : nullptr;

	if (pObject == nullptr || pObject->isReplica || pObject->creator != creator || !IsSpawnedByRequest(pObject->kind))
	{
		error = "there is no object of yours to remove";
		return NetworkSampleRejection::NotAllowed;
	}

	m_scene.DestroyEntity(entity);
	return 0;
}

void NetworkSampleSession::ApplyImpulse(Entity entity, const DirectX::XMFLOAT3& impulse)
{
	PhysicsComponent* pPhysics = m_scene.GetRegistry().TryGet<PhysicsComponent>(entity);

	if (pPhysics != nullptr && pPhysics->body->GetMotionType() == PhysicsMotionType::Dynamic)
		pPhysics->body->AddImpulse(impulse);
}

PushConfirmationPacket NetworkSampleSession::DoPush(Entity player, const DirectX::XMFLOAT3& direction)
{
	PushConfirmationPacket result;
	DirectX::XMFLOAT3 unit = direction;

	if (!m_scene.IsAlive(player) || !Normalize(unit))
		return result;

	DirectX::XMFLOAT3 origin = m_scene.GetRegistry().Get<TransformComponent>(player).GetPosition();
	origin.y += 0.5f;

	PhysicsQueryFilter filter;
	filter.layerMask = GetLayerBit(worldLayer) | GetLayerBit(playerLayer) | GetLayerBit(propLayer);

	for (const PhysicsRaycastHit& hit : m_physics.RaycastAll(origin, unit, 30.0f, filter))
	{
		const Entity entity = Entity::FromUserData(hit.body->GetUserData());

		// the ray starts inside of the player
		if (entity == player || !m_scene.IsAlive(entity))
			continue;

		result.isHit = true;
		result.distance = hit.distance;
		result.id = GetId(entity);

		const NetworkSampleObject* pObject = m_scene.GetRegistry().TryGet<NetworkSampleObject>(entity);

		if (pObject != nullptr && !pObject->isReplica && pObject->kind == NetworkSampleObjectKind::Prop)
			ApplyImpulse(entity, { unit.x * pushImpulse, unit.y * pushImpulse + 1.0f, unit.z * pushImpulse });

		break;
	}

	return result;
}

Entity NetworkSampleSession::GetLocalPlayer() const
{
	const MachineId own = GetMachineId();
	Entity player;

	if (!own)
		return player;

	m_scene.GetRegistry().ForEach<NetworkSampleObject>([&](Entity entity, const NetworkSampleObject& object)
		{
			if (object.kind == NetworkSampleObjectKind::Player && object.creator == own && m_scene.IsAlive(entity))
				player = entity;
		});

	return player;
}

Entity NetworkSampleSession::FindEntity(NetworkEntityId id) const
{
	return m_replicator ? m_replicator->FindEntity(id) : Entity{};
}

NetworkEntityId NetworkSampleSession::GetId(Entity entity) const
{
	return m_replicator ? m_replicator->GetId(entity) : NetworkEntityId{};
}

std::vector<Entity> NetworkSampleSession::GetObjects(NetworkSampleObjectKind kind) const
{
	std::vector<Entity> objects;

	m_scene.GetRegistry().ForEach<NetworkSampleObject>([&](Entity entity, const NetworkSampleObject& object)
		{
			if (object.kind == kind && m_scene.IsAlive(entity))
				objects.push_back(entity);
		});

	return objects;
}

void NetworkSampleSession::StopReplicating(Entity entity)
{
	if (m_replicator)
		m_replicator->StopReplicating(entity);
}

void NetworkSampleSession::SetInput(const NetworkSampleInput& input)
{
	m_input = input;
}

DirectX::XMFLOAT3 NetworkSampleSession::GetPointInFront(float distance, float height) const
{
	const Entity player = GetLocalPlayer();
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };

	if (!player.IsNull())
		position = m_scene.GetRegistry().Get<TransformComponent>(player).GetPosition();

	return { position.x + distance * std::sin(m_input.yaw), position.y + height, position.z + distance * std::cos(m_input.yaw) };
}

NetworkSampleInput NetworkSampleSession::GetBotInput() const
{
	NetworkSampleInput input;
	input.yaw = static_cast<float>(std::fmod(m_time * 0.7, 2.0 * _pi));
	input.moveX = 0.6f * std::sin(input.yaw);
	input.moveZ = 0.6f * std::cos(input.yaw);

	if (std::fmod(m_time, 3.0) < 0.1)
		input.buttons |= NetworkSampleButtons::Jump;

	if (std::fmod(m_time, 1.5) < 0.1)
		input.buttons |= NetworkSampleButtons::Shoot;

	return input;
}

void NetworkSampleSession::FixedUpdate(float fixedDeltaTime)
{
	// clients don't own anything
	if (!m_isRunning || m_pClient != nullptr || m_isStopPending || m_pendingStart)
		return;

	m_isUpdating = true;

	try
	{
		const MachineId own = GetMachineId();
		std::vector<std::pair<Entity, NetworkSampleInput>> players;

		for (const Entity entity : GetObjects(NetworkSampleObjectKind::Player))
		{
			NetworkSampleObject& object = m_scene.GetRegistry().Get<NetworkSampleObject>(entity);

			if (object.isReplica)
				continue;

			NetworkSampleInput input;

			if (object.creator == own)
				input = m_options.isBot ? GetBotInput() : m_input;
			else
			{
				for (const auto& [connection, remote] : m_remotes)
					if (remote.machine == object.creator)
						input = remote.input;
			}

			object.cooldown = (std::max)(object.cooldown - fixedDeltaTime, 0.0f);
			players.emplace_back(entity, input);
		}

		for (const auto& [entity, input] : players)
		{
			MovePlayer(entity, input);

			if ((input.buttons & NetworkSampleButtons::Shoot) != 0)
				Shoot(entity, input.yaw);
		}

		UpdateProjectiles(fixedDeltaTime);
		UpdateLift(fixedDeltaTime);
		RemoveFallen();
	}
	catch (ErrorHandler::Exception& exception)
	{
		ReportError(exception.what());
		m_isStopPending = true;
	}
	catch (std::exception& exception)
	{
		ReportError(exception.what());
		m_isStopPending = true;
	}

	// pending start or stop wait for Update, this runs inside of the physics update
	m_isUpdating = false;
}

void NetworkSampleSession::MovePlayer(Entity entity, const NetworkSampleInput& input)
{
	PhysicsBody& body = *m_scene.GetRegistry().Get<PhysicsComponent>(entity).body;
	const PhysicsPose pose = body.GetPose();

	float moveX = input.moveX;
	float moveZ = input.moveZ;
	const float length = std::sqrt(moveX * moveX + moveZ * moveZ);

	if (length > 1.0f)
	{
		moveX /= length;
		moveZ /= length;
	}

	DirectX::XMFLOAT3 velocity = body.GetLinearVelocity();
	velocity.x = moveX * playerSpeed;
	velocity.z = moveZ * playerSpeed;

	if ((input.buttons & NetworkSampleButtons::Jump) != 0 && velocity.y < 1.0f)
	{
		PhysicsQueryFilter filter;
		filter.layerMask = GetLayerBit(worldLayer) | GetLayerBit(propLayer);

		if (m_physics.Raycast(pose.position, { 0.0f, -1.0f, 0.0f }, playerHeight * 0.5f + 0.15f, filter))
			velocity.y = jumpSpeed;
	}

	body.SetLinearVelocity(velocity);

	// rotation can't be locked, so the capsule is stood up again every step
	body.SetAngularVelocity({ 0.0f, 0.0f, 0.0f });

	const DirectX::XMFLOAT4 rotation = GetRotation(input.yaw);
	const float alignment = std::abs(DirectX::XMVectorGetX(DirectX::XMQuaternionDot(DirectX::XMLoadFloat4(&rotation), DirectX::XMLoadFloat4(&pose.rotation))));

	if (alignment < 0.99999f)
		body.SetPose(pose.position, rotation);
}

void NetworkSampleSession::Shoot(Entity player, float yaw)
{
	NetworkSampleObject& object = m_scene.GetRegistry().Get<NetworkSampleObject>(player);

	if (object.cooldown > 0.0f)
		return;

	object.cooldown = shotCooldown;

	NetworkSampleSpawnData data;
	data.kind = NetworkSampleObjectKind::Projectile;
	data.color = object.color;
	data.creator = object.creator;

	DirectX::XMFLOAT3 direction = { std::sin(yaw), 0.05f, std::cos(yaw) };
	Normalize(direction);

	const DirectX::XMFLOAT3 origin = m_scene.GetRegistry().Get<PhysicsComponent>(player).body->GetPose().position;
	const DirectX::XMFLOAT3 position = { origin.x + direction.x * 0.8f, origin.y + 0.3f, origin.z + direction.z * 0.8f };

	const Entity projectile = SpawnOwned(data, position);
	m_scene.GetRegistry().Get<PhysicsComponent>(projectile).body->SetLinearVelocity(
		{ direction.x * projectileSpeed, direction.y * projectileSpeed, direction.z * projectileSpeed });

	m_counters.shots++;

	const EffectPacket effect{ NetworkSampleEffectKind::Shot, NetworkSampleSound::Clap, data.creator, position };
	SendToAll(effect, NetworkDelivery::Unreliable);
	EmitEffect(effect);
}

// the engine reports no contacts, so hits are found by sweeping a sphere along the way of the last step
void NetworkSampleSession::UpdateProjectiles(float fixedDeltaTime)
{
	for (const Entity entity : GetObjects(NetworkSampleObjectKind::Projectile))
	{
		NetworkSampleObject& object = m_scene.GetRegistry().Get<NetworkSampleObject>(entity);

		if (object.isReplica)
			continue;

		object.age += fixedDeltaTime;

		const DirectX::XMFLOAT3 from = object.lastPosition;
		const DirectX::XMFLOAT3 to = m_scene.GetRegistry().Get<PhysicsComponent>(entity).body->GetPose().position;
		object.lastPosition = to;

		const MachineId shooter = object.creator;

		if (object.age > projectileLifetime)
		{
			m_scene.DestroyEntity(entity);
			continue;
		}

		DirectX::XMFLOAT3 direction = { to.x - from.x, to.y - from.y, to.z - from.z };
		const float distance = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);

		if (!Normalize(direction))
			continue;

		PhysicsQueryFilter filter;
		filter.layerMask = GetLayerBit(playerLayer) | GetLayerBit(propLayer);

		const std::optional<PhysicsRaycastHit> hit = m_physics.SphereCast(from, projectileRadius, direction, distance, filter);

		if (!hit)
			continue;

		const Entity target = Entity::FromUserData(hit->body->GetUserData());
		const NetworkSampleObject* pTarget = m_scene.IsAlive(target) ? m_scene.GetRegistry().TryGet<NetworkSampleObject>(target) : nullptr;

		if (pTarget == nullptr || (pTarget->kind == NetworkSampleObjectKind::Player && pTarget->creator == shooter))
			continue;

		const DirectX::XMFLOAT3 impulse = { direction.x * 4.0f, direction.y * 4.0f + 1.0f, direction.z * 4.0f };

		if (pTarget->kind == NetworkSampleObjectKind::Prop)
		{
			if (!pTarget->isReplica)
				ApplyImpulse(target, impulse);
			else if (m_pPeer != nullptr) // only its owner can move it
				m_pPeer->Send(m_pPeer->GetConnection(pTarget->creator), ImpulsePacket{ GetId(target), impulse });
		}

		const EffectPacket effect{ NetworkSampleEffectKind::Hit, NetworkSampleSound::Chime, shooter, hit->point };

		m_counters.hits++;
		AddScore(shooter, 1);
		SendToAll(effect, NetworkDelivery::Unreliable);
		EmitEffect(effect);

		m_scene.DestroyEntity(entity);
	}
}

void NetworkSampleSession::UpdateLift(float fixedDeltaTime)
{
	PhysicsComponent* pPhysics = m_scene.IsAlive(m_lift) ? m_scene.GetRegistry().TryGet<PhysicsComponent>(m_lift) : nullptr;

	if (pPhysics == nullptr)
		return;

	m_liftTime += fixedDeltaTime;

	const PhysicsPose pose = pPhysics->body->GetPose();
	const float height = 1.6f - 1.4f * static_cast<float>(std::cos(m_liftTime * 0.6));

	pPhysics->body->SetKinematicTarget({ pose.position.x, height, pose.position.z }, pose.rotation);
}

void NetworkSampleSession::RemoveFallen()
{
	std::vector<Entity> fallen;

	m_scene.GetRegistry().ForEach<NetworkSampleObject, TransformComponent>([&](Entity entity, const NetworkSampleObject& object, const TransformComponent& transform)
		{
			if (!object.isStatic && !object.isReplica && transform.GetPosition().y < fallLimit && m_scene.IsAlive(entity))
				fallen.push_back(entity);
		});

	for (const Entity entity : fallen)
	{
		const NetworkSampleObject& object = m_scene.GetRegistry().Get<NetworkSampleObject>(entity);

		if (object.kind == NetworkSampleObjectKind::Player)
			PhysicsSystem::Teleport(m_scene.GetRegistry(), entity, GetSpawnPoint(object.creator), GetRotation(0.0f));
		else
			m_scene.DestroyEntity(entity);
	}
}
