#include "TerrainPass.h"

#include "Includes/BindablesInclude.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Core/PipelineState.h"
#include "Graphics/Core/RootSignature.h"
#include "Graphics/Bindables/DescriptorHeapBindable.h"
#include "Graphics/Bindables/ParticleBuffer.h"
#include "Graphics/Bindables/Texture.h"
#include "Graphics/Resources/GraphicsTexture.h"
#include "Graphics/Resources/GraphicsBuffer.h"

#include "Scene/Scene.h"
#include "Scene/SceneLimits.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/TerrainComponent.h"
#include "Scene/Components/TransformComponent.h"

#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace
{
	constexpr std::uint32_t noTexture = 0xFFFFFFFF;
	constexpr std::uint32_t gridCells = TerrainLod::maxGridCells;
	constexpr std::uint32_t gridIndexCount = gridCells * gridCells * 6;

	// a shadow view is drawn with a coarser level only while a cell of it covers at most this many texels
	constexpr float shadowTexelsPerCell = 8.0f;

	constexpr std::uint32_t flagLevels = 1 << 0;
	constexpr std::uint32_t flagWireframe = 1 << 1;
	constexpr std::uint32_t flagMorph = 1 << 2;

	// in the order of the cbuffer of Terrain.hlsli, all of one value so that it has no padding
	constexpr const char* uintConstants[] = { "cameraTransformIndex", "firstNode", "flags" };
	constexpr const char* floatConstants[] = { "eyeX", "eyeZ", "verticalDistance", "mipBias" };

	std::uint64_t Combine(std::uint64_t hash, const void* data, size_t size)
	{
		// FNV-1a
		const auto* bytes = static_cast<const std::uint8_t*>(data);

		for (size_t i = 0; i < size; i++)
			hash = (hash ^ bytes[i]) * 0x100000001b3ull;

		return hash;
	}

	DirectX::XMFLOAT3 GetEye(const DirectX::XMMATRIX& view)
	{
		DirectX::XMFLOAT3 eye;
		DirectX::XMStoreFloat3(&eye, DirectX::XMMatrixInverse(nullptr, view).r[3]);

		return eye;
	}

	// textures of each size and format which are kept for later tiles, together with their descriptors
	constexpr size_t maxPooledTextures = 8;
}

TerrainPass::TerrainPass(Graphics& graphics)
	:
	m_tileBuffer(std::make_shared<ParticleBuffer>(graphics, 0, static_cast<unsigned int>(sizeof(TileData)))),
	m_nodeBuffer(std::make_shared<ParticleBuffer>(graphics, 1, static_cast<unsigned int>(sizeof(Node))))
{
	static_assert(sizeof(LayerData) == 48 && sizeof(TileData) == 112 + 8 * TerrainLod::maxLevels + 48 * TerrainTileData::maxLayers && sizeof(Node) == 16);
	static_assert(TerrainLod::maxLevels == 12, "Terrain.hlsli has to match");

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

		m_constants = std::make_shared<RootSignatureConstants>(data, ResourceTargets{ {ShaderVisibilityGraphic::AllShaders, 0} });
	}
}

void TerrainPass::Initialize(Graphics& graphics, Scene& scene)
{
	m_grid = IndexBufferEntry::GetResource(graphics, "TerrainGrid", TerrainLod::MakeGridIndices());

	DepthStencilStateOptions depthStencilOptions = {};
	depthStencilOptions.SetDepthComparisonFunction(ComparisonFunction::LessEqual);

	for (size_t i = 0; i < m_states.size(); i++)
	{
		BindableContainer& bindables = m_states[i].bindables;
		const std::vector<ShaderMacro> macros = i == 0 ? std::vector<ShaderMacro>{} : std::vector<ShaderMacro>{ { L"HOLES" } };

		bindables.AddStaticBindable("cameraBuffer");
		bindables.AddBindable(m_tileBuffer);
		bindables.AddBindable(m_nodeBuffer);
		bindables.AddBindable(m_constants);
		bindables.AddBindable(DescriptorHeapBindable::GetResource({ {ShaderVisibilityGraphic::AllShaders, 0, 3} }));
		bindables.AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_ANISOTROPIC, D3D12_TEXTURE_ADDRESS_MODE_WRAP));
		bindables.AddBindable(StaticSampler::GetResource(graphics, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, { {ShaderVisibilityGraphic::PixelShader, 1} }));
		bindables.AddBindable(Shader::GetResource(graphics, L"VS_Terrain", ShaderType::VertexShader));
		bindables.AddBindable(Shader::GetResource(graphics, L"PS_Terrain", ShaderType::PixelShader, macros));
		bindables.AddBindable(DepthStencilState::GetResource(graphics, depthStencilOptions));
		bindables.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));
		bindables.AddBindable(ViewPort::GetResource(graphics));
		bindables.AddBindable(BlendState::GetResource(graphics, BlendStateOptions{}));
		bindables.AddBindable(RasterizerState::GetResource(graphics, {}, ObjectRasterizerStateOptions{}));

		FoliagePass::BuildState(graphics, *this, m_states[i]);
	}
}

