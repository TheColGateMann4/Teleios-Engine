#include "PhysicsJoints.h"

#include "Macros/ErrorMacros.h"
#include "Physics/PhysicsBody.h"
#include "Scene/PhysicsBodyEditing.h"
#include "Scene/Scene.h"
#include "Scene/SceneContent.h"
#include "System/Log.h"

#include "Components/PhysicsComponent.h"
#include "Components/PhysicsJointsComponent.h"

#include <cmath>
#include <format>
#include <unordered_set>

void Describe(EnumBuilder<PhysicsJointType>& type)
{
	type.SetName("PhysicsJointType");
	type.Value("Fixed", PhysicsJointType::Fixed);
	type.Value("Hinge", PhysicsJointType::Hinge);
	type.Value("Slider", PhysicsJointType::Slider);
	type.Value("Ball", PhysicsJointType::Ball);
	type.Value("Distance", PhysicsJointType::Distance);
}

void Describe(EnumBuilder<PhysicsJointDriveType>& type)
{
	type.SetName("PhysicsJointDriveType");
	type.Value("None", PhysicsJointDriveType::None);
	type.Value("Motor", PhysicsJointDriveType::Motor);
	type.Value("Spring", PhysicsJointDriveType::Spring);
}

namespace
{
	struct SavedSwingLimits
	{
		DirectX::XMFLOAT2 y = {}; // lower and upper
		DirectX::XMFLOAT2 z = {};
	};

	struct SavedJoint
	{
		std::string name;
		// told apart from bodyB, so that a reference which is lost never becomes a joint to the world
		bool toWorld = false;
		Entity bodyB;

		PhysicsJointType type = PhysicsJointType::Fixed;
		DirectX::XMFLOAT3 positionA = {};
		DirectX::XMFLOAT4 rotationA = { 0.0f, 0.0f, 0.0f, 1.0f };
		DirectX::XMFLOAT3 positionB = {};
		DirectX::XMFLOAT4 rotationB = { 0.0f, 0.0f, 0.0f, 1.0f };
		bool bodiesCollide = false;

		// empty: infinity
		std::optional<float> breakForce;
		std::optional<float> breakTorque;

		std::optional<DirectX::XMFLOAT2> limits;
		std::optional<float> swingLimit;
		std::optional<DirectX::XMFLOAT2> twistLimits;
		std::optional<SavedSwingLimits> swingLimits;

		float minDistance = 0.0f;
		std::optional<float> maxDistance; // empty: infinity
		float stiffness = 0.0f;
		float damping = 0.0f;

		PhysicsJointDriveType drive = PhysicsJointDriveType::None;
		float driveTarget = 0.0f;
		float driveStiffness = 0.0f;
		float driveDamping = 0.0f;
		float driveMaxForce = 0.0f;

		bool isBroken = false;
	};

	struct SavedJoints
	{
		std::vector<SavedJoint> joints;
	};

	void Describe(TypeBuilder<SavedSwingLimits>& type)
	{
		type.SetName("PhysicsSwingLimits");
		type.Field("y", &SavedSwingLimits::y);
		type.Field("z", &SavedSwingLimits::z);
	}

	void Describe(TypeBuilder<SavedJoint>& type)
	{
		type.SetName("PhysicsJoint");
		type.Field("name", &SavedJoint::name);
		type.Field("toWorld", &SavedJoint::toWorld);
		type.Field("bodyB", &SavedJoint::bodyB);
		type.Field("type", &SavedJoint::type);
		type.Field("positionA", &SavedJoint::positionA);
		type.Field("rotationA", &SavedJoint::rotationA);
		type.Field("positionB", &SavedJoint::positionB);
		type.Field("rotationB", &SavedJoint::rotationB);
		type.Field("bodiesCollide", &SavedJoint::bodiesCollide);
		type.Field("breakForce", &SavedJoint::breakForce);
		type.Field("breakTorque", &SavedJoint::breakTorque);
		type.Field("limits", &SavedJoint::limits);
		type.Field("swingLimit", &SavedJoint::swingLimit);
		type.Field("twistLimits", &SavedJoint::twistLimits);
		type.Field("swingLimits", &SavedJoint::swingLimits);
		type.Field("minDistance", &SavedJoint::minDistance);
		type.Field("maxDistance", &SavedJoint::maxDistance);
		type.Field("stiffness", &SavedJoint::stiffness);
		type.Field("damping", &SavedJoint::damping);
		type.Field("drive", &SavedJoint::drive);
		type.Field("driveTarget", &SavedJoint::driveTarget);
		type.Field("driveStiffness", &SavedJoint::driveStiffness);
		type.Field("driveDamping", &SavedJoint::driveDamping);
		type.Field("driveMaxForce", &SavedJoint::driveMaxForce);
		type.Field("isBroken", &SavedJoint::isBroken);
	}

