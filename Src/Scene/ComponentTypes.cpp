#include "ComponentTypes.h"
#include "Audio/AudioSystem.h"
#include "Error/ErrorHandler.h"
#include "Physics/PhysicsWorld.h"
#include "Macros/ErrorMacros.h"
#include "Scene/SceneModelTypes.h"

#include "Components/AudioReverbVolumeComponent.h"
#include "Components/PhysicsComponent.h"
#include "Components/TransformComponent.h"

#include "SceneTableTypes.h"
#include "Systems/LodSelection.h"

#include <algorithm>
#include <cfloat>
#include <cstring>
#include <format>

namespace
{
	struct SavedTransform
	{
		DirectX::XMFLOAT3 position = {};
		DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
		DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	};

	struct SavedBody
	{
		std::uint32_t shape = 0; // index into the table of shapes
		PhysicsMotionType motionType = PhysicsMotionType::Dynamic;
		std::uint32_t layer = 0;
		bool isTrigger = false;
		bool reportsContacts = false;
		float friction = 0.0f;
		float restitution = 0.0f;

		// of dynamic and kinematic bodies, from the body itself
		float mass = 0.0f;
		DirectX::XMFLOAT3 centerOfMass = {};
		DirectX::XMFLOAT3 linearVelocity = {};
		DirectX::XMFLOAT3 angularVelocity = {};
		float linearDamping = 0.0f;
		float angularDamping = 0.0f;
		bool gravityEnabled = false;
		PhysicsAxisLock lockedAxes;
	};

	void Describe(TypeBuilder<SavedTransform>& type)
	{
		type.SetName("Transform");
		type.Field("position", &SavedTransform::position).SetLimits(-FLT_MAX, FLT_MAX);
		type.Field("rotation", &SavedTransform::rotation).SetLimits(-FLT_MAX, FLT_MAX);
		type.Field("scale", &SavedTransform::scale).SetLimits(-FLT_MAX, FLT_MAX);
	}

	void Describe(TypeBuilder<SavedBody>& type)
	{
		type.SetName("PhysicsBody");
		type.Field("shape", &SavedBody::shape);
		type.Field("motionType", &SavedBody::motionType);
		type.Field("layer", &SavedBody::layer).SetLimits(0.0, 31.0);
		type.Field("isTrigger", &SavedBody::isTrigger);
		type.Field("reportsContacts", &SavedBody::reportsContacts);
		type.Field("friction", &SavedBody::friction).SetLimits(0.0, FLT_MAX);
		type.Field("restitution", &SavedBody::restitution).SetLimits(0.0, 1.0);
		type.Field("mass", &SavedBody::mass).SetLimits(0.0, FLT_MAX);
		type.Field("centerOfMass", &SavedBody::centerOfMass).SetLimits(-FLT_MAX, FLT_MAX);
		type.Field("linearVelocity", &SavedBody::linearVelocity).SetLimits(-FLT_MAX, FLT_MAX);
		type.Field("angularVelocity", &SavedBody::angularVelocity).SetLimits(-FLT_MAX, FLT_MAX);
		type.Field("linearDamping", &SavedBody::linearDamping).SetLimits(0.0, FLT_MAX);
		type.Field("angularDamping", &SavedBody::angularDamping).SetLimits(0.0, FLT_MAX);
		type.Field("gravityEnabled", &SavedBody::gravityEnabled);
		type.Field("lockedAxes", &SavedBody::lockedAxes);
	}

	bool IsNear(float first, float second, float scale)
	{
		return std::fabs(first - second) <= 8.0f * FLT_EPSILON * scale;
	}

	// a body gives a pose which was set back with rounding errors. If it differs from the last known one only by those,
	// the known one is saved, so that saving a loaded scene gives the same bytes
	PhysicsPose GetSavedPose(const PhysicsComponent& physics)
	{
		const PhysicsPose pose = physics.body->GetPose();
		const PhysicsPose& known = physics.previousPose;

		const float scale = (std::max)({ 1.0f, std::fabs(pose.position.x), std::fabs(pose.position.y), std::fabs(pose.position.z) });

		const bool isSame = IsNear(pose.position.x, known.position.x, scale) && IsNear(pose.position.y, known.position.y, scale)
			&& IsNear(pose.position.z, known.position.z, scale)
			&& IsNear(pose.rotation.x, known.rotation.x, 1.0f) && IsNear(pose.rotation.y, known.rotation.y, 1.0f)
			&& IsNear(pose.rotation.z, known.rotation.z, 1.0f) && IsNear(pose.rotation.w, known.rotation.w, 1.0f);

		return isSame ? known : pose;
	}

