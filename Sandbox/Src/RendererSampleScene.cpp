#include "RendererSampleApplication.h"

#include "Graphics/Data/DynamicVertex.h"
#include "Graphics/Core/OcclusionPrimitives.h"
#include "Graphics/RenderGraph/Steps/RenderGraphicsGeometryStep.h"
#include "Includes/BindablesInclude.h"
#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/RenderTechnique.h"
#include "Scene/SurfaceShader.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/TransformComponent.h"

// the scene of the renderer sample, the rest is in RendererSampleApplication.cpp

namespace
{
	constexpr const char* characterModel = "Assets/Models/glTF/CesiumMan/glTF/CesiumMan.gltf";

	// a flat grid in XZ which faces +Y, so that a surface shader has vertices to move. The basic shapes of the engine
	// have no such plane with more than four
	Mesh BuildSheet(Graphics& graphics, Entity entity, const std::string& name, DirectX::XMFLOAT2 size, unsigned int columns, unsigned int rows)
	{
		DynamicVertex::DynamicVertexLayout layout;
		layout.AddElement<DynamicVertex::ElementType::Position>();
		layout.AddElement<DynamicVertex::ElementType::TextureCoords>();
		layout.AddElement<DynamicVertex::ElementType::Normal>();
		layout.AddElement<DynamicVertex::ElementType::Tangent>();
		layout.AddElement<DynamicVertex::ElementType::Bitangent>();

		DynamicVertex::DynamicVertexLayout positionLayout;
		positionLayout.AddElement<DynamicVertex::ElementType::Position>();

		const unsigned int count = (columns + 1) * (rows + 1);
		DynamicVertex::DynamicVertex vertices(layout, count);
		DynamicVertex::DynamicVertex positions(positionLayout, count);
		BoundingBox boundingBox;

		for (unsigned int row = 0; row <= rows; row++)
			for (unsigned int column = 0; column <= columns; column++)
			{
				const float u = static_cast<float>(column) / static_cast<float>(columns);
				const float w = static_cast<float>(row) / static_cast<float>(rows);
				const DirectX::XMFLOAT3 position = { (u - 0.5f) * size.x, 0.0f, (w - 0.5f) * size.y };

				vertices.EmplaceBack();
				vertices.Back().GetPropety<DynamicVertex::ElementType::Position>() = position;
				vertices.Back().GetPropety<DynamicVertex::ElementType::TextureCoords>() = { u, 1.0f - w };
				vertices.Back().GetPropety<DynamicVertex::ElementType::Normal>() = { 0.0f, 1.0f, 0.0f };
				vertices.Back().GetPropety<DynamicVertex::ElementType::Tangent>() = { 1.0f, 0.0f, 0.0f };
				vertices.Back().GetPropety<DynamicVertex::ElementType::Bitangent>() = { 0.0f, 0.0f, -1.0f };

				positions.EmplaceBack();
				positions.Back().GetPropety<DynamicVertex::ElementType::Position>() = position;

				boundingBox.Add(BoundingBox(position, position));
			}

		std::vector<unsigned int> indices;

		// clockwise seen from above
		for (unsigned int row = 0; row < rows; row++)
			for (unsigned int column = 0; column < columns; column++)
			{
				const unsigned int first = row * (columns + 1) + column;
				const unsigned int next = first + columns + 1;

				indices.insert(indices.end(), { first, next, next + 1, first, next + 1, first + 1 });
			}

		RenderGraphicsGeometryStep step(entity);
		step.SetAttributeBufferEntry(VertexBufferEntry::GetResource(graphics, name + "#AttributeBuffer", vertices));
		step.AddBindable(InputLayout::GetResource(graphics, layout));
		step.SetPositionBufferEntry(VertexBufferEntry::GetResource(graphics, name + "#PositionBuffer", positions));
		step.SetIndexBufferEntry(IndexBufferEntry::GetResource(graphics, name + "#IndexBuffer", std::move(indices)));
		step.SetBoundingBox(boundingBox);
		step.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));

		RenderTechnique technique(RenderJob::JobType::GBuffer);
		technique.AddStep(std::move(step));

		Mesh mesh;
		mesh.AddTechnique(std::move(technique));

		return mesh;
	}
}