	void Describe(TypeBuilder<SavedJoints>& type)
	{
		type.SetName(PhysicsJoints::typeName);
		type.Field("joints", &SavedJoints::joints);
	}

	std::optional<float> ToSavedMaximum(float value)
	{
		return value == std::numeric_limits<float>::infinity() ? std::nullopt : std::optional<float>(value);
	}

	std::optional<DirectX::XMFLOAT2> ToSavedLimits(const std::optional<PhysicsJointLimits>& limits)
	{
		if (!limits)
			return std::nullopt;

		return DirectX::XMFLOAT2(limits->lower, limits->upper);
	}

	std::optional<PhysicsJointLimits> FromSavedLimits(const std::optional<DirectX::XMFLOAT2>& limits)
	{
		if (!limits)
			return std::nullopt;

		return PhysicsJointLimits{ limits->x, limits->y };
	}

	SavedJoint ToSaved(const PhysicsJointsComponent::Entry& entry)
	{
		const PhysicsJointState state = entry.joint != nullptr ? entry.joint->GetState() : entry.state;

		SavedJoint saved;
		saved.name = entry.name;
		saved.toWorld = entry.bodyB.IsNull();
		saved.bodyB = entry.bodyB;
		saved.type = state.type;
		saved.positionA = state.frameA.position;
		saved.rotationA = state.frameA.rotation;
		saved.positionB = state.frameB.position;
		saved.rotationB = state.frameB.rotation;
		saved.bodiesCollide = state.bodiesCollide;
		saved.breakForce = ToSavedMaximum(state.breakForce);
		saved.breakTorque = ToSavedMaximum(state.breakTorque);
		saved.limits = ToSavedLimits(state.limits);
		saved.swingLimit = state.swingLimit;
		saved.twistLimits = ToSavedLimits(state.twistLimits);

		if (state.swingLimits)
			saved.swingLimits = SavedSwingLimits{ { state.swingLimits->y.lower, state.swingLimits->y.upper }, { state.swingLimits->z.lower, state.swingLimits->z.upper } };

		saved.minDistance = state.minDistance;
		saved.maxDistance = ToSavedMaximum(state.maxDistance);
		saved.stiffness = state.stiffness;
		saved.damping = state.damping;
		saved.drive = state.drive.type;
		saved.driveTarget = state.drive.target;
		saved.driveStiffness = state.drive.stiffness;
		saved.driveDamping = state.drive.damping;
		saved.driveMaxForce = state.drive.maxForce;
		saved.isBroken = state.isBroken;

		return saved;
	}

	PhysicsJointState FromSaved(const SavedJoint& saved)
	{
		constexpr float infinity = std::numeric_limits<float>::infinity();

		PhysicsJointState state;
		state.type = saved.type;
		state.frameA = { saved.positionA, saved.rotationA };
		state.frameB = { saved.positionB, saved.rotationB };
		state.bodiesCollide = saved.bodiesCollide;
		state.breakForce = saved.breakForce.value_or(infinity);
		state.breakTorque = saved.breakTorque.value_or(infinity);
		state.limits = FromSavedLimits(saved.limits);
		state.swingLimit = saved.swingLimit;
		state.twistLimits = FromSavedLimits(saved.twistLimits);

		if (saved.swingLimits)
			state.swingLimits = PhysicsSwingLimits{ { saved.swingLimits->y.x, saved.swingLimits->y.y }, { saved.swingLimits->z.x, saved.swingLimits->z.y } };

		state.minDistance = saved.minDistance;
		state.maxDistance = saved.maxDistance.value_or(infinity);
		state.stiffness = saved.stiffness;
		state.damping = saved.damping;
		state.drive = { saved.drive, saved.driveTarget, saved.driveStiffness, saved.driveDamping, saved.driveMaxForce };
		state.isBroken = saved.isBroken;

		return state;
	}

	PhysicsBody* FindBody(const Scene& scene, Entity entity)
	{
		if (!scene.IsAlive(entity))
			return nullptr;

		const PhysicsComponent* physics = scene.GetRegistry().TryGet<PhysicsComponent>(entity);

		return physics == nullptr ? nullptr : physics->body.get();
	}

