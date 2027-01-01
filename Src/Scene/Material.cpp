#include "Material.h"
#include "Includes/BindablesInclude.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Bindables/MaterialBindings.h"
#include "Graphics/Bindables/RenderTexture.h"
#include "Macros/ErrorMacros.h"

MaterialResources Material::GetResources(const std::string& filePath, const MaterialProperties::MaterialProperties& properties, bool isSkinned, bool isViewModel)
{
	MaterialResources resources;
	std::vector<ShaderMacro> shaderMacros;

	// the constant buffer layout depends on the workflow, so shaders need it even without any map
	if (properties.materialWorkflow == MaterialProperties::MaterialWorkflow::metalnessRoughness)
		shaderMacros.push_back({ L"METALNESS_PIPELINE" });
	else if (properties.materialWorkflow == MaterialProperties::MaterialWorkflow::specularGlossiness)
		shaderMacros.push_back({ L"SPECULAR_PIPELINE" });

	// textures
	if (properties.hasAnyMap)
	{
		if (properties.ignoreDiffseAlpha)
			shaderMacros.push_back({ L"IGNORE_DIFFUSE_ALPHA" });

		shaderMacros.push_back({ L"TEXTURE_ANY" });
		shaderMacros.push_back({ L"INPUT_TEXCCORDS" }); // since we are handling textures, we will need texcoords argument provided to our shaders


		if (properties.renderTexture)
			shaderMacros.push_back({ L"TEXTURE_DIFFUSE" });
		else if (properties.hasAlbedoMap)
		{
			resources.textures.push_back({ filePath + properties.albedoMapPath, TextureType::texture_albedo });
			shaderMacros.push_back({ L"TEXTURE_DIFFUSE" });
		}

		if (properties.hasNormalMap)
		{
			resources.textures.push_back({ filePath + properties.normalMapPath, TextureType::texture_normal });
			shaderMacros.push_back({ L"TEXTURE_NORMAL" });

			shaderMacros.push_back({ L"INPUT_TANGENT" });
			shaderMacros.push_back({ L"INPUT_BITANGENT" });
		}

		switch(properties.materialWorkflow)
		{
			case MaterialProperties::MaterialWorkflow::metalnessRoughness:
			{
				if (properties.roughnessMetalnessInOneTexture)
				{
					shaderMacros.push_back({ L"METALNESS_ROUGHNESS_ONE_TEXTURE" });
					resources.textures.push_back({ filePath + properties.specularMetalnessMapPath, TextureType::texture_metalness_roughness });
				}
				else
				{
					if (properties.hasMetalnessMap)
					{
						resources.textures.push_back({ filePath + properties.specularMetalnessMapPath, TextureType::texture_metalness });
						shaderMacros.push_back({ L"TEXTURE_METALNESS" });
					}

					if (properties.hasRoughnessMap)
					{
						resources.textures.push_back({ filePath + properties.glosinessRoughnessMapPath, TextureType::texture_roughness });
						shaderMacros.push_back({ L"TEXTURE_ROUGHNESS" });
					}
				}

				// reflectivity 5
				break;
			}
			case MaterialProperties::MaterialWorkflow::specularGlossiness:
			{
				if (properties.hasSpecularMap)
				{
					resources.textures.push_back({ filePath + properties.specularMetalnessMapPath, TextureType::texture_specular });
					shaderMacros.push_back({ L"TEXTURE_SPECULAR" });
				}

				if (properties.hasGlosinessMap)
				{
					resources.textures.push_back({ filePath + properties.glosinessRoughnessMapPath, TextureType::texture_glosiness });
					shaderMacros.push_back({ L"TEXTURE_GLOSINESS" });
				}

				break;
			}
		}

		if (properties.hasAmbientMap)
		{
			resources.textures.push_back({ filePath + properties.ambientMapPath, TextureType::texture_ambient });
			shaderMacros.push_back({ L"TEXTURE_AMBIENT" });
		}

		// opacity 7
	}

	shaderMacros.push_back({ L"INPUT_NORMAL" }); // model objects will always have normals since we will generate them with assimp if they do not

	const bool isForwardLit = properties.isTransparent || isViewModel;

	// transparent surfaces and view models are shaded at once, by the lights of the pass
	{
		std::vector<ShaderMacro> pixelMacros = shaderMacros;

		if (isForwardLit)
			pixelMacros.push_back({ L"FORWARD_LIT" });

		if (properties.isUnlit)
			pixelMacros.push_back({ L"UNLIT" });

		if (properties.isTextureMirrored)
			pixelMacros.push_back({ L"FLIP_TEXTURE_U" });

		resources.shaders.push_back({ L"PS_GBuffer", ShaderType::PixelShader, std::move(pixelMacros) });
	}

	if (isForwardLit)
		shaderMacros.push_back({ L"OUTPUT_CAMAERAPOS" });

	if (isSkinned)
		shaderMacros.push_back({ L"INPUT_SKINNING" });

	resources.shaders.push_back({ L"VS", ShaderType::VertexShader, std::move(shaderMacros) });

	return resources;
}

