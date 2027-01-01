#include "Graphics/Core/ShaderCompiler.h"
#include "Scene/Material.h"
#include "Scene/SurfaceShader.h"
#include "Scene/Components/MeshComponent.h"
#include "Scene/Components/TransformComponent.h"
#include "Scene/Systems/MeshSystem.h"
#include "Ecs/Registry.h"
#include "Error/ErrorHandler.h"
#include "System/ContentPaths.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <process.h>

namespace
{
	// the engine's shaders and those of the sample, with a cache of its own
	struct SampleShaderFolders
	{
		const std::string shaderFolder = ContentPaths::GetShaderFolder();
		const std::string cacheFolder = ContentPaths::GetShaderCacheFolder();
		std::filesystem::path cache = std::filesystem::temp_directory_path() / std::format("TeleiosSurfaceShaders-{}", _getpid());

		SampleShaderFolders()
		{
			ContentPaths::SetShaderFolder("../../Src/Shaders/");
			ContentPaths::AddShaderFolder("../../Sandbox/Shaders/");
			ContentPaths::SetShaderCacheFolder(cache.string());
		}

		~SampleShaderFolders()
		{
			ContentPaths::ClearShaderFolders();
			ContentPaths::SetShaderFolder(shaderFolder);
			ContentPaths::SetShaderCacheFolder(cacheFolder);

			std::error_code error;
			std::filesystem::remove_all(cache, error);
		}
	};

	const SurfaceShader& GetWave()
	{
		static const SurfaceShader& shader = []() -> const SurfaceShader&
			{
				SurfaceShaderDescription description;
				description.name = "TestWave";
				description.file = "Surface_Wave.hlsli";
				description.movesVertices = true;
				description.parameters =
				{
					{ "color", SurfaceParameterType::Float4, { 0.1f, 0.3f, 0.8f, 1.0f } },
					{ "amplitude", SurfaceParameterType::Float, { 0.2f } },
					{ "frequency", SurfaceParameterType::Float, { 2.0f } },
					{ "speed", SurfaceParameterType::Float, { 2.0f } },
					{ "roughness", SurfaceParameterType::Float, { 0.4f } }
				};
				description.textures = { { "pattern", "Assets/Images/brickwall.jpg" } };

				return SurfaceShaders::Register(std::move(description));
			}();

		return shader;
	}

	const SurfaceShader& GetDissolve()
	{
		static const SurfaceShader& shader = []() -> const SurfaceShader&
			{
				SurfaceShaderDescription description;
				description.name = "TestDissolve";
				description.file = "Surface_Dissolve.hlsli";
				description.clips = true;
				description.emissive = true;
				description.usesTime = false;
				description.parameters =
				{
					{ "glow", SurfaceParameterType::Float3, { 4.0f, 1.0f, 0.2f } },
					{ "glowStrength", SurfaceParameterType::Float, { 1.0f } },
					{ "scale", SurfaceParameterType::Float, { 8.0f } },
					{ "amount", SurfaceParameterType::Float, { 0.3f } }
				};

				return SurfaceShaders::Register(std::move(description));
			}();

		return shader;
	}

	void CheckCompiles(const wchar_t* name, ShaderType type, const std::vector<ShaderMacro>& macros)
	{
		std::vector<DxcDefine> defines;

		for (const ShaderMacro& macro : macros)
			defines.push_back({ macro.macro, macro.val });

		try
		{
			CHECK_FALSE(ShaderCompiler::Compile(std::wstring(name) + L".hlsl", type, defines).bytecode.empty());
		}
		catch (ErrorHandler::Exception& exception)
		{
			FAIL_CHECK(exception.what());
		}
		catch (ErrorHandler::InternalException& exception)
		{
			FAIL_CHECK(exception.GetErrorString());
		}
	}

	// reads a texture while moving the vertices, and their colours
	constexpr const char* vertexSamplingFile = R"(#define SURFACE_HAS_VERTEX
void MoveVertex(SurfaceVertexInput input, inout SurfaceVertex vertex)
{
    vertex.position += vertex.normal * SampleSurfaceTexture(height, input.textureCoords).r * input.color.a;
}
void ShadeSurface(SurfaceInput input, inout SurfaceOutput surface)
{
    surface.diffuse = SampleSurfaceTexture(height, input.textureCoords).rgb * input.color.rgb;
}
)";

	const SurfaceShader& GetVertexSampling()
	{
		static const SurfaceShader& shader = []() -> const SurfaceShader&
			{
				SurfaceShaderDescription description;
				description.name = "TestVertexSampling";
				description.movesVertices = true;
				description.usesVertexColor = true;
				description.textures = { { "height", "Assets/Images/brickwall.jpg", TextureType::texture_roughness } };

				return SurfaceShaders::Register(std::move(description));
			}();

		return shader;
	}

	// every shader which materials and meshes make of these properties
	void CheckVariants(const MaterialProperties::MaterialProperties& properties, bool isSkinned, bool isViewModel)
	{
		const MaterialResources resources = Material::GetResources("", properties, isSkinned, isViewModel);

		for (const MaterialResources::Shader& shader : resources.shaders)
			CheckCompiles(shader.name, shader.type, shader.macros);

		if (!resources.surface)
			return;

		const SurfaceShader* surface = SurfaceShaders::Find(properties.surface.shader);
		REQUIRE(surface != nullptr);

		if (!properties.isTransparent && !isViewModel)
		{
			CheckCompiles(L"VS", ShaderType::VertexShader, resources.surface->depthVertex);

			if (surface->GetDescription().clips)
				CheckCompiles(L"PS_GBuffer", ShaderType::PixelShader, resources.surface->depthPixel);

			CheckCompiles(L"PS_GBuffer", ShaderType::PixelShader, resources.surface->emissivePixel);
		}

		CheckCompiles(L"VS", ShaderType::VertexShader, resources.surface->velocityVertex);
	}

	MaterialProperties::MaterialProperties Colored(const std::string& surface)
	{
		MaterialProperties::MaterialProperties properties = Material::DescribeColored({ 0.5f, 0.5f, 0.5f }, 0.5f, 0.0f).properties;
		properties.surface.shader = surface;

		return properties;
	}
}