	// why a joint can't be saved, empty if it can
	std::string FindSaveProblem(const ComponentSaveContext& context, Entity entity, const PhysicsJointsComponent::Entry& entry)
	{
		if (FindBody(context.scene, entity) == nullptr)
			return "the entity has no physics body";

		if (entry.bodyB.IsNull())
			return {};

		if (!context.scene.IsAlive(entry.bodyB))
			return "its other entity is gone";

		if (context.isKept && !context.isKept(entry.bodyB))
			return std::format("its other entity {} is not saved", context.scene.GetDisplayName(entry.bodyB));

		if (FindBody(context.scene, entry.bodyB) == nullptr)
			return "its other entity has no physics body";

		return {};
	}

	// an entry of a file, whose joint is made if it can be
	PhysicsJointsComponent::Entry LoadEntry(ComponentLoadContext& context, Entity entity, const SavedJoint& saved)
	{
		PhysicsJointsComponent::Entry entry;
		entry.name = saved.name;
		entry.bodyB = saved.toWorld ? Entity() : saved.bodyB;
		entry.state = FromSaved(saved);

		const auto problem = [&](const char* reason)
			{
				return std::format("joint \"{}\": {}", saved.name, reason);
			};

		PhysicsBody* bodyA = FindBody(context.scene, entity);
		PhysicsBody* bodyB = FindBody(context.scene, entry.bodyB);

		THROW_INTERNAL_ERROR_IF(problem("its body is missing").c_str(), bodyA == nullptr);
		THROW_INTERNAL_ERROR_IF(problem("its other entity or the body of that one is missing").c_str(), !saved.toWorld && bodyB == nullptr);

		// a joint to the world goes with a prefab which is put elsewhere
		if (saved.toWorld && context.placementMove)
			entry.state.frameB = PhysicsJoints::MovePose(entry.state.frameB, context.placementMove->first, context.placementMove->second);

		if (entry.state.isBroken)
			return entry;

		if (!PhysicsJoints::CanJoin(*bodyA, bodyB))
		{
			context.issues.push_back(std::format("Entity {}: {}", context.scene.GetDisplayName(entity),
				problem("can't act between these bodies, it is kept without acting")));

			return entry;
		}

		entry.joint = context.load.physics->CreateJoint(entry.state, bodyA, bodyB, entity.ToUserData());

		return entry;
	}

	// makes the joint of an entry without one, if the bodies are there and allow it
	void Connect(Scene& scene, PhysicsWorld& world, Entity entity, PhysicsJointsComponent::Entry& entry)
	{
		PhysicsBody* bodyA = FindBody(scene, entity);
		PhysicsBody* bodyB = FindBody(scene, entry.bodyB);

		if (entry.state.isBroken || bodyA == nullptr || (!entry.bodyB.IsNull() && bodyB == nullptr) || !PhysicsJoints::CanJoin(*bodyA, bodyB))
			return;

		// refused values leave the entry as it is. An edit of a body must not fail for them
		try
		{
			entry.joint = world.CreateJoint(entry.state, bodyA, bodyB, entity.ToUserData());
		}
		catch (...)
		{
			Log::Write(LogLevel::Warning, "physics", std::format("Entity {}: joint \"{}\" can't be made again: {}",
				scene.GetDisplayName(entity), entry.name, SceneContent::GetExceptionReason()));
		}
	}

	template<class Joint, class Description>
	Joint& AddJoint(Scene& scene, PhysicsWorld& world, Entity entityA, Entity entityB, Description& description, std::string name,
		std::unique_ptr<Joint>(PhysicsWorld::* create)(const Description&))
	{
		THROW_OBJECT_STATE_ERROR_IF("A physics joint needs a living entity with a physics body", FindBody(scene, entityA) == nullptr);
		THROW_OBJECT_STATE_ERROR_IF("The other entity of a physics joint needs a physics body", !entityB.IsNull() && FindBody(scene, entityB) == nullptr);

		description.bodyA = FindBody(scene, entityA);
		description.bodyB = FindBody(scene, entityB);
		description.userData = entityA.ToUserData();

		std::unique_ptr<Joint> joint = (world.*create)(description);
		Joint& result = *joint;

		Registry& registry = scene.GetRegistry();
		PhysicsJointsComponent* component = registry.TryGet<PhysicsJointsComponent>(entityA);

		if (component == nullptr)
			component = &registry.Add<PhysicsJointsComponent>(entityA);

		PhysicsJointsComponent::Entry entry;
		entry.name = std::move(name);
		entry.bodyB = entityB;
		entry.joint = std::move(joint);
		component->joints.push_back(std::move(entry));

		return result;
	}
}

