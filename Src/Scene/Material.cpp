#include "Material.h"
#include "Includes/BindablesInclude.h"

#include "Graphics/Core/Graphics.h"
#include "Graphics/Bindables/MaterialBindings.h"
#include "Graphics/Bindables/RenderTexture.h"
#include "Graphics/Bindables/DescriptorHeapBindable.h"
#include "Graphics/RenderGraph/Steps/RenderGraphicsGeometryStep.h"
#include "SurfaceShader.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <tuple>

namespace
{
	// of the registers of Surface.hlsli
	constexpr UINT surfaceRegisterSpace = 4;
}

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

	const SurfaceShader* surfaceShader = SurfaceShaders::Find(properties.surface.shader);

	if (surfaceShader != nullptr)
	{
		const SurfaceShaderDescription& description = surfaceShader->GetDescription();

		// surface shaders may read texture coordinates, whatever maps the material has
		if (!properties.hasAnyMap)
			shaderMacros.push_back({ L"INPUT_TEXCCORDS" });

		const std::vector<ShaderMacro> surfaceMacros = surfaceShader->GetMacros();
		shaderMacros.insert(shaderMacros.end(), surfaceMacros.begin(), surfaceMacros.end());

		for (const SurfaceTexture& texture : description.textures)
		{
			const auto found = std::ranges::find(properties.surface.textures, texture.name, &MaterialProperties::SurfaceTexturePath::name);

			resources.textures.push_back({ found != properties.surface.textures.end() ? found->path : texture.defaultPath, texture.type });
		}

		MaterialResources::SurfaceMacros& surface = resources.surface.emplace();

		surface.depthPixel = shaderMacros;
		surface.depthPixel.push_back({ L"SURFACE_DEPTH_ONLY" });

		surface.emissivePixel = shaderMacros;
		surface.emissivePixel.push_back({ L"SURFACE_EMISSIVE_ONLY" });

		surface.depthVertex = shaderMacros;

		if (isSkinned)
			surface.depthVertex.push_back({ L"INPUT_SKINNING" });

		surface.velocityVertex = surface.depthVertex;
		surface.velocityVertex.push_back({ L"OUTPUT_VELOCITY" });
		surface.velocityVertex.push_back({ L"SURFACE_NO_OUTPUTS" });

		if (isViewModel)
			surface.velocityVertex.push_back({ L"VIEW_MODEL_VELOCITY" });

		// only shaders which leave something out need the outputs in depth
		if (!description.clips)
			surface.depthVertex.push_back({ L"SURFACE_NO_OUTPUTS" });
	}

	// transparent surfaces and view models are shaded at once, by the lights of the pass
	{
		std::vector<ShaderMacro> pixelMacros = shaderMacros;

		if (isForwardLit)
			pixelMacros.push_back({ L"FORWARD_LIT" });

		// view models have no depth draw which could leave the holes out
		if (isViewModel && surfaceShader != nullptr && surfaceShader->GetDescription().clips)
			pixelMacros.push_back({ L"SURFACE_CLIPS_OPAQUE" });

		// the alpha of the instance tint counts
		if (properties.isTransparent)
			pixelMacros.push_back({ L"TRANSPARENT" });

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

	if (resources.surface)
		resources.surface->vertex = shaderMacros;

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

	// those which meshes add, see Mesh::CreateSurfaceTechniques
	if (resources.surface)
	{
		const SurfaceShaderDescription& description = SurfaceShaders::Find(properties.surface.shader)->GetDescription();
		MaterialResources::SurfaceMacros& surface = *resources.surface;

		if (!properties.isTransparent && !isViewModel)
		{
			if (description.movesVertices || description.clips)
				handle.Add(Shader::Prepare(graphics, jobs, L"VS", ShaderType::VertexShader, std::move(surface.depthVertex), priority));

			if (description.clips)
				handle.Add(Shader::Prepare(graphics, jobs, L"PS_GBuffer", ShaderType::PixelShader, std::move(surface.depthPixel), priority));

			if (description.emissive)
				handle.Add(Shader::Prepare(graphics, jobs, L"PS_GBuffer", ShaderType::PixelShader, std::move(surface.emissivePixel), priority));
		}

		if (description.movesVertices && !properties.isTransparent)
			handle.Add(Shader::Prepare(graphics, jobs, L"VS", ShaderType::VertexShader, std::move(surface.velocityVertex), priority));
	}

	return handle;
}