PreparedHandle Material::Prepare(Graphics& graphics, JobSystem& jobs, const std::string& filePath, const MaterialProperties::MaterialProperties& properties, bool isSkinned, bool isViewModel, JobPriority priority)
{
	MaterialResources resources = GetResources(filePath, properties, isSkinned, isViewModel);
	PreparedHandle handle;

	for (const MaterialResources::Texture& texture : resources.textures)
		handle.Add(Texture::Prepare(graphics, jobs, texture.path.c_str(), texture.type, TextureFlags::None, priority));

	for (MaterialResources::Shader& shader : resources.shaders)
		handle.Add(Shader::Prepare(graphics, jobs, shader.name, shader.type, std::move(shader.macros), priority));

	return handle;
}

Material::Material(Graphics& graphics, std::string filePath, MaterialProperties::MaterialProperties properties, bool isSkinned, bool isViewModel)
	:
	m_properties(properties),
	m_filePath(filePath),
	m_isSkinned(isSkinned)
{
	MaterialResources resources = GetResources(filePath, m_properties, isSkinned, isViewModel);

	{
		// textures
		if (m_properties.hasAnyMap)
		{
			// render textures have no mips and are seen at any size, so they are filtered
			m_bindableContainer.AddBindable(StaticSampler::GetResource(graphics, m_properties.renderTexture ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT));

			// it takes the place of the albedo map, which comes first
			if (m_properties.renderTexture)
				m_bindableContainer.AddBindable(m_properties.renderTexture);

			for (const MaterialResources::Texture& resource : resources.textures)
			{
				std::shared_ptr<Texture> texture = Texture::GetResource(graphics, resource.path.c_str(), resource.type);

				if (resource.type == TextureType::texture_albedo)
					m_properties.twoSided |= !texture->IsAlphaOpaque();

				if (resource.type == TextureType::texture_specular)
					m_properties.specularOneChannelOnly = texture->GetOriginalFormat() == DXGI_FORMAT_R8_UNORM;

				m_bindableContainer.AddBindable(std::move(texture));
			}
		}

		//Constant buffer describing model material propeties
		{
			DynamicConstantBuffer::Layout layout;
			{
				layout.Add<DynamicConstantBuffer::ElementType::Float3>("ambient");
				layout.Add<DynamicConstantBuffer::ElementType::Float3>("diffuse");

				switch (m_properties.materialWorkflow)
				{
					case MaterialProperties::MaterialWorkflow::metalnessRoughness:
					{
						layout.Add<DynamicConstantBuffer::ElementType::Float3>("reflectivity");
						layout.Add<DynamicConstantBuffer::ElementType::Float>("metalness", DynamicConstantBuffer::ImguiFloatData{ true, 0.0f, 1.0f });
						layout.Add<DynamicConstantBuffer::ElementType::Float>("roughness", DynamicConstantBuffer::ImguiFloatData{ true, 0.0f, 1.0f });
						break;
					}
					case MaterialProperties::MaterialWorkflow::specularGlossiness:
					{
						layout.Add<DynamicConstantBuffer::ElementType::Float3>("defaultSpecularColor");
						layout.Add<DynamicConstantBuffer::ElementType::Bool>("specularOneChannelOnly", DynamicConstantBuffer::ImguiData{ false });
						layout.Add<DynamicConstantBuffer::ElementType::Float>("specular", DynamicConstantBuffer::ImguiFloatData{ true, 0.001f, 150.0f });
						layout.Add<DynamicConstantBuffer::ElementType::Float>("glosiness", DynamicConstantBuffer::ImguiFloatData{ true, 0.001f, 150.0f });
						break;
					}
				}	
				layout.Add<DynamicConstantBuffer::ElementType::Float>("opacity", DynamicConstantBuffer::ImguiFloatData{ true, 0.0f, 1.0f });
			}

			DynamicConstantBuffer::Data bufferData(layout);
			{
				*bufferData.Get<DynamicConstantBuffer::ElementType::Float3>("ambient") = m_properties.ambient;
				*bufferData.Get<DynamicConstantBuffer::ElementType::Float3>("diffuse") = m_properties.albedo;

				switch (m_properties.materialWorkflow)
				{
					case MaterialProperties::MaterialWorkflow::metalnessRoughness:
					{
						*bufferData.Get<DynamicConstantBuffer::ElementType::Float3>("reflectivity") = m_properties.reflective;
						*bufferData.Get<DynamicConstantBuffer::ElementType::Float>("metalness") = m_properties.metalness;
						*bufferData.Get<DynamicConstantBuffer::ElementType::Float>("roughness") = m_properties.roughness;
						break;
					}
					case MaterialProperties::MaterialWorkflow::specularGlossiness:
					{
						*bufferData.Get<DynamicConstantBuffer::ElementType::Float3>("defaultSpecularColor") = m_properties.specularColor;
						*bufferData.Get<DynamicConstantBuffer::ElementType::Bool>("specularOneChannelOnly") = m_properties.specularOneChannelOnly;
						*bufferData.Get<DynamicConstantBuffer::ElementType::Float>("specular") = m_properties.specular;
						*bufferData.Get<DynamicConstantBuffer::ElementType::Float>("glosiness") = m_properties.glosiness;
						break;
					}
				}
				*bufferData.Get<DynamicConstantBuffer::ElementType::Float>("opacity") = m_properties.opacity;
			}

			m_bindableContainer.AddBindable(std::make_shared<CachedConstantBuffer>(graphics, bufferData, ResourceTargets{{ShaderVisibilityGraphic::PixelShader, 1}}));
		}

		m_rasterizerOptions.SetCulling(m_properties.twoSided ? CullingMode::cull_none : CullingMode::cull_back);
	}

	for (MaterialResources::Shader& shader : resources.shaders)
		m_bindableContainer.AddBindable(Shader::GetResource(graphics, shader.name, shader.type, std::move(shader.macros)));
}