void RendererSampleApplication::RegisterSurfaceShaders()
{
	{
		SurfaceShaderDescription description;
		description.name = "Flag";
		description.movesVertices = true;
		description.twoSided = true;
		description.boundsPadding = 0.35f;
		description.parameters =
		{
			{ "color", SurfaceParameterType::Float3, { 0.02f, 0.38f, 0.4f } },
			{ "stripeColor", SurfaceParameterType::Float3, { 0.86f, 0.68f, 0.4f } },
			{ "amplitude", SurfaceParameterType::Float, { 0.2f } },
			{ "frequency", SurfaceParameterType::Float, { 4.0f } },
			{ "speed", SurfaceParameterType::Float, { 4.0f } }
		};
		description.textures = { { "cloth", "Assets/Images/brickwall.jpg" } };

		SurfaceShaders::Register(std::move(description));
	}

	{
		SurfaceShaderDescription description;
		description.name = "Dissolve";
		description.clips = true;
		description.emissive = true;
		description.twoSided = true; // one looks into it through the holes
		description.usesTime = false;
		description.parameters =
		{
			{ "glow", SurfaceParameterType::Float3, { 4.0f, 1.2f, 0.2f } },
			{ "glowStrength", SurfaceParameterType::Float, { 1.0f } },
			{ "scale", SurfaceParameterType::Float, { 11.0f } },
			{ "amount", SurfaceParameterType::Float, { 0.3f } }
		};

		SurfaceShaders::Register(std::move(description));
	}

	{
		SurfaceShaderDescription description;
		description.name = "Core";
		description.movesVertices = true;
		description.emissive = true;
		description.boundsPadding = 0.2f;
		description.parameters =
		{
			{ "glow", SurfaceParameterType::Float3, { 5.0f, 1.4f, 0.25f } },
			{ "glowStrength", SurfaceParameterType::Float, { 1.0f } },
			{ "scale", SurfaceParameterType::Float, { 5.0f } },
			{ "amplitude", SurfaceParameterType::Float, { 0.09f } },
			{ "speed", SurfaceParameterType::Float, { 1.2f } }
		};

		SurfaceShaders::Register(std::move(description));
	}

	{
		SurfaceShaderDescription description;
		description.name = "Shield";
		description.twoSided = true;
		description.emissive = true;
		description.parameters =
		{
			{ "color", SurfaceParameterType::Float3, { 0.15f, 0.55f, 1.0f } },
			{ "glowStrength", SurfaceParameterType::Float, { 1.0f } },
			{ "density", SurfaceParameterType::Float, { 5.0f } },
			{ "speed", SurfaceParameterType::Float, { 0.5f } }
		};

		SurfaceShaders::Register(std::move(description));
	}

	{
		SurfaceShaderDescription description;
		description.name = "Scan";
		description.emissive = true;
		description.parameters =
		{
			{ "color", SurfaceParameterType::Float3, { 0.1f, 1.0f, 0.55f } },
			{ "glowStrength", SurfaceParameterType::Float, { 2.5f } },
			{ "density", SurfaceParameterType::Float, { 2.0f } },
			{ "speed", SurfaceParameterType::Float, { 0.5f } }
		};

		SurfaceShaders::Register(std::move(description));
	}
}

std::shared_ptr<Material> RendererSampleApplication::AddSurfaceMaterial(const std::string& name, const std::string& shader, DirectX::XMFLOAT3 color, float opacity)
{
	MaterialData data = Material::DescribeColored(color, 0.6f, 0.0f, opacity);
	data.properties.surface.shader = shader;

	auto material = std::make_shared<Material>(graphics, data.filePath, data.properties);
	scene.AddMaterial(name, material);

	return material;
}