void TerrainPass::InitializeShadows(Graphics& graphics, const RenderPass& shadowPass)
{
	for (size_t i = 0; i < m_shadowStates.size(); i++)
	{
		BindableContainer& bindables = m_shadowStates[i].bindables;

		bindables.AddStaticBindable("cameraBuffer");
		bindables.AddBindable(m_tileBuffer);
		bindables.AddBindable(m_nodeBuffer);
		bindables.AddBindable(m_constants);
		bindables.AddBindable(DescriptorHeapBindable::GetResource({ {ShaderVisibilityGraphic::AllShaders, 0, 3} }));
		bindables.AddBindable(Shader::GetResource(graphics, L"VS_Terrain", ShaderType::VertexShader));

		if (i == 1)
			bindables.AddBindable(Shader::GetResource(graphics, L"PS_TerrainDepth", ShaderType::PixelShader));

		bindables.AddBindable(DepthStencilState::GetResource(graphics, DepthStencilStateOptions{}));
		bindables.AddBindable(PrimitiveTechnology::GetResource(graphics, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE));
		bindables.AddBindable(BlendState::GetResource(graphics, BlendStateOptions{}));

		// a height field is open, so the side which is turned away casts too
		RenderPassRasterizerStateOptions passOptions;
		passOptions.SetIsShadowRasterizer(true);

		ObjectRasterizerStateOptions objectOptions;
		objectOptions.SetCulling(CullingMode::cull_none);

		bindables.AddBindable(RasterizerState::GetResource(graphics, passOptions, objectOptions));

		FoliagePass::BuildState(graphics, shadowPass, m_shadowStates[i]);
	}
}

