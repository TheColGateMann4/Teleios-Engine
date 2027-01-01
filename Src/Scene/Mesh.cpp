#include "Mesh.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/Pipeline.h"
#include "Graphics/RenderGraph/RenderJob/RenderGraphicsGeometryJob.h"

#include "Includes/BindablesInclude.h"

#include "Scene/Material.h"
#include "Scene/SurfaceShader.h"

#include <algorithm>

namespace
{
	// Direct3D would only say that the pipeline state is invalid
	void CheckVertexColors(RenderGraphicsGeometryStep& step)
	{
		const Material* material = step.GetMaterial();
		const SurfaceShader* surface = material != nullptr ? material->GetSurfaceShader() : nullptr;

		if (surface == nullptr || !surface->GetDescription().usesVertexColor)
			return;

		const InputLayout* inputLayout = step.GetBindableContainer().GetInputLayout();
		const std::string message = "Surface shader \"" + surface->GetDescription().name + "\" uses vertex colors, but a mesh with it has none";

		THROW_INTERNAL_ERROR_IF(message.c_str(), inputLayout == nullptr || !inputLayout->HasSemantic("COLOR"));
	}
}

void Mesh::Initialize(Graphics& graphics, Pipeline& pipeline)
{
	for (auto& technique : m_techniques)
		for (auto& step : technique.GetSteps())
		{
			CheckVertexColors(step);

			step.Initialize(graphics, pipeline);
		}

	CreateImplicitTechniques(graphics, pipeline);
}

void Mesh::AddTechnique(RenderTechnique&& technique)
{
	m_techniques.push_back(std::move(technique));
}

void Mesh::SetSkinned(std::shared_ptr<InputLayout> depthInputLayout)
{
	m_depthInputLayout = std::move(depthInputLayout);
}

void Mesh::SetViewModel()
{
	m_isViewModel = true;
}

RenderTechnique& Mesh::GetTechnique(RenderJob::JobType type)
{
	RenderTechnique* targetTechnique = m_GetTechnique(type);

	THROW_INTERNAL_ERROR_IF("Failed to find technique by name", targetTechnique == nullptr);

	return *targetTechnique;
}

bool Mesh::HasTechnique(RenderJob::JobType type)
{
	RenderTechnique* targetTechnique = m_GetTechnique(type);

	return targetTechnique != nullptr;
}

std::vector<RenderTechnique>& Mesh::GetTechniques()
{
	return m_techniques;
}

void Mesh::SubmitJobs(Renderer& renderer)
{
	for (auto& technique : m_techniques)
		for (auto& step : technique.GetSteps())
			if(!step.SubmitedStep())
			{
				step.SetSubmited();
				renderer.SubmitRenderData(GraphicsRenderData(technique.GetType(), &step));
			}
}

void Mesh::CreateImplicitTechniques(Graphics& graphics, Pipeline& pipeline)
{
	RenderTechnique* geometryTechnique = m_GetTechnique(RenderJob::JobType::GBuffer);

	if (geometryTechnique == nullptr)
		return;

	// in neither the depth buffer nor the shadow maps, also if the material was transparent
	if (m_isViewModel)
	{
		geometryTechnique->SetType(RenderJob::JobType::ViewModel);

		if (!HasTechnique(RenderJob::JobType::ViewModelVelocity))
			CreateVelocityTechnique(graphics, RenderJob::JobType::ViewModelVelocity);

		return;
	}

	const Material* material = geometryTechnique->GetStep(0).GetMaterial();

	// transparent surfaces are blended over the lit scene, so they are in neither the depth buffer nor the shadow maps
	if (material && material->IsTransparent())
	{
		geometryTechnique->SetType(RenderJob::JobType::Transparent);
		return;
	}

	if (!HasTechnique(RenderJob::JobType::Depth) && !CreateSurfaceTechnique(graphics, RenderJob::JobType::Depth))
		CreateDepthTechnique(graphics, pipeline);

	if (!HasTechnique(RenderJob::JobType::Velocity))
		CreateVelocityTechnique(graphics, RenderJob::JobType::Velocity);

	if (!HasTechnique(RenderJob::JobType::SurfaceEmissive))
		CreateSurfaceTechnique(graphics, RenderJob::JobType::SurfaceEmissive);
}