void RendererSampleApplication::CreateMaterials()
{
	const auto add = [&](const char* name, DirectX::XMFLOAT3 color, float roughness, float metalness)
		{
			scene.AddMaterial(name, Material::CreateColored(graphics, color, roughness, metalness));
		};

	add("rendererFloor", { 0.46f, 0.47f, 0.5f }, 0.8f, 0.0f);
	add("rendererStone", { 0.6f, 0.55f, 0.47f }, 0.85f, 0.0f);
	add("rendererDark", { 0.12f, 0.13f, 0.16f }, 0.5f, 0.0f);
	add("rendererPlinth", { 0.27f, 0.29f, 0.36f }, 0.55f, 0.0f);
	add("rendererBrass", { 0.9f, 0.62f, 0.25f }, 0.3f, 1.0f);
	add("rendererSteel", { 0.6f, 0.63f, 0.68f }, 0.35f, 1.0f);

	m_flag = AddSurfaceMaterial("rendererFlag", "Flag");
	m_dissolve = AddSurfaceMaterial("rendererDissolve", "Dissolve", { 0.15f, 0.35f, 0.75f });
	m_core = AddSurfaceMaterial("rendererCore", "Core");
	AddSurfaceMaterial("rendererShield", "Shield", { 0.1f, 0.3f, 0.6f }, 0.35f);

	// the same shader, as small as the view model is
	{
		const std::shared_ptr<Material> orb = AddSurfaceMaterial("rendererOrb", "Core");
		orb->SetParameter("scale", 70.0f);
		orb->SetParameter("amplitude", 0.005f);
		orb->SetParameter("glow", DirectX::XMFLOAT3{ 0.3f, 2.5f, 5.0f });
	}
}

void RendererSampleApplication::CreateEnvironment()
{
	{
		PostProcessSettings& postProcess = scene.GetPostProcess();
		postProcess.toneMapping = ToneMapping::Neutral;
		postProcess.ambientOcclusion.enabled = true;
		postProcess.bloom.enabled = true;
		postProcess.bloom.intensity = 0.08f;

		SceneEnvironment& environment = scene.GetEnvironment();
		environment.ambientSky = { 0.34f, 0.4f, 0.52f };
		environment.ambientGround = { 0.2f, 0.17f, 0.14f };
		environment.sky.mode = SkyMode::Gradient;
		environment.sky.zenith = { 0.14f, 0.25f, 0.5f };
		environment.sky.horizon = { 0.55f, 0.62f, 0.72f };
		environment.sky.ground = { 0.22f, 0.2f, 0.18f };
	}

	EntityFactory::CreateDirectionalLight(scene, { 0.85f, 0.55f, 0.0f }, { 4.4f, 4.15f, 3.75f });

	// of the glow of the core. In front of it, inside it would be in its own shadow
	EntityFactory::CreatePointLight(scene, { 0.0f, 1.0f, -1.5f }, { 2.4f, 0.9f, 0.3f });

	EntityFactory::CreateCube(graphics, scene, "rendererFloor", { 40.0f, 1.0f, 30.0f }, { 0.0f, -0.5f, 5.0f }, EntityFactory::noRotation, "Floor");

	// a wall behind, for the shadows and the outlines to fall on
	EntityFactory::CreateCube(graphics, scene, "rendererStone", { 22.0f, 1.0f, 0.4f }, { 0.0f, 0.5f, 7.5f }, EntityFactory::noRotation, "Wall");

	for (int i = 0; i < 6; i++)
		EntityFactory::CreateCube(graphics, scene, "rendererStone", { 0.6f, 3.2f, 0.6f }, { -11.0f + 4.4f * static_cast<float>(i), 1.6f, 7.5f },
			EntityFactory::noRotation, "Pillar");
}

Entity RendererSampleApplication::CreatePedestal(float x, const std::string& material)
{
	return EntityFactory::CreateCube(graphics, scene, material, { 1.7f, 0.25f, 1.7f }, { x, 0.125f, 0.0f }, EntityFactory::noRotation, "Pedestal");
}

