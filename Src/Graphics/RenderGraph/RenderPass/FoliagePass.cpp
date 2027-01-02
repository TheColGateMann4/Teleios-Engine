#include "FoliagePass.h"

#include "Includes/BindablesInclude.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/PipelineState.h"
#include "Graphics/Core/RootSignature.h"
#include "Graphics/Bindables/ParticleBuffer.h"

#include "Scene/PaintedFoliageSystem.h"
#include "Scene/Scene.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/FoliageComponent.h"

#include <algorithm>
#include <cstring>

namespace
{
	// in the order of the cbuffer of VS_Foliage.hlsl, all of one value so that it has no padding
	constexpr const char* uintConstants[] = { "cameraTransformIndex", "firstInstance", "firstVertex" };

	constexpr const char* floatConstants[] = {
		"cameraX", "cameraY", "cameraZ", "time",
		"fullDistance", "endDistance", "endDensity", "fadeDistance",
		"windStrength", "windSpeed", "roughness", "height",
		"baseRed", "baseGreen", "baseBlue",
		"tipRed", "tipGreen", "tipBlue",
		"previousTime"
	};
}

FoliagePass::FoliagePass(Graphics& graphics)
	:
	m_instanceBuffer(std::make_shared<ParticleBuffer>(graphics, 0, static_cast<unsigned int>(sizeof(FoliageInstance)))),
	m_vertexBuffer(std::make_shared<ParticleBuffer>(graphics, 1, static_cast<unsigned int>(sizeof(FoliageVertex))))
{
	static_assert(sizeof(FoliageInstance) == 32 && sizeof(FoliageVertex) == 24);

	{
		DynamicConstantBuffer::Layout layout;

		for (const char* name : uintConstants)
			layout.Add<DynamicConstantBuffer::ElementType::Uint>(name);

		for (const char* name : floatConstants)
			layout.Add<DynamicConstantBuffer::ElementType::Float>(name);

		layout.GetFinished(DynamicConstantBuffer::Layout::LayoutType::data);

		DynamicConstantBuffer::Data data(layout);

		for (const char* name : uintConstants)
			*data.Get<DynamicConstantBuffer::ElementType::Uint>(name) = 0;

		for (const char* name : floatConstants)
			*data.Get<DynamicConstantBuffer::ElementType::Float>(name) = 0.0f;

		m_constants = std::make_shared<RootSignatureConstants>(data, ResourceTargets{ {ShaderVisibilityGraphic::VertexShader, 2} });
	}

	AddSharedBindables(graphics, m_state.bindables);

	DepthStencilStateOptions depthStencilOptions = {};
	depthStencilOptions.SetDepthComparisonFunction(ComparisonFunction::LessEqual);

	m_state.bindables.AddBindable(Shader::GetResource(graphics, L"VS_Foliage", ShaderType::VertexShader));
	m_state.bindables.AddBindable(Shader::GetResource(graphics, L"PS_Foliage", ShaderType::PixelShader));
	m_state.bindables.AddBindable(DepthStencilState::GetResource(graphics, depthStencilOptions));
}

void FoliagePass::AddSharedBindables(Graphics& graphics, BindableContainer& bindables) const
{
	bindables.AddStaticBindable("cameraBuffer");
	bindables.AddBindable(m_instanceBuffer);
	bindables.AddBindable(m_vertexBuffer);
	bindables.AddBindable(m_constants);

	// both sides of the blades are seen
	ObjectRasterizerStateOptions rasterizerOptions;
	rasterizerOptions.SetCulling(CullingMode::cull_none);

	bindables.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));
	bindables.AddBindable(ViewPort::GetResource(graphics));
	bindables.AddBindable(BlendState::GetResource(graphics, BlendStateOptions{}));
	bindables.AddBindable(RasterizerState::GetResource(graphics, {}, rasterizerOptions));
}

void FoliagePass::Initialize(Graphics& graphics, Scene& scene)
{
	BuildState(graphics, *this, m_state);
}