PhysicsFixedJoint& PhysicsJoints::Add(Scene& scene, PhysicsWorld& world, Entity entityA, Entity entityB, PhysicsFixedJointDescription description, std::string name)
{
	return AddJoint(scene, world, entityA, entityB, description, std::move(name), &PhysicsWorld::CreateFixedJoint);
}

PhysicsHingeJoint& PhysicsJoints::Add(Scene& scene, PhysicsWorld& world, Entity entityA, Entity entityB, PhysicsHingeJointDescription description, std::string name)
{
	return AddJoint(scene, world, entityA, entityB, description, std::move(name), &PhysicsWorld::CreateHingeJoint);
}

PhysicsSliderJoint& PhysicsJoints::Add(Scene& scene, PhysicsWorld& world, Entity entityA, Entity entityB, PhysicsSliderJointDescription description, std::string name)
{
	return AddJoint(scene, world, entityA, entityB, description, std::move(name), &PhysicsWorld::CreateSliderJoint);
}

PhysicsBallJoint& PhysicsJoints::Add(Scene& scene, PhysicsWorld& world, Entity entityA, Entity entityB, PhysicsBallJointDescription description, std::string name)
{
	return AddJoint(scene, world, entityA, entityB, description, std::move(name), &PhysicsWorld::CreateBallJoint);
}

PhysicsDistanceJoint& PhysicsJoints::Add(Scene& scene, PhysicsWorld& world, Entity entityA, Entity entityB, PhysicsDistanceJointDescription description, std::string name)
{
	return AddJoint(scene, world, entityA, entityB, description, std::move(name), &PhysicsWorld::CreateDistanceJoint);
}

PhysicsJoint* PhysicsJoints::Find(Scene& scene, Entity entity, std::string_view name)
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to find a joint of a destroyed entity", !scene.IsAlive(entity));

	if (PhysicsJointsComponent* component = scene.GetRegistry().TryGet<PhysicsJointsComponent>(entity))
		for (const PhysicsJointsComponent::Entry& entry : component->joints)
			if (entry.name == name)
				return entry.joint.get();

	return nullptr;
}

bool PhysicsJoints::Remove(Scene& scene, Entity entity, std::string_view name)
{
	THROW_OBJECT_STATE_ERROR_IF("Tried to remove a joint of a destroyed entity", !scene.IsAlive(entity));

	Registry& registry = scene.GetRegistry();
	PhysicsJointsComponent* component = registry.TryGet<PhysicsJointsComponent>(entity);

	if (component == nullptr)
		return false;

	const auto found = std::ranges::find(component->joints, name, &PhysicsJointsComponent::Entry::name);

	if (found == component->joints.end())
		return false;

	component->joints.erase(found);

	if (component->joints.empty())
		registry.Remove<PhysicsJointsComponent>(entity);

	return true;
}

void PhysicsJoints::Reconnect(Scene& scene, PhysicsWorld& world, Entity entity)
{
	scene.GetRegistry().ForEach<PhysicsJointsComponent>([&](Entity owner, PhysicsJointsComponent& component)
		{
			for (PhysicsJointsComponent::Entry& entry : component.joints)
			{
				if (owner != entity && entry.bodyB != entity)
					continue;

				if (entry.joint != nullptr)
				{
					if (entry.joint->IsAttached())
						continue;

					entry.state = entry.joint->GetState();
					entry.joint.reset();
				}

				Connect(scene, world, owner, entry);
			}
		});
}

PhysicsPose PhysicsJoints::MovePose(const PhysicsPose& pose, const PhysicsPose& from, const PhysicsPose& to)
{
	using namespace DirectX;

	const XMVECTOR turn = XMQuaternionMultiply(XMQuaternionConjugate(XMLoadFloat4(&from.rotation)), XMLoadFloat4(&to.rotation));
	const XMVECTOR offset = XMVectorSubtract(XMLoadFloat3(&pose.position), XMLoadFloat3(&from.position));

	PhysicsPose moved;
	XMStoreFloat3(&moved.position, XMVectorAdd(XMLoadFloat3(&to.position), XMVector3Rotate(offset, turn)));
	XMStoreFloat4(&moved.rotation, XMQuaternionNormalize(XMQuaternionMultiply(XMLoadFloat4(&pose.rotation), turn)));

	return moved;
}

