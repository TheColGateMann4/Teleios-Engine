#include "ComponentTypes.h"
#include "Audio/AudioSystem.h"
#include "Error/ErrorHandler.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/AudioPosition.h"
#include "Scene/LiveMeshes.h"
#include "Scene/PhysicsBodyEditing.h"
#include "Scene/PhysicsJoints.h"
#include "Scene/PhysicsSleep.h"
#include "Macros/ErrorMacros.h"
#include "Scene/SceneModelTypes.h"
#include "Scene/SceneActionTypes.h"

#include "Components/AudioReverbVolumeComponent.h"
#include "Components/DataComponents.h"
#include "Components/EndpointComponent.h"
#include "Components/PhysicsComponent.h"
#include "Components/TransformComponent.h"
#include "Components/UiDocumentComponent.h"

#include "SceneLimits.h"
#include "SceneTableTypes.h"
#include "Serialization/TypeSchema.h"
#include "Systems/LodSelection.h"

#include <algorithm>
#include <cfloat>
#include <cstring>
#include <format>
#include <map>
#include <set>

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

	ComponentType CreateTransformType()
	{
		ComponentType type;
		type.name = GetType<SavedTransform>().GetName();

		type.has = [](const Registry& registry, Entity entity) { return registry.Has<TransformComponent>(entity); };

		type.description = &GetType<SavedTransform>();

		type.save = [](const Scene& scene, Entity entity, ObjectWriter& writer)
			{
				const Registry& registry = scene.GetRegistry();
				const TransformComponent& transform = registry.Get<TransformComponent>(entity);

				SavedTransform saved;
				saved.position = transform.GetPosition();
				saved.scale = transform.GetScale();
				DirectX::XMStoreFloat4(&saved.rotation, transform.GetQuaternionRotation());

				// the transform of a moving body is interpolated between two steps, so the pose of the body is saved
				if (const PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(entity))
					if (physics->body->GetMotionType() != PhysicsMotionType::Static)
					{
						const PhysicsPose pose = PhysicsBodyEditing::GetSavedPose(*physics);
						saved.position = pose.position;
						saved.rotation = pose.rotation;
					}

				writer.Write(saved);
			};

		type.write = [save = type.save](ComponentSaveContext& context, Entity entity) { save(context.scene, entity, context.writer); };

		type.apply = [save = type.save](Scene& scene, Entity entity, ObjectReader& reader, const SceneLoadContext&)
			{
				TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(entity);

				// what save shows: for a moving body its pose
				ObjectWriter writer;
				save(scene, entity, writer);
				const std::vector<std::byte> shown = writer.Finish();

				SavedTransform saved;
				ObjectReader current(shown);
				THROW_INTERNAL_ERROR_IF("A transform is damaged", !current.Read(saved));

				const SavedTransform before = saved;

				THROW_INTERNAL_ERROR_IF("A transform is damaged", !reader.Read(saved));

				// only what differs, so that an unmoved entity is not marked as moved
				const bool isMoved = std::memcmp(&saved.position, &before.position, sizeof(saved.position)) != 0;
				const bool isTurned = std::memcmp(&saved.rotation, &before.rotation, sizeof(saved.rotation)) != 0;

				if (std::memcmp(&saved.scale, &before.scale, sizeof(saved.scale)) != 0)
					transform.SetScale(saved.scale);

				if (!isMoved && !isTurned)
					return;

				// the body goes along, its pose would be saved instead of the new one
				if (scene.GetRegistry().Has<PhysicsComponent>(entity))
					PhysicsBodyEditing::Move(scene, entity, saved.position, saved.rotation);
				else
				{
					if (isMoved)
						transform.SetPosition(saved.position);

					if (isTurned)
						transform.SetQuaternionRotation(DirectX::XMLoadFloat4(&saved.rotation));
				}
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
		PhysicsBodyEditing::Extend(type);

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

		type.description = &GetType<AudioReverbVolumeDescription>();

		type.save = [](const Scene& scene, Entity entity, ObjectWriter& writer)
			{
				const AudioReverbVolumeComponent& component = scene.GetRegistry().Get<AudioReverbVolumeComponent>(entity);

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

				writer.Write(description);
			};

		type.write = [save = type.save](ComponentSaveContext& context, Entity entity) { save(context.scene, entity, context.writer); };

		type.apply = [save = type.save](Scene& scene, Entity entity, ObjectReader& reader, const SceneLoadContext&)
			{
				// from what it has now, the pose is not part of the saved data
				ObjectWriter writer;
				save(scene, entity, writer);
				const std::vector<std::byte> now = writer.Finish();

				AudioReverbVolumeComponent& component = scene.GetRegistry().Get<AudioReverbVolumeComponent>(entity);
				AudioReverbVolumeDescription description = component.description;

				ObjectReader current(now);
				THROW_INTERNAL_ERROR_IF("A reverb volume is damaged", !current.Read(description) || !reader.Read(description));

				if (AudioReverbVolume* volume = component.volume.get())
				{
					volume->SetHalfExtents(description.halfExtents);
					volume->SetDecayTime(description.decayTime);
					volume->SetDamping(description.damping);
					volume->SetWetMix(description.wetMix);
					volume->SetFadeDistance(description.fadeDistance);
					volume->SetReflectionsScale(description.reflectionsScale);
					volume->SetPriority(description.priority);
					volume->SetEnabled(description.isEnabled);
				}

				component.description = description;
			};

		type.add = [](Scene& scene, Entity entity, const SceneLoadContext& context)
			{
				THROW_OBJECT_STATE_ERROR_IF("A reverb volume needs an audio system", context.audio == nullptr);

				scene.AddAudioReverbVolume(entity, *context.audio);
			};

		type.remove = [](Scene& scene, Entity entity, const SceneLoadContext&) { scene.GetRegistry().Remove<AudioReverbVolumeComponent>(entity); };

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

	ComponentType Extended(ComponentType type, void (*extend)(ComponentType&))
	{
		extend(type);

		return type;
	}

	// for components whose meshes or other parts are only made when a scene or model is loaded
	ComponentType OnlyEdited(ComponentType type)
	{
		type.add = nullptr;
		type.remove = nullptr;

		return type;
	}

	// shown, but only what makes it sets it
	ComponentType OnlyShown(ComponentType type)
	{
		type.apply = nullptr;

		return OnlyEdited(std::move(type));
	}

	// the scene throws in its update for more
	template<class T>
	ComponentType Limited(ComponentType type, unsigned int maxCount)
	{
		type.add = [add = type.add, maxCount](Scene& scene, Entity entity, const SceneLoadContext& context)
			{
				THROW_OBJECT_STATE_ERROR_IF("The scene has as many lights of this type as it supports", scene.GetRegistry().Count<T>() >= maxCount);

				add(scene, entity, context);
			};

		return type;
	}

	std::vector<ComponentType> CreateEngineTypes()
	{
		std::vector<ComponentType> table;

		Insert(table, CreateTransformType());
		Insert(table, CreatePhysicsType());
		Insert(table, PhysicsJoints::CreateComponentType());
		Insert(table, PhysicsSleep::CreateComponentType());
		Insert(table, CreateReverbVolumeType());
		Insert(table, SceneActionTypes::Create());
		Insert(table, AudioPosition::CreateComponentType());

		Insert(table, ComponentTypes::Create<CameraComponent>(CheckCamera));
		Insert(table, ComponentTypes::Create<FreeCameraComponent>());
		Insert(table, ComponentTypes::Create<EndpointComponent>());
		Insert(table, ComponentTypes::Create<UiDocumentComponent>());
		Insert(table, Limited<PointLightComponent>(ComponentTypes::Create<PointLightComponent>(), SceneLimits::maxPointLights));
		Insert(table, Limited<SpotLightComponent>(ComponentTypes::Create<SpotLightComponent>(), SceneLimits::maxSpotLights));
		Insert(table, Limited<DirectionalLightComponent>(ComponentTypes::Create<DirectionalLightComponent>(), SceneLimits::maxDirectionalLights));
		Insert(table, Extended(ComponentTypes::Create<LightSphereComponent>(), LiveMeshes::ExtendLightSphere));
		Insert(table, ComponentTypes::Create<WaterComponent>());
		Insert(table, ComponentTypes::Create<NavigationAgentComponent>());
		Insert(table, ComponentTypes::Create<NavigationAreaComponent>());
		Insert(table, ComponentTypes::Create<ParticleEffectComponent>());
		Insert(table, Extended(ComponentTypes::Create<PrimitiveComponent>(), LiveMeshes::ExtendPrimitive));
		Insert(table, Extended(ComponentTypes::Create<ViewModelComponent>(), LiveMeshes::ExtendViewModel));
		Insert(table, ComponentTypes::Create<InstancePropertiesComponent>());
		Insert(table, OnlyShown(ComponentTypes::Create<PrefabComponent>()));
		Insert(table, Extended(ComponentTypes::Create<LodComponent>(CheckLevelsOfDetail), LiveMeshes::ExtendLevelsOfDetail));
		Insert(table, Extended(ComponentTypes::Create<MaterialComponent>(), LiveMeshes::ExtendMaterialList));

		for (ComponentType& type : SceneModelTypes::Create())
			Insert(table, std::move(type));

		// those which refer to tables of the file
		for (ComponentType& type : CreateTableComponentTypes())
			Insert(table, std::move(type));

		return table;
	}

	struct Entry
	{
		ComponentType type;
		bool isRegistered = false;
		bool isOfGame = false;
	};

	struct TypeTable
	{
		// entries are never removed, so that pointers to types stay good
		std::map<std::string, Entry, std::less<>> entries;
		std::vector<ComponentType> sorted; // the registered ones

		void Rebuild()
		{
			sorted.clear();

			for (const auto& [name, entry] : entries)
				if (entry.isRegistered)
					sorted.push_back(entry.type);
		}

		void Set(ComponentType type, bool isOfGame)
		{
			Entry& entry = entries[type.name];
			entry.type = std::move(type);
			entry.isRegistered = true;
			entry.isOfGame = isOfGame;
		}
	};

	TypeTable& GetTable()
	{
		static TypeTable table = []()
			{
				TypeTable result;

				for (ComponentType& type : CreateEngineTypes())
					result.Set(std::move(type), false);

				result.Rebuild();

				return result;
			}();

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
	THROW_INTERNAL_ERROR_IF(("Component type is registered twice: " + type.name).c_str(), Find(type.name) != nullptr);

	TypeTable& table = GetTable();
	table.Set(std::move(type), true);
	table.Rebuild();
}

void ComponentTypes::Unregister(std::string_view name)
{
	TypeTable& table = GetTable();
	const auto found = table.entries.find(name);

	if (found == table.entries.end() || !found->second.isRegistered)
		return;

	THROW_INTERNAL_ERROR_IF("Types of the engine can't be removed", !found->second.isOfGame);

	found->second.isRegistered = false;
	table.Rebuild();
}

const std::vector<ComponentType>& ComponentTypes::GetAll()
{
	return GetTable().sorted;
}

const ComponentType* ComponentTypes::Find(std::string_view name)
{
	const TypeTable& table = GetTable();
	const auto found = table.entries.find(name);

	return found == table.entries.end() || !found->second.isRegistered ? nullptr : &found->second.type;
}

std::vector<ComponentType> ComponentTypes::GetAllWithUnknown(const Registry& registry, std::vector<std::string>& issues)
{
	std::vector<ComponentType> result = GetAll();
	std::set<std::string> unknown;

	registry.ForEach<DataComponents>([&](Entity, const DataComponents& data)
		{
			for (const DataComponent& component : data.components)
			{
				const ComponentType* type = Find(component.typeName);

				if (type == nullptr)
					unknown.insert(component.typeName);
				// registered after the load: the type doesn't look into the data
				else if (!type->schema)
					issues.push_back(std::format("A component {} is kept as data and not saved, see ComponentAccess::ApplySchema", component.typeName));
			}
		});

	for (const std::string& name : unknown)
		Insert(result, DataComponentTypes::CreateUnknown(name));

	return result;
}

std::vector<std::string> ComponentTypes::SaveSchema(const std::filesystem::path& path)
{
	TypeSchema schema;
	std::vector<std::string> leftOut;

	for (const auto& [name, entry] : GetTable().entries)
	{
		if (!entry.isRegistered || !entry.isOfGame || entry.type.schema)
			continue;

		if (entry.type.description == nullptr || entry.type.description->GetName() != name)
			leftOut.push_back(name);
		else
			schema.AddType(*entry.type.description);
	}

	schema.SaveToFile(path);

	return leftOut;
}

void ComponentTypes::RegisterSchema(TypeSchema schema)
{
	schema.Check();

	TypeTable& table = GetTable();

	for (const std::uint32_t index : schema.types)
	{
		const ComponentType* type = Find(schema.structs[index].name);

		THROW_INTERNAL_ERROR_IF(("A type of the schema is registered already: " + schema.structs[index].name).c_str(),
			type != nullptr && !type->schema);
	}

	for (auto& [name, entry] : table.entries)
		if (entry.type.schema)
			entry.isRegistered = false;

	const std::shared_ptr<const TypeSchema> shared = std::make_shared<const TypeSchema>(std::move(schema));

	for (const std::uint32_t index : shared->types)
		table.Set(DataComponentTypes::Create(shared, index), true);

	table.Rebuild();
}