Material::Material(Graphics& graphics, std::string filePath, MaterialProperties::MaterialProperties properties, bool isSkinned, bool isViewModel)
	:
	m_properties(properties),
	m_filePath(filePath),
	m_isSkinned(isSkinned)
{
	if (!m_properties.surface.shader.empty())
	{
		m_surfaceShader = SurfaceShaders::Find(m_properties.surface.shader);

		THROW_INTERNAL_ERROR_IF("The surface shader of a material isn't registered", m_surfaceShader == nullptr);

		m_properties.twoSided |= m_surfaceShader->GetDescription().twoSided;
	}

	MaterialResources resources = GetResources(filePath, m_properties, isSkinned, isViewModel);

	if (resources.surface)
		m_surfaceMacros = std::move(*resources.surface);

	{
		// textures
		if (m_properties.hasAnyMap)
		{
			// render textures have no mips and are seen at any size, so they are filtered
			m_bindableContainer.AddBindable(StaticSampler::GetResource(graphics, m_properties.renderTexture ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT));

			// it takes the place of the albedo map, which comes first
			if (m_properties.renderTexture)
				m_bindableContainer.AddBindable(m_properties.renderTexture);

			// those of a surface shader come after, and are bound by CreateSurface
			const size_t mapCount = resources.textures.size() - (m_surfaceShader != nullptr ? m_surfaceShader->GetDescription().textures.size() : 0);

			for (const MaterialResources::Texture& resource : std::span(resources.textures).first(mapCount))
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

			m_propertyConstants = std::make_shared<CachedConstantBuffer>(graphics, bufferData, ResourceTargets{{ShaderVisibilityGraphic::PixelShader, 1}});
			WritePropertyValues();
			m_bindableContainer.AddBindable(m_propertyConstants);
		}

		m_rasterizerOptions.SetCulling(m_properties.twoSided ? CullingMode::cull_none : CullingMode::cull_back);
	}

	for (MaterialResources::Shader& shader : resources.shaders)
		m_bindableContainer.AddBindable(Shader::GetResource(graphics, shader.name, shader.type, std::move(shader.macros)));

	if (m_surfaceShader != nullptr)
		CreateSurface(graphics);
}

void Material::WritePropertyValues()
{
	DynamicConstantBuffer::Data& data = m_propertyConstants->GetData();

	*data.Get<DynamicConstantBuffer::ElementType::Float3>("ambient") = m_properties.ambient;
	*data.Get<DynamicConstantBuffer::ElementType::Float3>("diffuse") = m_properties.albedo;

	switch (m_properties.materialWorkflow)
	{
		case MaterialProperties::MaterialWorkflow::metalnessRoughness:
		{
			*data.Get<DynamicConstantBuffer::ElementType::Float3>("reflectivity") = m_properties.reflective;
			*data.Get<DynamicConstantBuffer::ElementType::Float>("metalness") = m_properties.metalness;
			*data.Get<DynamicConstantBuffer::ElementType::Float>("roughness") = m_properties.roughness;
			break;
		}
		case MaterialProperties::MaterialWorkflow::specularGlossiness:
		{
			*data.Get<DynamicConstantBuffer::ElementType::Float3>("defaultSpecularColor") = m_properties.specularColor;
			*data.Get<DynamicConstantBuffer::ElementType::Bool>("specularOneChannelOnly") = m_properties.specularOneChannelOnly;
			*data.Get<DynamicConstantBuffer::ElementType::Float>("specular") = m_properties.specular;
			*data.Get<DynamicConstantBuffer::ElementType::Float>("glosiness") = m_properties.glosiness;
			break;
		}
	}

	*data.Get<DynamicConstantBuffer::ElementType::Float>("opacity") = m_properties.opacity;
}

bool Material::IsChangeOfValues(const MaterialData& from, const MaterialData& to)
{
	const MaterialProperties::MaterialProperties& first = from.properties;
	const MaterialProperties::MaterialProperties& second = to.properties;

	const auto getShape = [](const MaterialProperties::MaterialProperties& properties)
		{
			return std::tie(properties.materialWorkflow, properties.hasAnyMap, properties.hasAlbedoMap, properties.hasNormalMap,
				properties.hasSpecularMap, properties.hasGlosinessMap, properties.hasMetalnessMap, properties.hasRoughnessMap,
				properties.hasAmbientMap, properties.albedoMapPath, properties.normalMapPath, properties.specularMetalnessMapPath,
				properties.glosinessRoughnessMapPath, properties.ambientMapPath, properties.specularOneChannelOnly,
				properties.ignoreDiffseAlpha, properties.twoSided, properties.isTransparent, properties.roughnessMetalnessInOneTexture,
				properties.renderTexture, properties.isUnlit, properties.isTextureMirrored, properties.surface.shader);
		};

	if (from.filePath != to.filePath || from.isSkinned != to.isSkinned || getShape(first) != getShape(second))
		return false;

	// of a shader which isn't registered the material shows the standard surface, whatever they are
	return SurfaceShaders::Find(first.surface.shader) == nullptr
		|| std::ranges::equal(first.surface.textures, second.surface.textures, [](const auto& left, const auto& right)
			{
				return left.name == right.name && left.path == right.path;
			});
}