bool Mesh::CreateSurfaceTechnique(Graphics& graphics, RenderJob::JobType type)
{
	const bool isVelocity = type == RenderJob::JobType::Velocity || type == RenderJob::JobType::ViewModelVelocity;
	const RenderJob::JobType geometryType = type == RenderJob::JobType::ViewModelVelocity ? RenderJob::JobType::ViewModel : RenderJob::JobType::GBuffer;

	RenderGraphicsGeometryStep& geometryStep = GetTechnique(geometryType).GetStep(0);
	Material* material = geometryStep.GetMaterial();
	const SurfaceShader* surface = material != nullptr ? material->GetSurfaceShader() : nullptr;

	if (surface == nullptr)
		return false;

	const SurfaceShaderDescription& description = surface->GetDescription();

	if ((type == RenderJob::JobType::Depth && !description.movesVertices && !description.clips)
		|| (isVelocity && !description.movesVertices)
		|| (type == RenderJob::JobType::SurfaceEmissive && !description.emissive))
		return false;

	const MeshBindableContainer& geometryBindables = geometryStep.GetBindableContainer();
	const MaterialResources::SurfaceMacros& macros = material->GetSurfaceMacros();

	RenderTechnique technique(type);

	{
		RenderGraphicsGeometryStep step(geometryStep.GetEntity());

		step.SetInstancingAllowed(geometryStep.IsInstancingAllowed());

		// MoveVertex and ShadeSurface may read every attribute
		step.SetAttributeBufferEntry(geometryBindables.GetAttributeVertexBufferEntry());
		step.SetIndexBufferEntry(geometryBindables.GetIndexBufferEntry());
		step.AddBindable(geometryBindables.GetInputLayout());
		step.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));
		step.SetRasterizerOptions(material->GetRasterizerOptions());

		bool needsSurface = false; // the pixel shader calls ShadeSurface

		if (isVelocity)
		{
			step.AddBindable(Shader::GetResource(graphics, L"PS_Velocity", ShaderType::PixelShader));
			step.AddBindable(Shader::GetResource(graphics, L"VS", ShaderType::VertexShader, macros.velocityVertex));
		}
		else if (type == RenderJob::JobType::Depth)
		{
			step.AddBindable(Shader::GetResource(graphics, L"VS", ShaderType::VertexShader, macros.depthVertex));

			if (description.clips)
			{
				step.AddBindable(Shader::GetResource(graphics, L"PS_GBuffer", ShaderType::PixelShader, macros.depthPixel));
				needsSurface = true;
			}
		}
		else
		{
			// the same variant as the G-buffer draw, so that the depth test passes
			step.AddBindable(Shader::GetResource(graphics, L"VS", ShaderType::VertexShader, macros.vertex));
			step.AddBindable(Shader::GetResource(graphics, L"PS_GBuffer", ShaderType::PixelShader, macros.emissivePixel));
			needsSurface = true;
		}

		if (needsSurface)
		{
			// what PS_GBuffer reads of the standard surface
			if (material->GetProperties().hasAnyMap)
				step.AddBindable(StaticSampler::GetResource(graphics, material->GetProperties().renderTexture ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT));

			step.AddBindable(material->GetPropertyConstants());

			if (MaterialBindings* materialBindings = geometryStep.GetMaterialBindings())
			{
				step.AddBindable(materialBindings->GetTextureIndexesConstants());
				step.AddBindable(materialBindings->GetDescriptorHeapBindable());
			}
		}

		material->AddSurfaceBindables(graphics, step);

		technique.AddStep(std::move(step));
	}

	AddTechnique(std::move(technique));

	return true;
}