void FoliagePass::BuildState(Graphics& graphics, const RenderPass& pass, DrawState& state)
{
	state.bindables.Initialize(graphics, graphics.GetRenderer().GetPipeline());

	{
		RootSignatureParams rootParams = {};

		for (RootSignatureBindable* rootSignatureBindable : state.bindables.GetRootSignatureBindables())
			rootSignatureBindable->AddGraphicsRootSignatureParam(&rootParams);

		state.layout = rootParams.GetLayout();
		state.rootSignature = RootSignature::GetResource(graphics, std::move(rootParams));
	}

	{
		GraphicsPipelineStateParams params = {};

		for (PipelineStateBindable* pipelineStateBindable : state.bindables.GetPipelineStateBindables())
			pipelineStateBindable->AddPipelineStateParam(graphics, &params);

		params.SetRootSignature(state.rootSignature.get());
		params.SetSampleMask(0xffffffff);
		params.SetSampleDesc(1, 0);
		params.SetNumRenderTargets(static_cast<UINT>(pass.GetRenderTargets().size()));

		for (UINT i = 0; i < pass.GetRenderTargets().size(); i++)
			params.SetRenderTargetFormat(i, pass.GetRenderTargets().at(i).resource->GetFormat());

		params.SetDepthStencilFormat(pass.GetDepthStencilView().resource->GetResource(graphics)->GetFormat());

		state.pipelineState = GraphicsPipelineState::GetResource(graphics, std::move(params));
	}
}

void FoliagePass::Prepare(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	m_fields.clear();
	m_draws.clear();

	// also without fields, so that the last frame is right when one appears
	m_previousTime = m_time;
	m_time = std::chrono::duration<float>(std::chrono::steady_clock::now() - m_start).count();

	if (graphics.GetTemporalState().resetHistory)
		m_previousTime = m_time;

	std::vector<std::shared_ptr<const FoliageField>> fields;
	std::vector<FoliageSettings> settings;

	scene.GetRegistry().ForEach<FoliageComponent>([&](Entity, const FoliageComponent& foliage)
		{
			if (!foliage.field || foliage.field->instances.empty())
				return;

			fields.push_back(foliage.field);
			settings.push_back(foliage.settings);
		});

	// plants painted on terrain, scattered here as the ground and the maps change
	{
		std::vector<PaintedFoliageSystem::Field> painted;
		PaintedFoliageSystem::Collect(scene, painted);

		for (PaintedFoliageSystem::Field& field : painted)
		{
			fields.push_back(std::move(field.field));
			settings.push_back(field.settings);
		}
	}

	const bool isUploaded = std::ranges::equal(fields, m_uploaded, {}, {}, &Uploaded::field);

	if (!isUploaded)
		Upload(graphics, commandList, fields);

	if (fields.empty())
		return;

	const CameraComponent& camera = scene.GetActiveCameraComponent();
	DirectX::XMStoreFloat3(&m_cameraPosition, DirectX::XMMatrixInverse(nullptr, camera.view).r[3]);
	m_cameraIndex = camera.cameraIndex;

	CPUProfilerScope profilerScope(graphics.GetProfiler().GetCPUProfiler(), "Foliage cells");

	for (size_t i = 0; i < fields.size(); i++)
	{
		const size_t firstDraw = m_draws.size();

		Foliage::GetDraws(*fields[i], settings[i], camera.frustum, m_cameraPosition, m_draws);

		m_fields.push_back({ settings[i], i, firstDraw, m_draws.size() - firstDraw });
	}
}