void TerrainPass::Prepare(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	CPUProfilerScope profilerScope(graphics.GetProfiler().GetCPUProfiler(), "Terrain");

	m_tiles.clear();
	m_tileData.clear();
	m_nodes.clear();
	m_cameraDraws = {};
	m_settings = scene.GetTerrainSettings();

	m_statistics.nodes = 0;
	m_statistics.draws = 0;
	m_statistics.shadowViews = 0;
	m_statistics.shadowNodes = 0;
	m_statistics.changedTiles = 0;

	float changeMilliseconds = 0.0f;

	for (auto& [data, resources] : m_resources)
		resources.isUsed = false;

	scene.GetRegistry().ForEach<TerrainComponent, TransformComponent>([&](Entity, const TerrainComponent& terrain, const TransformComponent& transform)
		{
			if (!terrain.tile)
				return;

			Resources& resources = m_resources[terrain.tile.get()];

			if (!resources.data)
			{
				const auto start = std::chrono::steady_clock::now();

				resources.data = terrain.tile;
				CreateResources(graphics, resources);

				m_statistics.lastTileMilliseconds = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
				m_statistics.longestTileMilliseconds = (std::max)(m_statistics.longestTileMilliseconds, m_statistics.lastTileMilliseconds);
			}
			else if (resources.revision != terrain.tile->changes.GetRevision())
			{
				const auto start = std::chrono::steady_clock::now();

				Update(graphics, resources);

				changeMilliseconds += std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
				m_statistics.changedTiles++;
			}

			resources.isUsed = true;

			DirectX::XMFLOAT3 position;
			DirectX::XMStoreFloat3(&position, transform.GetWorldTransform().r[3]);

			m_tiles.push_back({ &resources, position });
		});

	std::erase_if(m_resources, [&](auto& entry)
		{
			if (entry.second.isUsed)
				return false;

			Release(graphics, entry.second);

			return true;
		});

	m_statistics.tiles = static_cast<unsigned int>(m_tiles.size());

	if (m_statistics.changedTiles != 0)
		m_statistics.lastChangeMilliseconds = changeMilliseconds;

	if (m_tiles.empty())
		return;

	// holes last, so that each view has them in one piece. Otherwise the order of the buffer doesn't matter
	std::ranges::stable_partition(m_tiles, [](const Tile& tile) { return !tile.resources->hasHoles; });

	m_lowest = FLT_MAX;
	m_highest = -FLT_MAX;

	for (const Tile& tile : m_tiles)
	{
		const TerrainLod::HeightBounds& bounds = tile.resources->heights.Get(tile.resources->heights.GetLevelCount() - 1, 0, 0);

		m_lowest = (std::min)(m_lowest, tile.position.y + bounds.lowest);
		m_highest = (std::max)(m_highest, tile.position.y + bounds.highest);
	}

	m_levelDistance = (std::max)(m_settings.levelDistance, TerrainLod::minLevelDistance);

	BuildTileData(m_levelDistance);

	const CameraComponent& camera = scene.GetActiveCameraComponent();

	TerrainLod::View view;
	view.eye = GetEye(camera.view);
	view.verticalDistance = TerrainLod::GetVerticalDistance(view.eye.y, m_lowest, m_highest);
	view.frustum = &camera.frustum;

	m_cameraDraws = Select(view);
	m_cameraIndex = camera.cameraIndex;
	m_mipBias = graphics.IsUpscaled() ? graphics.GetTemporalState().mipBias : 0.0f;
	m_statistics.nodes = m_cameraDraws.solidCount + m_cameraDraws.holeCount;
	m_statistics.draws = static_cast<unsigned int>(m_cameraDraws.solidCount > 0) + static_cast<unsigned int>(m_cameraDraws.holeCount > 0);
}