void Mesh::CreateDepthTechnique(Graphics& graphics, Pipeline& pipeline)
{
	RenderTechnique& geometryTechnique = GetTechnique(RenderJob::JobType::GBuffer);

	RenderGraphicsGeometryStep& geometryStep = geometryTechnique.GetStep(0);

	const MeshBindableContainer& geometryBindables = geometryStep.GetBindableContainer();

	bool hasOpacity = StepHasOpacity(geometryStep);

	//creating technique
	{
		RenderTechnique depthTechnique(RenderJob::JobType::Depth);

		{
			RenderGraphicsGeometryStep depthStep(geometryStep.GetEntity());

			depthStep.SetInstancingAllowed(geometryStep.IsInstancingAllowed());

			// the opacity test needs texture coordinates. Skinned meshes have them in their position buffer
			if (hasOpacity && !m_depthInputLayout)
				depthStep.SetAttributeBufferEntry(geometryBindables.GetAttributeVertexBufferEntry());
			else
				depthStep.SetPositionBufferEntry(geometryBindables.GetPositionVertexBufferEntry());

			depthStep.SetIndexBufferEntry(geometryBindables.GetIndexBufferEntry());

			// other meshes use the layout of their vertices, whose first element is all the position buffer has
			if (m_depthInputLayout)
				depthStep.AddBindable(m_depthInputLayout);
			else
				depthStep.AddBindable(geometryBindables.GetInputLayout());

			depthStep.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));
			
			{
				const Material* geometryStepMaterial = geometryStep.GetMaterial();
				ObjectRasterizerStateOptions objectRasterizerStateOptions = geometryStepMaterial ? geometryStepMaterial->GetRasterizerOptions() : geometryStep.GetRasterizerOptions();

				depthStep.SetRasterizerOptions(objectRasterizerStateOptions);
			}

			const std::vector<ShaderMacro> vertexMacros = GetDepthMacros(hasOpacity, m_depthInputLayout != nullptr);

			// if object has differing opacity then we need pixel shader to determine if we should clip individual pixels
			if (hasOpacity)
			{
				depthStep.AddBindable(Shader::GetResource(graphics, L"PS_Depth", ShaderType::PixelShader));
				depthStep.AddBindable(Shader::GetResource(graphics, L"VS", ShaderType::VertexShader, vertexMacros));

				depthStep.AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_MIN_MAG_MIP_POINT));

				MaterialBindings* geometryMaterialBindings = geometryStep.GetMaterialBindings();

				depthStep.AddBindable(geometryMaterialBindings->GetTextureIndexesConstants());
				depthStep.AddBindable(geometryMaterialBindings->GetDescriptorHeapBindable());
			}
			else
				depthStep.AddBindable(Shader::GetResource(graphics, L"VS", ShaderType::VertexShader, vertexMacros));

			depthTechnique.AddStep(std::move(depthStep));
		}

		AddTechnique(std::move(depthTechnique));
	}
}