	ComponentType CreateTransformType()
	{
		ComponentType type;
		type.name = GetType<SavedTransform>().GetName();

		type.has = [](const Registry& registry, Entity entity) { return registry.Has<TransformComponent>(entity); };

		type.write = [](ComponentSaveContext& context, Entity entity)
			{
				const Registry& registry = context.scene.GetRegistry();
				const TransformComponent& transform = registry.Get<TransformComponent>(entity);

				SavedTransform saved;
				saved.position = transform.GetPosition();
				saved.scale = transform.GetScale();
				DirectX::XMStoreFloat4(&saved.rotation, transform.GetQuaternionRotation());

				// the transform of a moving body is interpolated between two steps, so the pose of the body is saved
				if (const PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(entity))
					if (physics->body->GetMotionType() != PhysicsMotionType::Static)
					{
						const PhysicsPose pose = GetSavedPose(*physics);
						saved.position = pose.position;
						saved.rotation = pose.rotation;
					}

				context.writer.Write(saved);
			};

		type.read = [](ComponentLoadContext& context, Entity entity)
			{
				SavedTransform saved;

				THROW_INTERNAL_ERROR_IF("A transform is damaged", !context.reader.Read(saved));

				// every entity has one from its creation
				TransformComponent& transform = context.scene.GetRegistry().Get<TransformComponent>(entity);
				transform.SetPosition(saved.position);
				transform.SetQuaternionRotation(DirectX::XMLoadFloat4(&saved.rotation));
				transform.SetScale(saved.scale);
			};

		return type;
	}

	void AddBody(Scene& scene, PhysicsWorld& world, Entity entity, const SavedBody& saved, std::shared_ptr<const PhysicsShape> shape)
	{
		const bool isStatic = saved.motionType == PhysicsMotionType::Static;

		PhysicsBodyDescription description;
		description.shape = std::move(shape);
		description.motionType = saved.motionType;
		description.layer = saved.layer;
		description.isTrigger = saved.isTrigger;
		description.reportsContacts = saved.reportsContacts;
		description.friction = saved.friction;
		description.restitution = saved.restitution;

		if (!isStatic)
		{
			// as for shapes: PhysX asserts on inertia which is not finite
			const DirectX::XMFLOAT3 position = scene.GetRegistry().Get<TransformComponent>(entity).GetPosition();

			THROW_INTERNAL_ERROR_IF("Mass of a physics body is out of range", !(saved.mass >= 1.0e-6f && saved.mass <= 1.0e12f));

			for (const float value : { position.x, position.y, position.z, saved.centerOfMass.x, saved.centerOfMass.y, saved.centerOfMass.z })
			{
				THROW_INTERNAL_ERROR_IF("Position of a moving physics body is out of range", !(std::fabs(value) <= 1.0e9f));
			}

			description.mass = saved.mass;
			description.linearDamping = saved.linearDamping;
			description.angularDamping = saved.angularDamping;
			description.gravityEnabled = saved.gravityEnabled;
			description.lockedAxes = saved.lockedAxes;
		}

		PhysicsComponent& physics = scene.AddPhysicsBody(entity, world, description);

		if (isStatic)
			return;

		PhysicsBody& body = *physics.body;

		// only set if the shapes give another one, so that the inertia is calculated as for the saved body
		const DirectX::XMFLOAT3 calculated = body.GetCenterOfMass();

		if (std::memcmp(&calculated, &saved.centerOfMass, sizeof(calculated)) != 0)
		{
			body.SetCenterOfMass(saved.centerOfMass);
			physics.description.centerOfMass = saved.centerOfMass;
		}

		// kinematic bodies only get velocities from their targets
		if (saved.motionType == PhysicsMotionType::Dynamic)
		{
			body.SetLinearVelocity(saved.linearVelocity);
			body.SetAngularVelocity(saved.angularVelocity);
		}

		// exactly the saved pose, the one of the body may differ by rounding
		const TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(entity);

		physics.previousPose.position = transform.GetPosition();
		DirectX::XMStoreFloat4(&physics.previousPose.rotation, transform.GetQuaternionRotation());
		physics.appliedPose = physics.previousPose;
	}