void TerrainPass::BuildTileData(float levelDistance)
{
	m_tileData.reserve(m_tiles.size());

	for (const Tile& tile : m_tiles)
	{
		const Resources& resources = *tile.resources;
		const TerrainTileData& data = *resources.data;

		TileData& result = m_tileData.emplace_back();
		result = {};
		result.position = tile.position;
		result.cellSize = data.GetCellSize();
		result.farCorner = { tile.position.x + data.size, tile.position.z + data.size };
		result.lowest = data.lowestHeight;
		result.range = data.heightRange;
		result.cells = data.GetCellCount();
		result.gridCells = resources.heights.GetGridCells();
		result.heightTexture = resources.heightTexture.descriptor;
		result.holeTexture = resources.holeTexture.descriptor;
		result.weightTextures[0] = resources.weightTextures[0].descriptor;
		result.weightTextures[1] = resources.weightTextures[1].descriptor;
		result.layerCount = static_cast<std::uint32_t>(data.layers.size());

		const std::uint32_t levelCount = resources.heights.GetLevelCount();
		const TerrainLod::Ranges ranges = TerrainLod::MakeRanges(result.cellSize * static_cast<float>(result.gridCells), levelDistance);

		for (std::uint32_t level = 0; level < TerrainLod::maxLevels; level++)
		{
			const bool isMorphing = level + 1 < levelCount;

			result.morphStart[level] = ranges.morphStart[level];
			result.morphInverse[level] = isMorphing ? 1.0f / (ranges.morphEnd[level] - ranges.morphStart[level]) : 0.0f;
		}

		for (size_t i = 0; i < data.layers.size(); i++)
		{
			const float repeat = data.layers[i].repeatSize;
			const auto getPart = [repeat](float position)
				{
					const double part = static_cast<double>(position) / repeat;
					return static_cast<float>(part - std::floor(part));
				};

			result.layers[i] = resources.layers[i];
			result.layers[i].uvOffset = { getPart(tile.position.x), getPart(-tile.position.z) };
		}
	}

	// tiles which touch, for normals which are the same on both sides of an edge
	{
		const auto getKey = [](float x, float z, float size)
			{
				const std::int64_t gridX = std::llround(static_cast<double>(x) / size * 256.0);
				const std::int64_t gridZ = std::llround(static_cast<double>(z) / size * 256.0);

				return static_cast<std::uint64_t>(gridX) * 0x9E3779B97F4A7C15ull ^ static_cast<std::uint64_t>(gridZ);
			};

		std::unordered_map<std::uint64_t, size_t> corners;

		for (size_t i = 0; i < m_tiles.size(); i++)
			corners.emplace(getKey(m_tiles[i].position.x, m_tiles[i].position.z, m_tiles[i].resources->data->size), i);

		constexpr float offsets[4][2] = { { -1.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, -1.0f }, { 0.0f, 1.0f } };

		for (size_t i = 0; i < m_tiles.size(); i++)
		{
			const Tile& tile = m_tiles[i];
			const float size = tile.resources->data->size;

			for (size_t side = 0; side < 4; side++)
			{
				TileData& result = m_tileData[i];
				result.neighborTextures[side] = noTexture;

				const auto found = corners.find(getKey(tile.position.x + offsets[side][0] * size, tile.position.z + offsets[side][1] * size, size));

				if (found == corners.end())
					continue;

				const Tile& neighbor = m_tiles[found->second];
				const TerrainTileData& data = *neighbor.resources->data;

				// the keys are hashes, so the place is checked too
				if (data.size != size || data.heightSamples != tile.resources->data->heightSamples
					|| std::abs(neighbor.position.x - (tile.position.x + offsets[side][0] * size)) > size / 256.0f
					|| std::abs(neighbor.position.z - (tile.position.z + offsets[side][1] * size)) > size / 256.0f)
					continue;

				result.neighborTextures[side] = neighbor.resources->heightTexture.descriptor;
				result.neighborLowest[side] = neighbor.position.y - tile.position.y + data.lowestHeight;
				result.neighborRange[side] = data.heightRange;
			}
		}
	}
}

TerrainPass::ViewDraws TerrainPass::Select(const TerrainLod::View& view)
{
	ViewDraws result;
	result.first = static_cast<std::uint32_t>(m_nodes.size());
	result.eye = view.eye;
	result.verticalDistance = view.verticalDistance;
	result.isMorphing = view.uniformLevel < 0;

	for (size_t i = 0; i < m_tiles.size(); i++)
	{
		const Resources& resources = *m_tiles[i].resources;
		const TerrainTileData& data = *resources.data;
		const TerrainLod::Ranges ranges = TerrainLod::MakeRanges(data.GetCellSize() * static_cast<float>(resources.heights.GetGridCells()), m_levelDistance);

		m_selected.clear();
		TerrainLod::Select(resources.heights, m_tiles[i].position, data.size, ranges, view, m_selected);

		for (const TerrainLod::Node& node : m_selected)
			m_nodes.push_back({ static_cast<std::uint32_t>(i), node.x, node.z, node.level });

		(resources.hasHoles ? result.holeCount : result.solidCount) += static_cast<std::uint32_t>(m_selected.size());
	}

	return result;
}

std::uint64_t TerrainPass::GetShadowStamp(const ShadowView& view) const
{
	if (!m_settings.castsShadows)
		return 0;

	std::uint64_t stamp = 0;

	for (const Tile& tile : m_tiles)
	{
		const Resources& resources = *tile.resources;
		const float size = resources.data->size;
		const TerrainLod::Node root = { 0, 0, resources.heights.GetLevelCount() - 1 };

		if (!view.frustum.HasInside(TerrainLod::GetNodeBox(resources.heights, tile.position, size, root)))
			continue;

		std::uint64_t hash = 0xcbf29ce484222325ull;
		hash = Combine(hash, &resources.serial, sizeof(resources.serial));
		hash = Combine(hash, &resources.revision, sizeof(resources.revision));
		hash = Combine(hash, &tile.position, sizeof(tile.position));

		stamp += hash;
	}

	// levels of detail of the views with a perspective
	if (stamp != 0 && view.type != ShadowMapType::cascade)
	{
		const float vertical = TerrainLod::GetVerticalDistance(GetEye(view.view).y, m_lowest, m_highest);

		stamp = Combine(Combine(stamp, &vertical, sizeof(vertical)), &m_levelDistance, sizeof(m_levelDistance));
	}

	return stamp;
}

