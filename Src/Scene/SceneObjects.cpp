#include "SceneObjects.h"

#include "Error/ErrorHandler.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Decals.h"
#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/ModelImporter.h"
#include "Scene/Prefab.h"
#include "Scene/Scene.h"
#include "Scene/SceneLimits.h"
#include "Scene/Components/AudioSourceComponent.h"
#include "Scene/Components/DecalComponent.h"
#include "Scene/Components/DirectionalLightComponent.h"
#include "Scene/Components/ParticleEffectComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/SpotLightComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Components/UiDocumentComponent.h"
#include "Scene/Components/WaterComponent.h"

#include <DirectXMath.h>

#include <filesystem>
#include <format>

namespace
{
	using DirectX::XMFLOAT3;
	using DirectX::XM_PIDIV2;
	using DirectX::XM_PIDIV4;

	constexpr std::string_view shapes = "Shapes";
	constexpr std::string_view lights = "Lights";
	constexpr std::string_view effects = "Effects";
	constexpr std::string_view audio = "Audio";
	constexpr std::string_view assets = "Assets";

	const SceneObjects::Entry entries[] =
	{
		{ "Empty", "", {} },
		{ "Box", shapes, {} },
		{ "Sphere", shapes, {} },
		{ "Capsule", shapes, {} },
		{ "Pyramid", shapes, {} },
		{ "Plane", shapes, {} },
		{ "Camera", "", {} },
		{ "Point light", lights, {} },
		{ "Spot light", lights, {} },
		{ "Directional light", lights, {} },
		{ "Decal", effects, {} },
		{ "Water", effects, {} },
		{ "Particle effect", effects, {} },
		{ "Sound", audio, {} },
		{ "Reverb volume", audio, {} },
		{ "Trigger box", "", {} },
		{ "UI screen", "", {} },
		{ "Model", assets, AssetType::Model },
		{ "Prefab", assets, AssetType::Prefab }
	};

	// downwards, for what shines or projects along +Z
	constexpr XMFLOAT3 down = { XM_PIDIV2, 0.0f, 0.0f };

	Entity CreateAt(Scene& scene, std::string_view name, const XMFLOAT3& position)
	{
		const Entity entity = scene.CreateEntity(std::string(name));
		scene.GetRegistry().Get<TransformComponent>(entity).SetPosition(position);

		return entity;
	}

	Entity CreateShape(Scene& scene, std::string_view name, PrimitiveType type, const SceneLoadContext& context, const XMFLOAT3& position)
	{
		PrimitiveDescription description;
		description.type = type;

		if (type == PrimitiveType::Plane)
			description.halfExtents = { 5.0f, 0.0f, 5.0f };

		const std::string material = SceneObjects::AddDefaultMaterial(scene, context.graphics);

		if (context.graphics != nullptr)
			return EntityFactory::CreatePrimitive(*context.graphics, scene, material, description, position, EntityFactory::noRotation, std::string(name));

		return EntityFactory::CreatePrimitive(scene, material, description, position, EntityFactory::noRotation, std::string(name));
	}

	ParticleEffectDescription CreateParticleDescription()
	{
		ParticleEffectDescription description;

		// a fountain of sparks, which is seen at once
		ParticleEmitterDescription& emitter = description.emitters.emplace_back().description;
		emitter.rate = 30.0f;
		emitter.lifetime = { 1.0f, 2.0f };
		emitter.speed = { 1.0f, 2.0f };
		emitter.size = { 0.05f, 0.1f };
		emitter.shape.type = ParticleShapeType::Cone;
		emitter.shape.radius = 0.1f;

		return description;
	}

	// why the entry can't be made, empty if it can. Before anything is made, so that nothing is left behind
	std::string FindProblem(const Scene& scene, std::string_view name, const SceneLoadContext& context, const SceneObjects::Options& options)
	{
		const Registry& registry = scene.GetRegistry();
		const bool isFull = (name == "Point light" && registry.Count<PointLightComponent>() >= SceneLimits::maxPointLights)
			|| (name == "Spot light" && registry.Count<SpotLightComponent>() >= SceneLimits::maxSpotLights)
			|| (name == "Directional light" && registry.Count<DirectionalLightComponent>() >= SceneLimits::maxDirectionalLights);

		if (isFull)
			return "The scene has as many lights of this type as it supports";

		if (name == "Trigger box" && context.physics == nullptr)
			return "A trigger box needs a physics world";

		if (name == "Reverb volume" && context.audio == nullptr)
			return "A reverb volume needs an audio system";

		if ((name == "Model" || name == "Prefab") && options.asset.empty())
			return std::format("{} needs an asset", name);

		return {};
	}

	// the imported one, or the file itself for one which was made just now
	std::shared_ptr<Prefab> GetPrefab(const std::string& path, const SceneLoadContext& context)
	{
		try
		{
			return Prefab::GetShared(path, context.assets);
		}
		catch (const ErrorHandler::InternalException&)
		{
			if (!std::filesystem::exists(path))
				throw;
		}

		return Prefab::LoadFromFile(path, context.assets);
	}