TEST_SUITE("SurfaceShaders")
{
	TEST_CASE("Materials without a surface shader get no macros of one")
	{
		const MaterialResources resources = Material::GetResources("", Colored(""));

		CHECK_FALSE(resources.surface.has_value());

		for (const MaterialResources::Shader& shader : resources.shaders)
			for (const ShaderMacro& macro : shader.macros)
				CHECK(std::wstring_view(macro.macro).find(L"SURFACE") == std::wstring_view::npos);
	}

	TEST_CASE("Names have to be identifiers and are registered once")
	{
		GetWave();

		SurfaceShaderDescription description;
		description.name = "TestWave";
		CHECK_THROWS(SurfaceShaders::Register(description));

		description.name = "not a name";
		CHECK_THROWS(SurfaceShaders::Register(description));

		description.name = "TestTwice";
		description.parameters = { { "value" }, { "value" } };
		CHECK_THROWS(SurfaceShaders::Register(description));

		CHECK(SurfaceShaders::Find("TestTwice") == nullptr);
	}

	TEST_CASE("All variants of the sample's shaders and the standard surface compile")
	{
		const SampleShaderFolders folders;

		// a folder of this test, beside the cache
		std::filesystem::create_directories(folders.cache / "shaders");
		std::ofstream(folders.cache / "shaders" / "Surface_TestVertexSampling.hlsli") << vertexSamplingFile;
		ContentPaths::AddShaderFolder((folders.cache / "shaders").string());

		for (const std::string name : { std::string(), GetWave().GetDescription().name, GetDissolve().GetDescription().name, GetVertexSampling().GetDescription().name })
		{
			CAPTURE(name);

			MaterialProperties::MaterialProperties properties = Colored(name);

			CheckVariants(properties, false, false);
			CheckVariants(properties, true, false);
			CheckVariants(properties, false, true);

			properties.isTransparent = true;
			CheckVariants(properties, false, false);
			properties.isTransparent = false;

			MaterialProperties::MaterialProperties textured = Material::DescribeTextured("albedo.png", 0.5f, 0.0f).properties;
			textured.hasNormalMap = true;
			textured.normalMapPath = "normal.png";
			textured.surface.shader = name;

			CheckVariants(textured, false, false);
			CheckVariants(textured, true, false);

			// lit in one pass, where the textures of the surface and those of the lights meet
			CheckVariants(textured, false, true);
			textured.isTransparent = true;
			CheckVariants(textured, false, false);
			textured.isTransparent = false;

			textured.materialWorkflow = MaterialProperties::MaterialWorkflow::specularGlossiness;
			textured.hasSpecularMap = true;
			CheckVariants(textured, false, false);
		}
	}

	TEST_CASE("Bounds of moved vertices are padded, also when animation replaces the box")
	{
		Registry registry;
		const Entity entity = registry.Create();

		registry.Add<TransformComponent>(entity);
		registry.Add<SurfaceShapeComponent>(entity).boundsPadding = 0.5f;

		MeshComponent& mesh = registry.Add<MeshComponent>(entity);
		mesh.initialized = true;
		mesh.sceneIndex = 0;

		std::vector<DirectX::XMMATRIX> transforms;
		std::vector<BoundingBox> bounds;
		std::vector<unsigned int> changed;
		std::vector<unsigned int> casters;

		for (const float size : { 1.0f, 2.0f })
		{
			mesh.boundingBox = BoundingBox({ -size, -size, -size }, { size, size, size });
			mesh.boundingBoxChanged = true;

			MeshSystem::CollectChanges(registry, { entity }, 1, transforms, bounds, changed, casters);

			CHECK(bounds[0].min.x == doctest::Approx(-size - 0.5f));
			CHECK(bounds[0].max.y == doctest::Approx(size + 0.5f));
			// the box of the mesh itself stays
			CHECK(mesh.boundingBox.max.y == size);
		}
	}
}