MaterialData Material::DescribeColored(DirectX::XMFLOAT3 albedo, float roughness, float metalness, float opacity)
{
	MaterialProperties::MaterialProperties properties;
	properties.opacity = opacity;
	properties.isTransparent = opacity < 1.0f;
	properties.albedo = albedo;
	properties.roughness = roughness;
	properties.metalness = metalness;
	properties.reflective = { 1.0f, 1.0f, 1.0f };

	return { "", properties };
}

MaterialData Material::DescribeTextured(const std::string& albedoPath, float roughness, float metalness)
{
	MaterialProperties::MaterialProperties properties;
	properties.hasAnyMap = true;
	properties.hasAlbedoMap = true;
	properties.albedoMapPath = albedoPath;
	properties.roughness = roughness;
	properties.metalness = metalness;
	properties.reflective = { 1.0f, 1.0f, 1.0f };

	return { "", properties };
}

std::shared_ptr<Material> Material::CreateColored(Graphics& graphics, DirectX::XMFLOAT3 albedo, float roughness, float metalness, float opacity)
{
	MaterialData data = DescribeColored(albedo, roughness, metalness, opacity);

	return std::make_shared<Material>(graphics, std::move(data.filePath), data.properties);
}

std::shared_ptr<Material> Material::CreateTextured(Graphics& graphics, const std::string& albedoPath, float roughness, float metalness)
{
	MaterialData data = DescribeTextured(albedoPath, roughness, metalness);

	return std::make_shared<Material>(graphics, std::move(data.filePath), data.properties);
}

