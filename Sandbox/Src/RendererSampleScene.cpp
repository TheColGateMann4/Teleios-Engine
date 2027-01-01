#include "RendererSampleApplication.h"

#include "Scene/EntityFactory.h"
#include "Scene/Material.h"
#include "Scene/MeshGeometry.h"
#include "Scene/SurfaceShader.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/InstancePropertiesComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <cmath>

// the scene of the renderer sample, the rest is in RendererSampleApplication.cpp

namespace
{
	constexpr const char* characterModel = "Assets/Models/glTF/CesiumMan/glTF/CesiumMan.gltf";

	// a flat grid in XZ which faces +Y, so that a surface shader has vertices to move. The basic shapes of the engine
	// have no such plane with more than four
	std::shared_ptr<const MeshGeometry> BuildSheet(DirectX::XMFLOAT2 size, unsigned int columns, unsigned int rows)
	{
		MeshGeometryDescription description;

		for (unsigned int row = 0; row <= rows; row++)
			for (unsigned int column = 0; column <= columns; column++)
			{
				const float u = static_cast<float>(column) / static_cast<float>(columns);
				const float w = static_cast<float>(row) / static_cast<float>(rows);

				MeshVertex vertex;
				vertex.position = { (u - 0.5f) * size.x, 0.0f, (w - 0.5f) * size.y };
				vertex.textureCoords = { u, 1.0f - w };
				vertex.normal = { 0.0f, 1.0f, 0.0f };
				vertex.tangent = { 1.0f, 0.0f, 0.0f };
				vertex.bitangent = { 0.0f, 0.0f, -1.0f };
				description.vertices.push_back(vertex);
			}

		// clockwise seen from above
		for (unsigned int row = 0; row < rows; row++)
			for (unsigned int column = 0; column < columns; column++)
			{
				const std::uint32_t first = row * (columns + 1) + column;
				const std::uint32_t next = first + columns + 1;

				description.indices.insert(description.indices.end(), { first, next, next + 1, first, next + 1, first + 1 });
			}

		return MeshGeometry::Create(std::move(description));
	}

	// a color of the rainbow, t from 0 to 1 goes once around
	DirectX::XMFLOAT4 Rainbow(float t)
	{
		const auto channel = [t](float offset) { return 0.5f + 0.45f * std::cos(DirectX::XM_2PI * (t + offset)); };

		return { channel(0.0f), channel(0.67f), channel(0.33f), 1.0f };
	}