	SceneObjects::Result Make(Scene& scene, std::string_view name, const SceneLoadContext& context, const SceneObjects::Options& options)
	{
		Registry& registry = scene.GetRegistry();
		const XMFLOAT3 position = options.position;

		if (name == "Box")
			return { CreateShape(scene, name, PrimitiveType::Box, context, position) };

		if (name == "Sphere")
			return { CreateShape(scene, name, PrimitiveType::Sphere, context, position) };

		if (name == "Capsule")
			return { CreateShape(scene, name, PrimitiveType::Capsule, context, position) };

		if (name == "Pyramid")
			return { CreateShape(scene, name, PrimitiveType::Pyramid, context, position) };

		if (name == "Plane")
			return { CreateShape(scene, name, PrimitiveType::Plane, context, position) };

		if (name == "Camera")
		{
			if (context.graphics != nullptr)
				return { EntityFactory::CreateCamera(*context.graphics, scene, position) };

			return { EntityFactory::CreateCamera(scene, position) };
		}

		if (name == "Point light")
		{
			if (context.graphics != nullptr)
				return { EntityFactory::CreatePointLight(*context.graphics, scene, position) };

			return { EntityFactory::CreatePointLight(scene, position) };
		}

		if (name == "Spot light")
			return { EntityFactory::CreateSpotLight(scene, position, down) };

		// not straight down, so that sides are lit too
		if (name == "Directional light")
		{
			const Entity entity = EntityFactory::CreateDirectionalLight(scene, { XM_PIDIV4, XM_PIDIV4, 0.0f });
			registry.Get<TransformComponent>(entity).SetPosition(position);

			return { entity };
		}

		if (name == "Model")
		{
			const Entity root = ModelImporter::AddModelFromFile(context.graphics, options.asset.c_str(), 1.0f, scene);

			if (root.IsNull())
				return { {}, { std::format("The model {} gives no object", options.asset) } };

			registry.Get<TransformComponent>(root).SetPosition(position);

			return { root };
		}

		if (name == "Prefab")
		{
			PrefabPlacement placement;
			placement.position = position;

			PrefabInstance instance = GetPrefab(options.asset, context)->Instantiate(scene, context, placement);

			return { instance.root, std::move(instance.issues) };
		}

		const Entity entity = CreateAt(scene, name, position);

		if (name == "Decal")
		{
			TransformComponent& transform = registry.Get<TransformComponent>(entity);
			transform.SetEulerRotation(down);
			registry.Add<DecalComponent>(entity).material = std::make_shared<DecalMaterial>();
		}
		else if (name == "UI screen")
			registry.Add<UiDocumentComponent>(entity); // without a document, which is chosen in the inspector
		else if (name == "Water")
			registry.Add<WaterComponent>(entity);
		else if (name == "Particle effect")
			scene.AddParticleEffect(entity, CreateParticleDescription());
		else if (name == "Sound")
			registry.Add<AudioSourceComponent>(entity); // without a clip, which is chosen in the inspector
		else if (name == "Reverb volume")
			scene.AddAudioReverbVolume(entity, *context.audio);
		else if (name == "Trigger box")
		{
			PhysicsBodyDescription description;
			description.shape = std::make_shared<PhysicsBoxShape>(XMFLOAT3(0.5f, 0.5f, 0.5f));
			description.motionType = PhysicsMotionType::Static;
			description.isTrigger = true;

			scene.AddPhysicsBody(entity, *context.physics, std::move(description));
		}

		return { entity };
	}
}

std::span<const SceneObjects::Entry> SceneObjects::GetEntries()
{
	return entries;
}

SceneObjects::Result SceneObjects::Create(Scene& scene, std::string_view name, const SceneLoadContext& context, const Options& options)
{
	THROW_INTERNAL_ERROR_IF("There is no such object to make", !std::ranges::contains(entries, name, &Entry::name));

	if (std::string problem = FindProblem(scene, name, context, options); !problem.empty())
		return { {}, { std::move(problem) } };

	// such as assets which are gone
	try
	{
		return Make(scene, name, context, options);
	}
	catch (const ErrorHandler::InternalException& exception)
	{
		return { {}, { exception.GetErrorString() } };
	}
	catch (const ErrorHandler::Exception& exception)
	{
		return { {}, { exception.what() } };
	}
}

std::string SceneObjects::AddDefaultMaterial(Scene& scene, Graphics* graphics)
{
	const std::string name = "Default";

	MaterialData data;

	if (const auto found = scene.GetMaterialData().find(name); found != scene.GetMaterialData().end())
		data = found->second;
	else
	{
		data.properties.albedo = { 0.6f, 0.6f, 0.6f };
		data.properties.roughness = 0.7f;
		data.properties.reflective = { 0.04f, 0.04f, 0.04f };
	}

	if (graphics == nullptr)
		scene.AddMaterialData(name, std::move(data));
	else if (!scene.HasMaterial(name))
		scene.AddMaterial(name, std::make_shared<Material>(*graphics, data.filePath, data.properties, data.isSkinned));

	return name;
}