void PhysicsJoints::FollowBody(Registry& registry, Entity entity, const PhysicsPose& from, const PhysicsPose& to)
{
	PhysicsJointsComponent* component = registry.TryGet<PhysicsJointsComponent>(entity);

	if (component == nullptr || PhysicsBodyEditing::IsSamePose(from, to))
		return;

	for (PhysicsJointsComponent::Entry& entry : component->joints)
	{
		if (!entry.bodyB.IsNull())
			continue;

		std::optional<PhysicsJointsComponent::MoveOrigin>& origin = entry.moveOrigin;

		if (!origin || !PhysicsBodyEditing::IsSamePose(origin->movedTo, from))
			origin = { from, entry.joint != nullptr ? entry.joint->GetState().frameB : entry.state.frameB, from };

		// from the origin each time, so that the same pose of the body gives the same frame
		const PhysicsPose frame = PhysicsBodyEditing::IsSamePose(to, origin->body) ? origin->frame : MovePose(origin->frame, origin->body, to);
		origin->movedTo = to;

		if (entry.joint != nullptr)
			entry.joint->SetWorldFrame(frame);
		else
			entry.state.frameB = frame;
	}
}

bool PhysicsJoints::CanJoin(const PhysicsBody& bodyA, const PhysicsBody* bodyB)
{
	const PhysicsMotionType typeA = bodyA.GetMotionType();

	return typeA == PhysicsMotionType::Dynamic
		|| (typeA != PhysicsMotionType::Static && bodyB != nullptr && bodyB->GetMotionType() == PhysicsMotionType::Dynamic);
}

void PhysicsJoints::ReportUnsaved(const Scene& scene, std::span<const Entity> entities, std::vector<std::string>& issues)
{
	const Registry& registry = scene.GetRegistry();

	// joints which are saved, and those which were reported at their other body
	std::unordered_set<const PhysicsJoint*> known;

	registry.ForEach<PhysicsJointsComponent>([&](Entity, const PhysicsJointsComponent& component)
		{
			for (const PhysicsJointsComponent::Entry& entry : component.joints)
				if (entry.joint != nullptr)
					known.insert(entry.joint.get());
		});

	for (const Entity entity : entities)
	{
		const PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(entity);

		if (physics == nullptr)
			continue;

		bool hasUnknown = false;

		for (std::size_t i = 0; i < physics->body->GetJointCount(); i++)
			hasUnknown |= known.insert(&physics->body->GetJoint(i)).second;

		if (hasUnknown)
			issues.push_back(std::format("Entity {}: its body has joints which were made without PhysicsJoints::Add and can't be saved",
				scene.GetDisplayName(entity)));
	}
}

ComponentType PhysicsJoints::CreateComponentType()
{
	ComponentType type;
	type.name = typeName;
	type.needsPhysics = true;

	type.has = [](const Registry& registry, Entity entity) { return registry.Has<PhysicsJointsComponent>(entity); };

	type.canWrite = [](ComponentSaveContext& context, Entity entity)
		{
			bool isAny = false;

			for (const PhysicsJointsComponent::Entry& entry : context.scene.GetRegistry().Get<PhysicsJointsComponent>(entity).joints)
			{
				const std::string problem = FindSaveProblem(context, entity, entry);

				if (problem.empty())
					isAny = true;
				else
					context.issues.push_back(std::format("Entity {}: joint \"{}\" can't be saved, {}",
						context.scene.GetDisplayName(entity), entry.name, problem));
			}

			return isAny;
		};

	type.write = [](ComponentSaveContext& context, Entity entity)
		{
			SavedJoints saved;

			for (const PhysicsJointsComponent::Entry& entry : context.scene.GetRegistry().Get<PhysicsJointsComponent>(entity).joints)
				if (FindSaveProblem(context, entity, entry).empty())
					saved.joints.push_back(ToSaved(entry));

			context.writer.Write(saved);
		};

	type.read = [](ComponentLoadContext& context, Entity entity)
		{
			SavedJoints saved;
			const size_t issueCount = context.reader.GetIssues().size();

			THROW_INTERNAL_ERROR_IF("Physics joints are damaged", !context.reader.Read(saved));

			// a joint with other values would be another one
			if (context.reader.GetIssues().size() != issueCount)
			{
				context.Report(entity, typeName, "their data is damaged");
				return;
			}

			context.afterBodies.push_back([&context, entity, saved = std::move(saved)]()
				{
					if (!context.scene.IsAlive(entity))
						return;

					PhysicsJointsComponent component;

					for (const SavedJoint& joint : saved.joints)
						context.Try(entity, typeName, [&]() { component.joints.push_back(LoadEntry(context, entity, joint)); });

					if (!component.joints.empty())
						context.scene.GetRegistry().Add<PhysicsJointsComponent>(entity, std::move(component));
				});
		};

	return type;
}