TerrainPass::ViewDraws TerrainPass::AddShadowView(const ShadowView& view)
{
	if (m_tiles.empty() || !m_settings.castsShadows)
		return {};

	TerrainLod::View lodView;
	lodView.eye = GetEye(view.view);
	lodView.verticalDistance = TerrainLod::GetVerticalDistance(lodView.eye.y, m_lowest, m_highest);
	lodView.frustum = &view.frustum;

	// a cascade has texels of one size everywhere, so it needs no distances. The finest level is exactly what the camera
	// sees close to it, which is where shadows are
	if (view.type == ShadowMapType::cascade)
	{
		DirectX::XMFLOAT4X4 projection;
		DirectX::XMStoreFloat4x4(&projection, view.projection);

		const float texelSize = 2.0f / projection._11 / static_cast<float>(SceneLimits::cascadeResolution);
		const float cellSize = m_tiles.front().resources->data->GetCellSize();
		const float cells = (std::max)(1.0f, shadowTexelsPerCell * texelSize / cellSize);

		lodView.uniformLevel = static_cast<int>(std::log2(cells));
	}

	const ViewDraws result = Select(lodView);

	m_statistics.shadowViews++;
	m_statistics.shadowNodes += result.solidCount + result.holeCount;

	return result;
}

void TerrainPass::FinishPrepare(Graphics& graphics, CommandList* commandList)
{
	if (m_nodes.empty())
		return;

	std::memcpy(m_tileBuffer->Map(graphics, m_tileData.size()), m_tileData.data(), m_tileData.size() * sizeof(TileData));
	m_tileBuffer->Upload(graphics, commandList);

	std::memcpy(m_nodeBuffer->Map(graphics, m_nodes.size()), m_nodes.data(), m_nodes.size() * sizeof(Node));
	m_nodeBuffer->Upload(graphics, commandList);
}

void TerrainPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	if (m_cameraDraws.solidCount + m_cameraDraws.holeCount == 0)
		return;

	const std::uint32_t flags = (m_settings.showLevels ? flagLevels : 0) | (m_settings.showWireframe ? flagWireframe : 0);

	commandList->BeginRenderPass(graphics, this);
	Draw(graphics, commandList, m_states, m_cameraDraws, m_cameraIndex, flags, m_mipBias);
	commandList->EndRenderPass(graphics);
}

void TerrainPass::DrawShadow(Graphics& graphics, CommandList* commandList, RenderPass& pass, const ViewDraws& draws, unsigned int cameraIndex)
{
	if (draws.solidCount + draws.holeCount == 0)
		return;

	commandList->BeginRenderPass(graphics, &pass);
	Draw(graphics, commandList, m_shadowStates, draws, cameraIndex, 0, 0.0f);
	commandList->EndRenderPass(graphics);
}