	// a tube around a closed curve. curve(angle) is a point of it, radius(u, v) its thickness there, both angles
	template <class Curve, class Radius>
	std::shared_ptr<const MeshGeometry> BuildTube(const Curve& curve, const Radius& radius)
	{
		using namespace DirectX;

		constexpr unsigned int along = 160;
		constexpr unsigned int around = 28;

		MeshGeometryDescription description;

		for (unsigned int i = 0; i < along; i++)
		{
			const float u = XM_2PI * static_cast<float>(i) / along;
			const XMVECTOR center = curve(u);
			const XMVECTOR ahead = curve(u + 0.01f);
			const XMVECTOR tangent = XMVector3Normalize(ahead - center);
			const XMVECTOR side = XMVector3Normalize(XMVector3Cross(tangent, ahead + center));
			const XMVECTOR out = XMVector3Cross(side, tangent);
			const XMVECTOR other = XMVector3Cross(tangent, out);

			for (unsigned int j = 0; j < around; j++)
			{
				const float v = XM_2PI * static_cast<float>(j) / around;

				MeshVertex vertex; // normals and tangents are computed
				XMStoreFloat3(&vertex.position, center + (out * std::cos(v) + other * std::sin(v)) * radius(u, v));
				vertex.textureCoords = { u / XM_2PI, v / XM_2PI };
				description.vertices.push_back(vertex);
				description.colors.push_back(Rainbow(u / XM_2PI));
			}
		}

		// both directions are closed, clockwise seen from outside
		for (unsigned int i = 0; i < along; i++)
			for (unsigned int j = 0; j < around; j++)
			{
				const std::uint32_t first = i * around + j;
				const std::uint32_t across = i * around + (j + 1) % around;
				const std::uint32_t next = (i + 1) % along * around + j;
				const std::uint32_t nextAcross = (i + 1) % along * around + (j + 1) % around;

				description.indices.insert(description.indices.end(), { first, across, nextAcross, first, nextAcross, next });
			}

		return MeshGeometry::Create(std::move(description));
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

	{
		SurfaceShaderDescription description;
		description.name = "Paint";
		description.usesVertexColor = true;
		description.usesTime = false;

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
	AddSurfaceMaterial("rendererPaint", "Paint");

	// of the instances. Their own amount comes on top, see AnimateInstances
	{
		const std::shared_ptr<Material> bead = AddSurfaceMaterial("rendererBead", "Dissolve", { 0.85f, 0.85f, 0.85f });
		bead->SetParameter("amount", 0.3f);
		bead->SetParameter("scale", 16.0f);
	}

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

	const Entity flag = EntityFactory::CreateMesh(graphics, scene, "rendererFlag", BuildSheet(size, 48, 24),
		{ pole + size.x * 0.5f, poleHeight - size.y * 0.5f - 0.05f, 0.0f }, EntityFactory::noRotation, "Flag");

	scene.GetRegistry().Get<TransformComponent>(flag).SetEulerRotation({ -DirectX::XM_PIDIV2, 0.0f, 0.0f }); // stands up and faces -z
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

void RendererSampleApplication::CreateMeshStation()
{
	using namespace DirectX;

	constexpr float ring = 0.6f;
	const auto circle = [](float u) { return XMVectorSet(ring * std::cos(u), 0.0f, ring * std::sin(u), 0.0f); };

	// a torus knot
	m_shapes.push_back(BuildTube([](float u)
		{
			const float distance = 0.55f + 0.22f * std::cos(3.0f * u);

			return XMVectorSet(distance * std::cos(2.0f * u), 0.22f * std::sin(3.0f * u), distance * std::sin(2.0f * u), 0.0f);
		}, [](float, float) { return 0.13f; }));

	// a twisted star
	m_shapes.push_back(BuildTube(circle, [](float u, float v) { return 0.22f * (1.0f + 0.4f * std::cos(5.0f * v + 5.0f * u)); }));

	// beads
	m_shapes.push_back(BuildTube(circle, [](float u, float) { return 0.07f + 0.18f * std::abs(std::sin(4.0f * u)); }));

	EntityFactory::CreateCube(graphics, scene, "rendererPlinth", { 0.8f, 1.7f, 0.8f }, { -5.5f, 0.85f, 4.0f }, EntityFactory::noRotation, "Column");

	m_shape = EntityFactory::CreateMesh(graphics, scene, "rendererPaint", m_shapes.front(), { -5.5f, 2.65f, 4.0f }, EntityFactory::noRotation, "Made mesh");
}

void RendererSampleApplication::AnimateMeshStation(float deltaTime)
{
	m_shapeTime += deltaTime;

	// swings in front of the viewer, who looks at the ring from the front
	scene.GetRegistry().Get<TransformComponent>(m_shape).SetEulerRotation(
		{ -DirectX::XM_PIDIV2 + 0.25f * std::sin(m_time * 0.9f), 0.6f * std::sin(m_time * 0.5f), 0.0f });

	if (m_shapeTime < 4.0f)
		return;

	m_shapeTime = 0.0f;
	m_shapeIndex = (m_shapeIndex + 1) % m_shapes.size();

	EntityFactory::SetMesh(graphics, scene, m_shape, m_shapes[m_shapeIndex]);
}

// one material and one shape, so they are drawn as instances of one draw
void RendererSampleApplication::CreateInstanceStation()
{
	constexpr unsigned int columns = 10;
	constexpr unsigned int rows = 3;
	constexpr float distance = 0.56f;
	constexpr float width = distance * (columns - 1);

	for (const float side : { -0.5f, 0.5f })
		EntityFactory::CreateCube(graphics, scene, "rendererDark", { 0.1f, 3.4f, 0.1f }, { side * (width + 0.6f), 1.7f, 4.0f }, EntityFactory::noRotation, "Rack post");

	for (unsigned int row = 0; row < rows; row++)
	{
		const float height = 2.25f + 0.55f * static_cast<float>(row);

		EntityFactory::CreateCube(graphics, scene, "rendererDark", { width + 0.6f, 0.05f, 0.1f }, { 0.0f, height - 0.23f, 4.0f }, EntityFactory::noRotation, "Rack shelf");

		for (unsigned int column = 0; column < columns; column++)
		{
			const Entity bead = EntityFactory::CreateSphere(graphics, scene, "rendererBead", 0.38f,
				{ static_cast<float>(column) * distance - width * 0.5f, height, 4.0f }, EntityFactory::noRotation, "Bead");

			scene.GetRegistry().Add<InstancePropertiesComponent>(bead);
			m_instances.push_back(bead);
		}
	}
}

void RendererSampleApplication::AnimateInstances()
{
	for (size_t i = 0; i < m_instances.size(); i++)
	{
		InstancePropertiesComponent& properties = scene.GetRegistry().Get<InstancePropertiesComponent>(m_instances[i]);
		const float place = static_cast<float>(i) / static_cast<float>(m_instances.size());

		properties.tint = Rainbow(place * 3.0f - m_time * 0.08f);
		// on the amount of the material: from whole to half gone, as a wave over the rack
		properties.data.x = (std::max)(-0.3f, 0.5f * std::sin(m_time * 1.1f - place * 14.0f) - 0.1f);
	}
}