void Mesh::CreateVelocityTechnique(Graphics& graphics, RenderJob::JobType type)
{
	if (CreateSurfaceTechnique(graphics, type))
		return;

	// a view model has no lit technique of the G-buffer type anymore
	const bool isViewModel = type == RenderJob::JobType::ViewModelVelocity;
	RenderGraphicsGeometryStep& geometryStep = GetTechnique(isViewModel ? RenderJob::JobType::ViewModel : RenderJob::JobType::GBuffer).GetStep(0);

	const MeshBindableContainer& geometryBindables = geometryStep.GetBindableContainer();

	RenderTechnique velocityTechnique(type);

	{
		RenderGraphicsGeometryStep velocityStep(geometryStep.GetEntity());

		velocityStep.SetInstancingAllowed(geometryStep.IsInstancingAllowed());

		// no opacity test: the draw passes the depth test only on the pixels which the other draws kept
		velocityStep.SetPositionBufferEntry(geometryBindables.GetPositionVertexBufferEntry());
		velocityStep.SetIndexBufferEntry(geometryBindables.GetIndexBufferEntry());

		if (m_depthInputLayout)
			velocityStep.AddBindable(m_depthInputLayout);
		else
			velocityStep.AddBindable(geometryBindables.GetInputLayout());

		velocityStep.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));

		{
			const Material* geometryStepMaterial = geometryStep.GetMaterial();

			velocityStep.SetRasterizerOptions(geometryStepMaterial ? geometryStepMaterial->GetRasterizerOptions() : geometryStep.GetRasterizerOptions());
		}

		const std::vector<ShaderMacro> vertexMacros = GetVelocityMacros(m_depthInputLayout != nullptr, isViewModel);

		velocityStep.AddBindable(Shader::GetResource(graphics, L"PS_Velocity", ShaderType::PixelShader));
		velocityStep.AddBindable(Shader::GetResource(graphics, L"VS", ShaderType::VertexShader, vertexMacros));

		velocityTechnique.AddStep(std::move(velocityStep));
	}

	AddTechnique(std::move(velocityTechnique));
}

std::vector<MaterialResources::Shader> Mesh::GetImplicitShaders(bool isSkinned)
{
	return
	{
		{ L"VS", ShaderType::VertexShader, GetDepthMacros(false, isSkinned) },
		{ L"VS", ShaderType::VertexShader, GetDepthMacros(true, isSkinned) },
		{ L"PS_Depth", ShaderType::PixelShader, {} },
		{ L"VS", ShaderType::VertexShader, GetVelocityMacros(isSkinned, false) },
		{ L"PS_Velocity", ShaderType::PixelShader, {} }
	};
}

std::vector<ShaderMacro> Mesh::GetDepthMacros(bool hasOpacity, bool isSkinned)
{
	std::vector<ShaderMacro> macros;

	if (hasOpacity)
		macros.push_back({ L"INPUT_TEXCCORDS" });

	if (isSkinned)
		macros.push_back({ L"INPUT_SKINNING" });

	return macros;
}

std::vector<ShaderMacro> Mesh::GetVelocityMacros(bool isSkinned, bool isViewModel)
{
	std::vector<ShaderMacro> macros = { { L"OUTPUT_VELOCITY" } };

	if (isSkinned)
		macros.push_back({ L"INPUT_SKINNING" });

	if (isViewModel)
		macros.push_back({ L"VIEW_MODEL_VELOCITY" });

	return macros;
}

bool Mesh::StepHasOpacity(const RenderGraphicsGeometryStep& geometryStep)
{
	const auto& geometryStepTextures = GetTextureContainerOfStep(geometryStep).GetTextures();

	if (geometryStepTextures.empty())
		return false;

	// TODO: DO a check for opacity texture
	std::optional<const Texture*> optAlbedoTexture = GetAlbedoTexture(geometryStepTextures);

	if (!optAlbedoTexture)
		return false;

	bool isAlphaOpaque = (*optAlbedoTexture)->IsAlphaOpaque();

	return !isAlphaOpaque;
}

const MeshBindableContainer& Mesh::GetTextureContainerOfStep(const RenderGraphicsGeometryStep& step)
{
	Material* stepMaterial = step.GetMaterial();

	return stepMaterial ? stepMaterial->GetBindableContainer() : step.GetBindableContainer();
}

std::optional<const Texture*> Mesh::GetAlbedoTexture(const std::vector<Texture*>& textures)
{
	for (auto* texture : textures)
		if (texture->GetTextureType() == TextureType::texture_albedo)
			return texture;

	return std::nullopt;
}

RenderTechnique* Mesh::m_GetTechnique(RenderJob::JobType type)
{
	auto found = std::find_if(
		m_techniques.begin(),
		m_techniques.end(),
		[type](const RenderTechnique& renderTechnique)
		{
			return renderTechnique.GetType() == type;
		}
	);

	return found != m_techniques.end() ? found._Ptr : nullptr;
}