void TerrainPass::Draw(Graphics& graphics, CommandList* commandList, std::array<FoliagePass::DrawState, 2>& states, const ViewDraws& draws,
	unsigned int cameraIndex, std::uint32_t flags, float mipBias)
{
	DynamicConstantBuffer::Data& data = m_constants->GetData();

	*data.Get<DynamicConstantBuffer::ElementType::Uint>("cameraTransformIndex") = cameraIndex;
	*data.Get<DynamicConstantBuffer::ElementType::Uint>("flags") = flags | (draws.isMorphing ? flagMorph : 0);
	*data.Get<DynamicConstantBuffer::ElementType::Float>("eyeX") = draws.eye.x;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("eyeZ") = draws.eye.z;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("verticalDistance") = draws.verticalDistance;
	*data.Get<DynamicConstantBuffer::ElementType::Float>("mipBias") = mipBias;

	const unsigned int startIndex = static_cast<unsigned int>(m_grid->GetEntryInfo()->elementOffset);

	for (size_t i = 0; i < states.size(); i++)
	{
		const std::uint32_t count = i == 0 ? draws.solidCount : draws.holeCount;

		if (count == 0)
			continue;

		*data.Get<DynamicConstantBuffer::ElementType::Uint>("firstNode") = draws.first + (i == 0 ? 0 : draws.solidCount);
		m_constants->SetUpdated(true);

		FoliagePass::DrawState& state = states[i];

		commandList->SetPipelineState(graphics, state.pipelineState.get());
		commandList->SetGraphicsRootSignature(graphics, state.rootSignature.get());

		state.layout.BindToCommandList(graphics, commandList);

		for (CommandListBindable* commandListBindable : state.bindables.GetCommandListBindables())
			commandListBindable->BindToCommandList(graphics, commandList);

		m_grid->BindToCommandList(graphics, commandList);

		commandList->DrawIndexed(graphics, gridIndexCount, 0, startIndex, count);
	}
}

const TerrainStatistics& TerrainPass::GetStatistics() const
{
	return m_statistics;
}

void TerrainPass::CreateResources(Graphics& graphics, Resources& resources)
{
	const TerrainTileData& data = *resources.data;

	data.Validate();

	resources.serial = m_nextSerial++;
	resources.revision = data.changes.GetRevision();
	resources.heights = TerrainLod::NodeHeights(data, TerrainLod::GetGridCells(data.GetCellCount()));
	resources.hasHoles = std::ranges::any_of(data.holes, [](std::uint8_t bits) { return bits != 0; });

	resources.heightTexture = CreateTexture(graphics, data.heightSamples, DXGI_FORMAT_R16_UNORM);
	resources.holeTexture = CreateTexture(graphics, data.GetCellCount(), DXGI_FORMAT_R8_UNORM);
	resources.weightTextures[0] = CreateTexture(graphics, data.weightResolution, DXGI_FORMAT_R8G8B8A8_UNORM);

	if (data.layers.size() > 4)
		resources.weightTextures[1] = CreateTexture(graphics, data.weightResolution, DXGI_FORMAT_R8G8B8A8_UNORM);

	Upload(graphics, resources, { 0, 0, data.heightSamples, data.heightSamples }, { 0, 0, data.weightResolution, data.weightResolution },
		{ 0, 0, data.GetCellCount(), data.GetCellCount() });

	for (size_t i = 0; i < data.layers.size(); i++)
	{
		const TerrainLayer& layer = data.layers[i];
		LayerData& result = resources.layers[i];

		result = {};
		result.inverseRepeat = 1.0f / layer.repeatSize;
		result.tint = layer.tint;
		result.hidesRepetition = layer.hidesRepetition;
		result.albedo = LoadLayerTexture(graphics, resources, layer.albedoTexture, TextureType::texture_albedo);
		result.normal = LoadLayerTexture(graphics, resources, layer.normalTexture, TextureType::texture_normal);
		result.orm = LoadLayerTexture(graphics, resources, layer.ormTexture, TextureType::texture_metalness_roughness);
	}
}

void TerrainPass::Update(Graphics& graphics, Resources& resources)
{
	const TerrainTileData& data = *resources.data;
	const GridChangeLog<3>::Rects changed = data.changes.GetSince(resources.revision);
	const GridRect& heights = changed[static_cast<size_t>(TerrainGrid::Heights)];
	const GridRect& holes = changed[static_cast<size_t>(TerrainGrid::Holes)];

	resources.revision = data.changes.GetRevision();

	if (!heights.IsEmpty())
		resources.heights.Update(data, heights);

	if (!holes.IsEmpty())
		resources.hasHoles = std::ranges::any_of(data.holes, [](std::uint8_t bits) { return bits != 0; });

	Upload(graphics, resources, heights, changed[static_cast<size_t>(TerrainGrid::Weights)], holes);
}