void Material::SetValues(const MaterialProperties::MaterialProperties& values)
{
	m_properties.albedo = values.albedo;
	m_properties.ambient = values.ambient;
	m_properties.specularColor = values.specularColor;
	m_properties.reflective = values.reflective;
	m_properties.specular = values.specular;
	m_properties.glosiness = values.glosiness;
	m_properties.metalness = values.metalness;
	m_properties.roughness = values.roughness;
	m_properties.opacity = values.opacity;

	WritePropertyValues();
	m_valuesChanged = true;

	// ShadeSurface may read them, also where it clips, so shadows are drawn again
	if (m_surfaceShader != nullptr)
	{
		m_properties.surface.parameters = values.surface.parameters;
		m_surfaceChanged = true;
	}

	if (m_viewModelVariant)
	{
		MaterialProperties::MaterialProperties opaque = values;
		opaque.opacity = 1.0f;

		m_viewModelVariant->SetValues(opaque);
	}
}

void Material::CreateSurface(Graphics& graphics)
{
	const SurfaceShaderDescription& description = m_surfaceShader->GetDescription();

	// has to match surfaceConstants of Surface.hlsli
	DynamicConstantBuffer::Layout layout;
	{
		const auto addParameters = [&]()
			{
				for (const SurfaceParameter& parameter : description.parameters)
					switch (parameter.type)
					{
						case SurfaceParameterType::Float: layout.Add<DynamicConstantBuffer::ElementType::Float>(parameter.name.c_str()); break;
						case SurfaceParameterType::Float2: layout.Add<DynamicConstantBuffer::ElementType::Float2>(parameter.name.c_str()); break;
						case SurfaceParameterType::Float3: layout.Add<DynamicConstantBuffer::ElementType::Float3>(parameter.name.c_str()); break;
						case SurfaceParameterType::Float4: layout.Add<DynamicConstantBuffer::ElementType::Float4>(parameter.name.c_str()); break;
						case SurfaceParameterType::Int: layout.Add<DynamicConstantBuffer::ElementType::Int>(parameter.name.c_str()); break;
						case SurfaceParameterType::Uint: layout.Add<DynamicConstantBuffer::ElementType::Uint>(parameter.name.c_str()); break;
					}
			};

		layout.Add<DynamicConstantBuffer::ElementType::Float>("time");
		layout.Add<DynamicConstantBuffer::ElementType::Float>("previousTime");
		addParameters();
		layout.Add<DynamicConstantBuffer::ElementType::Float4>("separator");
		addParameters();

		for (const SurfaceTexture& texture : description.textures)
			layout.Add<DynamicConstantBuffer::ElementType::Uint>(texture.name.c_str());
	}

	DynamicConstantBuffer::Data data(layout);

	m_surfaceConstants = std::make_shared<CachedConstantBuffer>(graphics, data, ResourceTargets{{ShaderVisibilityGraphic::VertexShader, 0, surfaceRegisterSpace}, {ShaderVisibilityGraphic::PixelShader, 0, surfaceRegisterSpace}});

	// twice, so that the values of the last frame are those of this one
	WriteSurfaceValues(0.0f);
	WriteSurfaceValues(0.0f);

	// MoveVertex may sample the textures too
	ResourceTargets textureTargets = { {ShaderVisibilityGraphic::PixelShader, 0, surfaceRegisterSpace} };

	if (description.movesVertices)
		textureTargets.push_back({ ShaderVisibilityGraphic::VertexShader, 0, surfaceRegisterSpace });

	m_surfaceSampler = StaticSampler::GetResource(graphics, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_WRAP, textureTargets);
	m_surfaceDescriptors = DescriptorHeapBindable::GetResource(textureTargets);

	m_bindableContainer.AddBindable(m_surfaceConstants);
	m_bindableContainer.AddBindable(m_surfaceSampler);
	m_bindableContainer.AddBindable(m_surfaceDescriptors);

	for (const SurfaceTexture& texture : description.textures)
	{
		const auto found = std::ranges::find(m_properties.surface.textures, texture.name, &MaterialProperties::SurfaceTexturePath::name);
		const std::string& path = found != m_properties.surface.textures.end() ? found->path : texture.defaultPath;

		m_surfaceTextures.push_back(Texture::GetResource(graphics, path.c_str(), texture.type));
	}
}