	ComponentType CreatePhysicsType()
	{
		ComponentType type;
		type.name = GetType<SavedBody>().GetName();
		type.needsPhysics = true;

		type.has = [](const Registry& registry, Entity entity) { return registry.Has<PhysicsComponent>(entity); };

		// a body whose shape is not in the table of the file is left out, SceneFile reports it
		type.canWrite = [](ComponentSaveContext& context, Entity entity)
			{
				return context.shapeIndices.contains(context.scene.GetRegistry().Get<PhysicsComponent>(entity).description.shape.get());
			};

		type.write = [](ComponentSaveContext& context, Entity entity)
			{
				const PhysicsComponent& physics = context.scene.GetRegistry().Get<PhysicsComponent>(entity);
				const PhysicsBody& body = *physics.body;

				SavedBody saved;
				saved.shape = context.shapeIndices.at(physics.description.shape.get());
				saved.motionType = body.GetMotionType();
				saved.layer = body.GetLayer();
				saved.isTrigger = body.IsTrigger();
				saved.reportsContacts = physics.description.reportsContacts;
				saved.friction = physics.description.friction;
				saved.restitution = physics.description.restitution;

				// zero or false for static bodies
				saved.mass = body.GetMass();
				saved.centerOfMass = body.GetCenterOfMass();
				saved.linearDamping = body.GetLinearDamping();
				saved.angularDamping = body.GetAngularDamping();
				saved.gravityEnabled = body.GetGravityEnabled();
				saved.lockedAxes = body.GetLockedAxes();

				if (saved.motionType == PhysicsMotionType::Dynamic)
				{
					saved.linearVelocity = body.GetLinearVelocity();
					saved.angularVelocity = body.GetAngularVelocity();
				}

				context.writer.Write(saved);
			};

		type.read = [](ComponentLoadContext& context, Entity entity)
			{
				SavedBody saved;

				THROW_INTERNAL_ERROR_IF("A physics body is damaged", !context.reader.Read(saved));
				THROW_INTERNAL_ERROR_IF("A physics body has a shape which doesn't exist", saved.shape >= context.shapes.size());

				if (context.shapes[saved.shape] == nullptr)
				{
					context.Report(entity, "PhysicsBody", "its shape: " + context.shapeIssues[saved.shape]);
					return;
				}

				// after the transforms
				context.afterComponents.push_back([&context, entity, saved, shape = context.shapes[saved.shape]]()
					{
						context.Try(entity, "PhysicsBody", [&]() { AddBody(context.scene, *context.load.physics, entity, saved, shape); });
					});
			};

		return type;
	}

	ComponentType CreateReverbVolumeType()
	{
		ComponentType type;
		type.name = GetType<AudioReverbVolumeDescription>().GetName();
		type.needsAudio = true;

		type.has = [](const Registry& registry, Entity entity) { return registry.Has<AudioReverbVolumeComponent>(entity); };

		type.write = [](ComponentSaveContext& context, Entity entity)
			{
				const AudioReverbVolumeComponent& component = context.scene.GetRegistry().Get<AudioReverbVolumeComponent>(entity);

				AudioReverbVolumeDescription description = component.description;

				// the volume can have been changed since it was created
				if (const AudioReverbVolume* volume = component.volume.get())
				{
					description.halfExtents = volume->GetHalfExtents();
					description.decayTime = volume->GetDecayTime();
					description.damping = volume->GetDamping();
					description.wetMix = volume->GetWetMix();
					description.fadeDistance = volume->GetFadeDistance();
					description.reflectionsScale = volume->GetReflectionsScale();
					description.priority = volume->GetPriority();
					description.isEnabled = volume->IsEnabled();
				}

				context.writer.Write(description);
			};

		type.read = [](ComponentLoadContext& context, Entity entity)
			{
				AudioReverbVolumeDescription description;

				THROW_INTERNAL_ERROR_IF("A reverb volume is damaged", !context.reader.Read(description));

				// after the transforms of the entity and its parents
				context.afterComponents.push_back([&context, entity, description]()
					{
						context.Try(entity, "AudioReverbVolume", [&]() { context.scene.AddAudioReverbVolume(entity, *context.load.audio, description); });
					});
			};

		return type;
	}

	// the projections need planes which are apart
	void CheckCamera(const CameraComponent& camera)
	{
		const CameraSettings& settings = camera.settings;

		THROW_INTERNAL_ERROR_IF("Near and far plane of a camera are not apart",
			!(settings.farZ - settings.nearZ > 0.0001f) || !(settings.viewModelFarZ - settings.viewModelNearZ > 0.0001f));

		// DirectXMath asserts on these in a later frame
		THROW_INTERNAL_ERROR_IF("Field of view, aspect ratio or near plane of a camera is out of range",
			!(settings.nearZ > 0.0f && settings.viewModelNearZ > 0.0f && settings.aspectRatio > 0.0001f
				&& settings.fovAngleY > 0.001f && settings.fovAngleY < 3.14f
				&& settings.viewModelFovAngleY > 0.001f && settings.viewModelFovAngleY < 3.14f));
	}