std::shared_ptr<Material> Material::CreateFromRenderTexture(Graphics& graphics, std::shared_ptr<RenderTexture> renderTexture, float roughness, float metalness, bool unlit, bool mirrored)
{
	THROW_INTERNAL_ERROR_IF("Render texture was null", renderTexture == nullptr);

	MaterialProperties::MaterialProperties properties;
	properties.hasAnyMap = true;
	properties.hasAlbedoMap = true;
	properties.renderTexture = std::move(renderTexture);
	properties.ignoreDiffseAlpha = true; // the alpha of the picture means nothing
	properties.isUnlit = unlit;
	properties.isTextureMirrored = mirrored;
	properties.roughness = roughness;
	properties.metalness = metalness;
	properties.reflective = { 1.0f, 1.0f, 1.0f };

	return std::make_shared<Material>(graphics, "", properties);
}

const MaterialProperties::MaterialProperties& Material::GetProperties() const
{
	return m_properties;
}

const std::string& Material::GetFilePath() const
{
	return m_filePath;
}

bool Material::IsSkinned() const
{
	return m_isSkinned;
}

const MeshBindableContainer& Material::GetBindableContainer() const
{
	return m_bindableContainer;
}

bool Material::IsTransparent() const
{
	return m_properties.isTransparent;
}

std::shared_ptr<Material> Material::GetViewModelVariant(Graphics& graphics)
{
	if (!m_viewModelVariant)
	{
		MaterialProperties::MaterialProperties properties = m_properties;
		properties.isTransparent = false;
		properties.opacity = 1.0f;

		m_viewModelVariant = std::make_shared<Material>(graphics, m_filePath, properties, m_isSkinned, true);
	}

	return m_viewModelVariant;
}

void Material::Bind(Graphics& graphics, CommandList* commandList)
{
	for (auto& pCommandListBindable : m_bindableContainer.GetCommandListBindables())
		pCommandListBindable->BindToCommandList(graphics, commandList);
}

void Material::Initialize(Graphics& graphics)
{
	for (auto& pDescriptorBindable : m_bindableContainer.GetDescriptorBindables())
		pDescriptorBindable->Initialize(graphics);
}

void Material::InitializeGraphicResources(Graphics& graphics, Pipeline& pipeline)
{
	if (m_initialized)
		return;

	m_bindableContainer.Initialize(graphics, pipeline);

	Initialize(graphics);

	m_initialized = true;
}

void Material::Update()
{
	m_bindableContainer.Update();
}

ObjectRasterizerStateOptions Material::GetRasterizerOptions() const
{
	return m_rasterizerOptions;
}

std::shared_ptr<MaterialBindings> Material::GetMaterialBindings()
{
	if (!m_materialBindings && !m_bindableContainer.GetIndexedTextures().empty())
		m_materialBindings = std::make_shared<MaterialBindings>(m_bindableContainer.GetIndexedTextures());

	return m_materialBindings;
}