// moves the current values to those of the last frame, and writes the current ones
void Material::WriteSurfaceValues(float time)
{
	const SurfaceShaderDescription& description = m_surfaceShader->GetDescription();
	DynamicConstantBuffer::Data& data = m_surfaceConstants->GetData();

	const unsigned int count = static_cast<unsigned int>(description.parameters.size());
	constexpr unsigned int firstCurrent = 2;
	const unsigned int firstPrevious = firstCurrent + count + 1; // after the separator

	*data.Get<DynamicConstantBuffer::ElementType::Float>(1u) = *data.Get<DynamicConstantBuffer::ElementType::Float>(0u);
	*data.Get<DynamicConstantBuffer::ElementType::Float>(0u) = time;

	for (unsigned int i = 0; i < count; i++)
	{
		const SurfaceParameter& parameter = description.parameters[i];
		const auto found = std::ranges::find(m_properties.surface.parameters, parameter.name, &MaterialProperties::SurfaceValue::name);
		const DirectX::XMFLOAT4 value = found != m_properties.surface.parameters.end() ? found->value : parameter.defaultValue;

		const auto write = [&]<DynamicConstantBuffer::ElementType type>(const auto& converted)
			{
				using Type = std::remove_cvref_t<decltype(converted)>;

				Type& current = *reinterpret_cast<Type*>(data.Get<type>(firstCurrent + i));

				*reinterpret_cast<Type*>(data.Get<type>(firstPrevious + i)) = current;
				current = converted;
			};

		switch (parameter.type)
		{
			case SurfaceParameterType::Float: write.template operator()<DynamicConstantBuffer::ElementType::Float>(value.x); break;
			case SurfaceParameterType::Float2: write.template operator()<DynamicConstantBuffer::ElementType::Float2>(DirectX::XMFLOAT2{ value.x, value.y }); break;
			case SurfaceParameterType::Float3: write.template operator()<DynamicConstantBuffer::ElementType::Float3>(DirectX::XMFLOAT3{ value.x, value.y, value.z }); break;
			case SurfaceParameterType::Float4: write.template operator()<DynamicConstantBuffer::ElementType::Float4>(value); break;
			case SurfaceParameterType::Int: write.template operator()<DynamicConstantBuffer::ElementType::Int>(static_cast<int>(value.x)); break;
			case SurfaceParameterType::Uint: write.template operator()<DynamicConstantBuffer::ElementType::Uint>(static_cast<unsigned int>(value.x)); break;
		}
	}
}

void Material::LoadSurfaceTextures(Graphics& graphics, Pipeline& pipeline)
{
	const SurfaceShaderDescription& description = m_surfaceShader->GetDescription();
	const unsigned int firstTexture = 3 + 2 * static_cast<unsigned int>(description.parameters.size());

	graphics.GetDescriptorHeap().Update(graphics);

	for (unsigned int i = 0; i < m_surfaceTextures.size(); i++)
	{
		// they are not among the bindables, which Material::Initialize creates the descriptors of
		static_cast<DescriptorBindable&>(*m_surfaceTextures[i]).Initialize(graphics);
		m_surfaceTextures[i]->InitializeGraphicResources(graphics, pipeline);

		*m_surfaceConstants->GetData().Get<DynamicConstantBuffer::ElementType::Uint>(firstTexture + i) = m_surfaceTextures[i]->GetOffsetInDescriptor();
	}
}

void Material::UpdateSurface(Graphics& graphics, float time)
{
	if (m_viewModelVariant)
		m_viewModelVariant->UpdateSurface(graphics, time);

	// before that InitializeGraphicResources writes them
	if (m_valuesChanged && m_initialized)
	{
		m_propertyConstants->Update(graphics);
		m_valuesChanged = false;
	}

	if (m_surfaceShader == nullptr || !m_initialized)
		return;

	if (m_surfaceTexturesChanged)
	{
		const SurfaceShaderDescription& description = m_surfaceShader->GetDescription();

		for (size_t i = 0; i < m_surfaceTextures.size(); i++)
		{
			const auto found = std::ranges::find(m_properties.surface.textures, description.textures[i].name, &MaterialProperties::SurfaceTexturePath::name);

			if (found != m_properties.surface.textures.end())
				m_surfaceTextures[i] = Texture::GetResource(graphics, found->path.c_str(), description.textures[i].type);
		}

		LoadSurfaceTextures(graphics, graphics.GetRenderer().GetPipeline());
	}

	const bool isNewTime = m_surfaceShader->GetDescription().usesTime && time != m_surfaceTime;

	if (!isNewTime && !m_surfaceChanged && !m_surfaceTexturesChanged && !m_writePreviousSurface)
		return;

	WriteSurfaceValues(time);
	m_surfaceConstants->Update(graphics);

	if (m_surfaceChanged || m_surfaceTexturesChanged)
		m_surfaceRevision++;

	m_writePreviousSurface = m_surfaceChanged || isNewTime;
	m_surfaceChanged = false;
	m_surfaceTexturesChanged = false;
	m_surfaceTime = time;
}