void RendererSampleApplication::CreateFlagStation(float x)
{
	constexpr DirectX::XMFLOAT2 size = { 2.1f, 1.4f };
	constexpr float poleHeight = 3.1f;

	CreatePedestal(x, "rendererPlinth");

	const float pole = x - 0.65f; // on the pedestal

	EntityFactory::CreateCube(graphics, scene, "rendererSteel", { 0.09f, poleHeight, 0.09f }, { pole, poleHeight * 0.5f, 0.0f }, EntityFactory::noRotation, "Pole");
	EntityFactory::CreateSphere(graphics, scene, "rendererBrass", 0.18f, { pole, poleHeight + 0.06f, 0.0f }, EntityFactory::noRotation, "Pole top");

	const Entity flag = scene.CreateEntity("Flag");
	Registry& registry = scene.GetRegistry();

	TransformComponent& transform = registry.Get<TransformComponent>(flag);
	transform.SetPosition({ pole + size.x * 0.5f, poleHeight - size.y * 0.5f - 0.05f, 0.0f });
	transform.SetEulerRotation({ -DirectX::XM_PIDIV2, 0.0f, 0.0f }); // stands up and faces -z

	registry.Add<MaterialComponent>(flag).materials = { "rendererFlag" };

	MeshComponent mesh;
	mesh.meshes.push_back(BuildSheet(graphics, flag, "RendererSampleFlag", size, 48, 24));
	registry.Add<MeshComponent>(flag, std::move(mesh));
}

void RendererSampleApplication::CreateDissolveStation(float x)
{
	CreatePedestal(x, "rendererPlinth");

	EntityFactory::CreateSphere(graphics, scene, "rendererDissolve", 1.6f, { x, 1.25f, 0.0f }, EntityFactory::noRotation, "Dissolving ball");
}

void RendererSampleApplication::CreateCoreStation(float x)
{
	CreatePedestal(x, "rendererBrass");

	EntityFactory::CreateSphere(graphics, scene, "rendererCore", 1.3f, { x, 1.45f, 0.0f }, EntityFactory::noRotation, "Core");

	for (const float side : { -0.72f, 0.72f })
		EntityFactory::CreatePyramid(graphics, scene, "rendererSteel", { 0.22f, 0.9f, 0.22f }, { x + side, 0.7f, 0.0f }, EntityFactory::noRotation, "Prong");
}

void RendererSampleApplication::CreateShieldStation(float x)
{
	CreatePedestal(x, "rendererPlinth");

	m_shieldCube = EntityFactory::CreateCube(graphics, scene, "rendererBrass", { 0.7f, 0.7f, 0.7f }, { x, 1.25f, 0.0f }, EntityFactory::noRotation, "Shielded cube");

	EntityFactory::CreateSphere(graphics, scene, "rendererShield", 1.9f, { x, 1.25f, 0.0f }, EntityFactory::noRotation, "Shield");
}

void RendererSampleApplication::CreateCharacterStation(float x)
{
	CreatePedestal(x, "rendererPlinth");

	const Entity character = scene.AddModelFromFile(graphics, characterModel, 1.25f);
	Registry& registry = scene.GetRegistry();

	TransformComponent& transform = registry.Get<TransformComponent>(character);
	transform.SetPosition({ x, 0.25f, 0.0f });
	transform.SetEulerRotation({ 0.0f, DirectX::XM_PIDIV2 + 0.45f, 0.0f }); // half towards the viewer

	registry.Get<AnimatorComponent>(character).Play(0u);

	// the materials of the model, with the surface shader. Before the meshes are initialized, which keep theirs
	std::vector<Entity> entities = { character };

	for (size_t i = 0; i < entities.size(); i++)
	{
		const Entity entity = entities[i];

		if (const HierarchyComponent* hierarchy = registry.TryGet<HierarchyComponent>(entity))
			entities.insert(entities.end(), hierarchy->children.begin(), hierarchy->children.end());

		MaterialComponent* materials = registry.TryGet<MaterialComponent>(entity);

		if (materials == nullptr)
			continue;

		for (std::string& name : materials->materials)
		{
			const std::shared_ptr<Material> original = scene.GetMaterial(name);

			MaterialProperties::MaterialProperties properties = original->GetProperties();
			properties.surface.shader = "Scan";

			name += "#scan";

			if (!scene.HasMaterial(name))
				scene.AddMaterial(name, std::make_shared<Material>(graphics, original->GetFilePath(), properties, original->IsSkinned()), true);
		}
	}
}