void TerrainPass::Upload(Graphics& graphics, Resources& resources, const GridRect& heights, const GridRect& weights, const GridRect& holes)
{
	const TerrainTileData& data = *resources.data;
	std::vector<TextureCopy> copies;

	if (!heights.IsEmpty())
		copies.push_back({ &resources.heightTexture, heights, 2, [&data, heights](std::uint32_t row, std::uint8_t* target)
			{
				std::memcpy(target, data.heights.data() + size_t{ heights.z + row } * data.heightSamples + heights.x, size_t{ heights.width } * 2);
			} });

	// one byte for each cell
	if (!holes.IsEmpty())
		copies.push_back({ &resources.holeTexture, holes, 1, [&data, holes](std::uint32_t row, std::uint8_t* target)
			{
				for (std::uint32_t x = 0; x < holes.width; x++)
					target[x] = data.IsHoleCell(holes.x + x, holes.z + row) ? 255 : 0;
			} });

	// the weights of four layers in each texture
	for (size_t texture = 0; texture < resources.weightTextures.size(); texture++)
	{
		if (weights.IsEmpty() || !resources.weightTextures[texture].texture)
			continue;

		copies.push_back({ &resources.weightTextures[texture], weights, 4, [&data, weights, texture](std::uint32_t row, std::uint8_t* target)
			{
				const size_t texelCount = size_t{ data.weightResolution } * data.weightResolution;
				const size_t first = size_t{ weights.z + row } * data.weightResolution + weights.x;

				// whole texels at a time, as upload memory doesn't like scattered writes
				const std::uint8_t* sources[4] = {};

				for (size_t channel = 0; channel < 4 && texture * 4 + channel < data.layers.size(); channel++)
					sources[channel] = data.weights.data() + (texture * 4 + channel) * texelCount + first;

				for (std::uint32_t x = 0; x < weights.width; x++)
				{
					std::uint32_t texel = 0;

					for (std::uint32_t channel = 0; channel < 4; channel++)
						if (sources[channel] != nullptr)
							texel |= static_cast<std::uint32_t>(sources[channel][x]) << (8 * channel);

					std::memcpy(target + size_t{ x } * 4, &texel, sizeof(texel));
				}
			} });
	}

	Copy(graphics, copies);
}

void TerrainPass::Copy(Graphics& graphics, std::span<const TextureCopy> copies)
{
	if (copies.empty())
		return;

	const auto align = [](size_t value, size_t alignment) { return (value + alignment - 1) / alignment * alignment; };

	std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints;
	size_t size = 0;

	for (const TextureCopy& copy : copies)
	{
		D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint = footprints.emplace_back();
		footprint.Offset = align(size, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
		footprint.Footprint.Format = copy.texture->texture->GetFormat();
		footprint.Footprint.Width = copy.rect.width;
		footprint.Footprint.Height = copy.rect.depth;
		footprint.Footprint.Depth = 1;
		footprint.Footprint.RowPitch = static_cast<UINT>(align(size_t{ copy.rect.width } * copy.texelSize, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT));

		size = footprint.Offset + size_t{ footprint.Footprint.RowPitch } * copy.rect.depth;
	}

	std::shared_ptr<GraphicsBuffer> buffer = std::make_shared<GraphicsBuffer>(graphics, static_cast<unsigned int>(size), 1, GraphicsResource::CPUAccess::write);

	{
		std::uint8_t* mapped = static_cast<std::uint8_t*>(buffer->Map(graphics));

		for (size_t i = 0; i < copies.size(); i++)
			for (std::uint32_t row = 0; row < copies[i].rect.depth; row++)
				copies[i].writeRow(row, mapped + footprints[i].Offset + size_t{ row } * footprints[i].Footprint.RowPitch);

		buffer->UnMap(0, size);
	}

	CommandList* commandList = graphics.GetRenderer().GetPipeline().GetGraphicCommandList();

	commandList->SetResourceState(graphics, buffer.get(), D3D12_RESOURCE_STATE_COPY_SOURCE);

	for (size_t i = 0; i < copies.size(); i++)
	{
		GraphicsTexture& texture = *copies[i].texture->texture;

		commandList->SetResourceState(graphics, &texture, D3D12_RESOURCE_STATE_COPY_DEST);
		commandList->CopyBufferToTextureRegion(graphics, texture.GetResource(), copies[i].rect.x, copies[i].rect.z, buffer->GetResource(), footprints[i]);
		commandList->SetResourceState(graphics, &texture, texture.GetResourceTargetState());
	}

	graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(buffer));
}