void FoliagePass::Upload(Graphics& graphics, CommandList* commandList, const std::vector<std::shared_ptr<const FoliageField>>& fields)
{
	m_uploaded.clear();

	size_t instanceCount = 0;
	size_t vertexCount = 0;

	for (const auto& field : fields)
	{
		Uploaded& uploaded = m_uploaded.emplace_back();
		uploaded.field = field;
		uploaded.firstInstance = static_cast<std::uint32_t>(instanceCount);

		for (const FoliageKind& kind : field->kinds)
		{
			uploaded.firstVertices.push_back(static_cast<std::uint32_t>(vertexCount));
			vertexCount += kind.vertices.size();
		}

		instanceCount += field->instances.size();
	}

	if (fields.empty())
		return;

	FoliageInstance* instances = static_cast<FoliageInstance*>(m_instanceBuffer->Map(graphics, instanceCount));
	FoliageVertex* vertices = static_cast<FoliageVertex*>(m_vertexBuffer->Map(graphics, vertexCount));

	for (const auto& field : fields)
	{
		std::memcpy(instances, field->instances.data(), field->instances.size() * sizeof(FoliageInstance));
		instances += field->instances.size();

		for (const FoliageKind& kind : field->kinds)
		{
			std::memcpy(vertices, kind.vertices.data(), kind.vertices.size() * sizeof(FoliageVertex));
			vertices += kind.vertices.size();
		}
	}

	m_instanceBuffer->Upload(graphics, commandList);
	m_vertexBuffer->Upload(graphics, commandList);
}

void FoliagePass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	if (!m_draws.empty())
		DrawFields(graphics, commandList, *this, m_state, false);
}

bool FoliagePass::HasWindDraws() const
{
	return std::ranges::any_of(m_fields, [](const Field& field) { return field.drawCount > 0 && field.settings.windStrength != 0.0f; });
}

void FoliagePass::DrawFields(Graphics& graphics, CommandList* commandList, RenderPass& pass, DrawState& state, bool onlyWind)
{

	DynamicConstantBuffer::Data& data = m_constants->GetData();

	const auto set = [&](const char* name, float value)
		{
			*data.Get<DynamicConstantBuffer::ElementType::Float>(name) = value;
		};

	const auto setUint = [&](const char* name, unsigned int value)
		{
			*data.Get<DynamicConstantBuffer::ElementType::Uint>(name) = value;
		};

	setUint("cameraTransformIndex", m_cameraIndex);
	set("cameraX", m_cameraPosition.x);
	set("cameraY", m_cameraPosition.y);
	set("cameraZ", m_cameraPosition.z);
	set("time", m_time);
	set("previousTime", m_previousTime);

	commandList->BeginRenderPass(graphics, &pass);

	for (const Field& field : m_fields)
	{
		const Uploaded& uploaded = m_uploaded.at(field.uploaded);
		const FoliageSettings& settings = field.settings;

		if (onlyWind && settings.windStrength == 0.0f)
			continue;

		set("fullDistance", settings.fullDensityDistance);
		set("endDistance", settings.endDistance);
		set("endDensity", std::clamp(settings.endDensity, 0.0f, 1.0f));
		set("fadeDistance", (std::max)(settings.fadeDistance, 0.001f));
		set("windStrength", settings.windStrength);
		set("windSpeed", settings.windSpeed);
		set("roughness", settings.roughness);

		for (size_t i = field.firstDraw; i < field.firstDraw + field.drawCount; i++)
		{
			const Foliage::Draw& draw = m_draws[i];
			const FoliageKind& kind = uploaded.field->kinds.at(draw.kind);

			float height = 0.001f;

			for (const FoliageVertex& vertex : kind.vertices)
				height = (std::max)(height, vertex.position.y);

			setUint("firstInstance", uploaded.firstInstance + draw.firstInstance);
			setUint("firstVertex", uploaded.firstVertices.at(draw.kind));
			set("height", height);
			set("baseRed", kind.baseColor.x);
			set("baseGreen", kind.baseColor.y);
			set("baseBlue", kind.baseColor.z);
			set("tipRed", kind.tipColor.x);
			set("tipGreen", kind.tipColor.y);
			set("tipBlue", kind.tipColor.z);
			m_constants->SetUpdated(true);

			commandList->SetPipelineState(graphics, state.pipelineState.get());
			commandList->SetGraphicsRootSignature(graphics, state.rootSignature.get());

			state.layout.BindToCommandList(graphics, commandList);

			for (CommandListBindable* commandListBindable : state.bindables.GetCommandListBindables())
				commandListBindable->BindToCommandList(graphics, commandList);

			commandList->Draw(graphics, static_cast<unsigned int>(kind.vertices.size()), draw.instanceCount);
		}
	}

	commandList->EndRenderPass(graphics);
}