	void CheckLevelsOfDetail(const LodComponent& lod)
	{
		THROW_INTERNAL_ERROR_IF("Levels of detail need 1 to 8 levels", lod.levels.empty() || lod.levels.size() > LevelOfDetail::maxLevels);

		for (size_t i = 1; i < lod.levels.size(); i++)
		{
			THROW_INTERNAL_ERROR_IF("Screen sizes of levels of detail have to fall", !(lod.levels[i].minScreenSize < lod.levels[i - 1].minScreenSize));
		}

		THROW_INTERNAL_ERROR_IF("Screen sizes of levels of detail can't be negative", !(lod.levels.back().minScreenSize >= 0.0f));
	}

	void Insert(std::vector<ComponentType>& table, ComponentType type)
	{
		const auto position = std::ranges::lower_bound(table, type.name, {}, &ComponentType::name);

		THROW_INTERNAL_ERROR_IF(("Component type is registered twice: " + type.name).c_str(), position != table.end() && position->name == type.name);

		table.insert(position, std::move(type));
	}

	std::vector<ComponentType> CreateEngineTypes()
	{
		std::vector<ComponentType> table;

		Insert(table, CreateTransformType());
		Insert(table, CreatePhysicsType());
		Insert(table, CreateReverbVolumeType());

		Insert(table, ComponentTypes::Create<CameraComponent>(CheckCamera));
		Insert(table, ComponentTypes::Create<FreeCameraComponent>());
		Insert(table, ComponentTypes::Create<PointLightComponent>());
		Insert(table, ComponentTypes::Create<SpotLightComponent>());
		Insert(table, ComponentTypes::Create<DirectionalLightComponent>());
		Insert(table, ComponentTypes::Create<LightSphereComponent>());
		Insert(table, ComponentTypes::Create<WaterComponent>());
		Insert(table, ComponentTypes::Create<NavigationAgentComponent>());
		Insert(table, ComponentTypes::Create<NavigationAreaComponent>());
		Insert(table, ComponentTypes::Create<ParticleEffectComponent>());
		Insert(table, ComponentTypes::Create<PrimitiveComponent>());
		Insert(table, ComponentTypes::Create<ViewModelComponent>());
		Insert(table, ComponentTypes::Create<InstancePropertiesComponent>());
		Insert(table, ComponentTypes::Create<PrefabComponent>());
		Insert(table, ComponentTypes::Create<LodComponent>(CheckLevelsOfDetail));
		Insert(table, ComponentTypes::Create<MaterialComponent>());

		for (ComponentType& type : SceneModelTypes::Create())
			Insert(table, std::move(type));

		// those which refer to tables of the file
		for (ComponentType& type : CreateTableComponentTypes())
			Insert(table, std::move(type));

		return table;
	}

	std::vector<ComponentType>& GetTable()
	{
		static std::vector<ComponentType> table = CreateEngineTypes();

		return table;
	}
}

void ComponentLoadContext::Report(Entity entity, std::string_view component, std::string_view reason)
{
	issues.push_back(std::format("Entity {}: {} was left out: {}", scene.GetDisplayName(entity), component, reason));
}

bool ComponentLoadContext::Try(Entity entity, std::string_view component, const std::function<void()>& function)
{
	try
	{
		function();

		return true;
	}
	catch (const ErrorHandler::InternalException& exception)
	{
		Report(entity, component, exception.GetErrorString());
	}
	catch (const ErrorHandler::Exception& exception)
	{
		Report(entity, component, exception.what());
	}
	catch (const std::exception& exception)
	{
		Report(entity, component, exception.what());
	}

	return false;
}

void ComponentTypes::Register(ComponentType type)
{
	THROW_INTERNAL_ERROR_IF("Component type needs a name and its functions", type.name.empty() || !type.has || !type.write || !type.read);

	Insert(GetTable(), std::move(type));
}

const std::vector<ComponentType>& ComponentTypes::GetAll()
{
	return GetTable();
}

const ComponentType* ComponentTypes::Find(std::string_view name)
{
	const std::vector<ComponentType>& table = GetTable();
	const auto found = std::ranges::find(table, name, &ComponentType::name);

	return found == table.end() ? nullptr : &*found;
}