TerrainPass::GeneratedTexture TerrainPass::CreateTexture(Graphics& graphics, unsigned int size, DXGI_FORMAT format)
{
	// one of a released tile, with its descriptor
	{
		std::vector<GeneratedTexture>& pooled = m_texturePool->textures;

		const auto found = std::ranges::find_if(pooled, [&](const GeneratedTexture& texture)
			{
				return texture.texture->GetDimensions().width == size && texture.texture->GetFormat() == format;
			});

		if (found != pooled.end())
		{
			GeneratedTexture result = std::move(*found);
			pooled.erase(found);

			return result;
		}
	}

	GeneratedTexture result;
	result.texture = std::make_shared<GraphicsTexture>(graphics, GraphicsTextureDimensions(size, size, 1), format,
		GraphicsTexture::CPUAccess::notavailable, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, D3D12_RESOURCE_FLAG_NONE);

	D3D12_SHADER_RESOURCE_VIEW_DESC viewDesc = {};
	viewDesc.Format = format;
	viewDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	viewDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	viewDesc.Texture2D.MipLevels = 1;

	graphics.GetDescriptorHeap().RequestMoreSpace();
	graphics.GetDescriptorHeap().Update(graphics);

	result.descriptor = graphics.GetDescriptorHeap().GetNextHandle().offsetInDescriptorFromStart;
	graphics.GetDescriptorHeap().CreateShaderResourceView(graphics, result.descriptor, result.texture->GetResource(), &viewDesc);

	return result;
}

std::uint32_t TerrainPass::LoadLayerTexture(Graphics& graphics, Resources& resources, const std::string& path, TextureType type)
{
	if (path.empty())
		return noTexture;

	std::shared_ptr<Texture> texture = Texture::GetResource(graphics, path.c_str(), type);
	texture->InitializeGraphicResources(graphics, graphics.GetRenderer().GetPipeline());

	graphics.GetDescriptorHeap().Update(graphics);
	static_cast<DescriptorBindable&>(*texture).Initialize(graphics);

	const std::uint32_t descriptor = texture->GetOffsetInDescriptor();
	resources.layerTextures.push_back(std::move(texture));

	return descriptor;
}

void TerrainPass::Release(Graphics& graphics, Resources& resources)
{
	FrameResourceDeleter& deleter = *graphics.GetFrameResourceDeleter();

	// frames in flight still read them
	if (!resources.layerTextures.empty())
		deleter.DeleteResource(graphics, std::move(resources.layerTextures));

	for (GeneratedTexture* texture : { &resources.heightTexture, &resources.holeTexture, &resources.weightTextures[0], &resources.weightTextures[1] })
	{
		if (!texture->texture)
			continue;

		// back into the pool once no frame reads it anymore, together with the descriptor
		const auto recycle = [pool = std::weak_ptr<TexturePool>(m_texturePool), heap = &graphics.GetDescriptorHeap()](GeneratedTexture* released)
			{
				const std::unique_ptr<GeneratedTexture> owner(released);

				if (const std::shared_ptr<TexturePool> target = pool.lock())
				{
					const auto isAlike = [&](const GeneratedTexture& pooled)
						{
							return pooled.texture->GetDimensions().width == owner->texture->GetDimensions().width
								&& pooled.texture->GetFormat() == owner->texture->GetFormat();
						};

					if (static_cast<size_t>(std::ranges::count_if(target->textures, isAlike)) < maxPooledTextures)
					{
						target->textures.push_back(std::move(*owner));
						return;
					}
				}

				heap->Free(owner->descriptor);
			};

		deleter.DeleteResource(graphics, std::shared_ptr<GeneratedTexture>(new GeneratedTexture(std::move(*texture)), recycle));
	}
}
