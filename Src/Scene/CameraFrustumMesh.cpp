#include "CameraFrustumMesh.h"

#include "Includes/BindablesInclude.h"

#include "Graphics/Data/DynamicVertex.h"
#include "Graphics/RenderGraph/Steps/RenderGraphicsGeometryStep.h"

#include "Scene/RenderTechnique.h"

namespace
{
	float CalculateViewDepth(float fov, float width)
	{
		return width * std::tan(fov * 0.5f);
	}

	std::vector<DirectX::XMFLOAT3> GetVertexBuffer(const CameraSettings& settings)
	{
		float startLength = CalculateViewDepth(settings.fovAngleY, settings.nearZ);
		float endLength = CalculateViewDepth(settings.fovAngleY, settings.farZ);

		return {
			{ startLength * settings.aspectRatio, startLength, settings.nearZ },
			{ startLength * settings.aspectRatio, -startLength, settings.nearZ },
			{ -startLength * settings.aspectRatio, -startLength, settings.nearZ },
			{ -startLength * settings.aspectRatio, startLength, settings.nearZ },

			{ endLength * settings.aspectRatio, endLength, settings.farZ },
			{ endLength * settings.aspectRatio, -endLength, settings.farZ },
			{ -endLength * settings.aspectRatio, -endLength, settings.farZ },
			{ -endLength * settings.aspectRatio, endLength, settings.farZ }
		};
	}

	BoundingBox GetFrustumBoundingBox(const CameraSettings& settings)
	{
		float endLength = CalculateViewDepth(settings.fovAngleY, settings.farZ);

		return BoundingBox({ -endLength * settings.aspectRatio, -endLength, settings.nearZ }, { endLength * settings.aspectRatio, endLength, settings.farZ });
	}

	std::string GetVertexBufferIdentifier(const CameraSettings& settings)
	{
		return "$cameraViewIndicator@" + std::to_string(settings.fovAngleY) + '@' + std::to_string(settings.farZ) + '@' + std::to_string(settings.nearZ) + '@' + std::to_string(settings.aspectRatio);
	}

	std::vector<unsigned short> GetIndexBuffer()
	{
		return {
			// nearZ
			0,1,	0,3,
			1,2,	2,3,

			// farZ
			4,5,	4,7,
			5,6,	6,7,

			// linking between both
			0,4,	1,5,
			2,6,	3,7
		};
	}

	void UpdateStepData(Graphics& graphics, RenderGraphicsGeometryStep& step, const CameraSettings& settings)
	{
		DynamicVertex::DynamicVertexLayout vertexLayout;
		vertexLayout.AddElement<DynamicVertex::ElementType::Position>();

		std::vector<DirectX::XMFLOAT3> vertexBuffer = GetVertexBuffer(settings);
		std::vector<unsigned short> indexBuffer = GetIndexBuffer();

		step.SetPositionBufferEntry(VertexBufferEntry::GetResource(graphics, GetVertexBufferIdentifier(settings), vertexBuffer.data(), vertexLayout, vertexBuffer.size()));
		step.SetIndexBufferEntry(IndexBufferEntry::GetResource(graphics, "CameraFrustum", std::move(indexBuffer)));
		step.SetBoundingBox(GetFrustumBoundingBox(settings));
	}

	RenderTechnique BuildTechnique(Graphics& graphics, Entity entity, const CameraSettings& settings, RenderJob::JobType type, float alpha)
	{
		BlendRenderTargetOptions blendRTOptions = {};
		blendRTOptions.SetSrcBlend(BlendOperationValue::SrcAlpha);
		blendRTOptions.SetDestBlend(BlendOperationValue::InvertedSrcAlpha);
		blendRTOptions.SetBlendOperation(BlendOperation::Add);
		blendRTOptions.SetSrcAlphaBlend(BlendOperationValue::One);
		blendRTOptions.SetDestAlphaBlend(BlendOperationValue::InvertedSrcAlpha);
		blendRTOptions.SetBlendOperationAlpha(BlendOperation::Add);

		BlendStateOptions blendStateOptions = {};
		blendStateOptions.SetAlphaToCoverage(false);
		blendStateOptions.SetRenderTargetOptions(blendRTOptions);

		RenderTechnique technique(type);
		RenderGraphicsGeometryStep step(entity);

		// geometry and visibility change at runtime
		step.SetInstancingAllowed(false);

		DynamicVertex::DynamicVertexLayout vertexLayout;
		vertexLayout.AddElement<DynamicVertex::ElementType::Position>();

		UpdateStepData(graphics, step, settings);

		step.AddBindable(Shader::GetResource(graphics, L"PS_Solid", ShaderType::PixelShader));
		step.AddBindable(Shader::GetResource(graphics, L"VS", ShaderType::VertexShader));
		step.AddBindable(BlendState::GetResource(graphics, blendStateOptions));
		step.AddBindable(InputLayout::GetResource(graphics, vertexLayout));
		step.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE));

		// root constants, since constant buffer space is never given back and cameras can be destroyed
		{
			DynamicConstantBuffer::Layout layout;
			layout.Add<DynamicConstantBuffer::ElementType::Float4>("color");

			layout.GetFinished(DynamicConstantBuffer::Layout::LayoutType::data);

			DynamicConstantBuffer::Data bufferData(layout);
			*bufferData.Get<DynamicConstantBuffer::ElementType::Float4>("color") = DirectX::XMFLOAT4(1.0f, 0.5f, 0.0f, alpha);

			step.AddBindable(std::make_shared<RootSignatureConstants>(bufferData, ResourceTargets{ {ShaderVisibilityGraphic::PixelShader, 1} }));
		}

		step.SetEnabled(false);

		technique.AddStep(std::move(step));

		return technique;
	}
}

Mesh CameraFrustumMesh::Build(Graphics& graphics, Entity entity, const CameraSettings& settings)
{
	Mesh mesh;

	mesh.AddTechnique(BuildTechnique(graphics, entity, settings, RenderJob::JobType::VisibleDebug, 1.0f));
	mesh.AddTechnique(BuildTechnique(graphics, entity, settings, RenderJob::JobType::OccludedDebug, 0.2f));

	return mesh;
}

void CameraFrustumMesh::UpdateGeometry(Graphics& graphics, Mesh& mesh, const CameraSettings& settings)
{
	for (RenderTechnique& technique : mesh.GetTechniques())
		for (RenderGraphicsGeometryStep& step : technique.GetSteps())
			UpdateStepData(graphics, step, settings);
}