std::uint64_t Material::GetSurfaceRevision() const
{
	return m_surfaceRevision;
}

const SurfaceShader* Material::GetSurfaceShader() const
{
	return m_surfaceShader;
}

void Material::SetParameterValue(std::string_view name, DirectX::XMFLOAT4 value)
{
	THROW_OBJECT_STATE_ERROR_IF("The material has no surface shader", m_surfaceShader == nullptr);
	THROW_INTERNAL_ERROR_IF("The surface shader has no parameter of this name", m_surfaceShader->FindParameter(name) == nullptr);

	const auto found = std::ranges::find(m_properties.surface.parameters, name, &MaterialProperties::SurfaceValue::name);

	if (found == m_properties.surface.parameters.end())
		m_properties.surface.parameters.push_back({ std::string(name), value });
	else
		found->value = value;

	m_surfaceChanged = true;

	if (m_viewModelVariant)
		m_viewModelVariant->SetParameterValue(name, value);
}

void Material::SetParameter(std::string_view name, float value)
{
	SetParameterValue(name, { value, 0.0f, 0.0f, 0.0f });
}

void Material::SetParameter(std::string_view name, DirectX::XMFLOAT2 value)
{
	SetParameterValue(name, { value.x, value.y, 0.0f, 0.0f });
}

void Material::SetParameter(std::string_view name, DirectX::XMFLOAT3 value)
{
	SetParameterValue(name, { value.x, value.y, value.z, 0.0f });
}

void Material::SetParameter(std::string_view name, DirectX::XMFLOAT4 value)
{
	SetParameterValue(name, value);
}

DirectX::XMFLOAT4 Material::GetParameter(std::string_view name) const
{
	THROW_OBJECT_STATE_ERROR_IF("The material has no surface shader", m_surfaceShader == nullptr);

	const SurfaceParameter* parameter = m_surfaceShader->FindParameter(name);

	THROW_INTERNAL_ERROR_IF("The surface shader has no parameter of this name", parameter == nullptr);

	const auto found = std::ranges::find(m_properties.surface.parameters, name, &MaterialProperties::SurfaceValue::name);

	return found != m_properties.surface.parameters.end() ? found->value : parameter->defaultValue;
}

void Material::SetSurfaceTexture(std::string_view name, std::string path)
{
	THROW_OBJECT_STATE_ERROR_IF("The material has no surface shader", m_surfaceShader == nullptr);
	THROW_INTERNAL_ERROR_IF("The surface shader has no texture of this name", m_surfaceShader->FindTexture(name) == nullptr);

	if (m_viewModelVariant)
		m_viewModelVariant->SetSurfaceTexture(name, path);

	const auto found = std::ranges::find(m_properties.surface.textures, name, &MaterialProperties::SurfaceTexturePath::name);

	if (found == m_properties.surface.textures.end())
		m_properties.surface.textures.push_back({ std::string(name), std::move(path) });
	else
		found->path = std::move(path);

	m_surfaceTexturesChanged = true;
}

void Material::AddSurfaceBindables(Graphics& graphics, RenderGraphicsGeometryStep& step) const
{
	THROW_OBJECT_STATE_ERROR_IF("The material has no surface shader", m_surfaceShader == nullptr);

	step.AddBindable(m_surfaceConstants);
	step.AddBindable(m_surfaceSampler);
	step.AddBindable(m_surfaceDescriptors);
}

const MaterialResources::SurfaceMacros& Material::GetSurfaceMacros() const
{
	return m_surfaceMacros;
}

std::shared_ptr<Bindable> Material::GetPropertyConstants() const
{
	return m_propertyConstants;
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

	if (m_surfaceShader != nullptr)
	{
		LoadSurfaceTextures(graphics, pipeline);
		m_surfaceConstants->Update(graphics);
	}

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