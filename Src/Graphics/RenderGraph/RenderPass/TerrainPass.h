#pragma once
#include "RenderPass.h"
#include "FoliagePass.h"
#include "Graphics/Bindables/TextureSettings.h"
#include "Scene/TerrainSettings.h"
#include "Terrain/TerrainLod.h"

#include <span>
#include <unordered_map>

class ParticleBuffer;
class IndexBufferEntry;
class GraphicsTexture;
class Texture;
class RootSignatureConstants;
struct ShadowView;

// draws the TerrainComponents into the G-buffer, after the meshes, with a depth test of its own, and for ShadowPass
// into the shadow maps. See TerrainLod for the levels of detail
class TerrainPass : public RenderPass
{
public:
	// nodes of one view in the node buffer, tiles without holes first
	struct ViewDraws
	{
		std::uint32_t first = 0;
		std::uint32_t solidCount = 0;
		std::uint32_t holeCount = 0;
		DirectX::XMFLOAT3 eye = {};
		float verticalDistance = 0.0f;
		bool isMorphing = true;
	};

public:
	TerrainPass(Graphics& graphics);
	virtual ~TerrainPass() = default;

	virtual void Initialize(Graphics& graphics, Scene& scene) override;

	// the shadow maps are drawn into targets of that pass
	void InitializeShadows(Graphics& graphics, const RenderPass& shadowPass);

public: // every frame, in this order and outside of render passes
	// gets the textures of new tiles, uploads what changed in others, releases those of removed ones and chooses the nodes of the camera
	void Prepare(Graphics& graphics, CommandList* commandList, Scene& scene);

	// differs when a view has to be drawn again because of terrain. 0 without terrain in it
	std::uint64_t GetShadowStamp(const ShadowView& view) const;

	// chooses the nodes of a view, which depends on that view alone
	ViewDraws AddShadowView(const ShadowView& view);

	// uploads the nodes of all views
	void FinishPrepare(Graphics& graphics, CommandList* commandList);

public:
	// into the targets of 'pass', which has its view port bound
	void DrawShadow(Graphics& graphics, CommandList* commandList, RenderPass& pass, const ViewDraws& draws, unsigned int cameraIndex);

	const TerrainStatistics& GetStatistics() const;

protected:
	virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override;

private:
	// as Terrain.hlsli has them
	struct LayerData
	{
		std::uint32_t albedo;
		std::uint32_t normal;
		std::uint32_t orm;
		float inverseRepeat;
		DirectX::XMFLOAT3 tint;
		std::uint32_t hidesRepetition;
		DirectX::XMFLOAT2 uvOffset;
		DirectX::XMFLOAT2 padding2;
	};

	struct TileData
	{
		DirectX::XMFLOAT3 position;
		float cellSize;
		DirectX::XMFLOAT2 farCorner;
		float lowest;
		float range;
		std::uint32_t cells;
		std::uint32_t gridCells;
		std::uint32_t heightTexture;
		std::uint32_t holeTexture;
		std::uint32_t weightTextures[2];
		std::uint32_t layerCount;
		std::uint32_t padding;
		std::uint32_t neighborTextures[4];
		float neighborLowest[4];
		float neighborRange[4];
		float morphStart[TerrainLod::maxLevels];
		float morphInverse[TerrainLod::maxLevels];
		LayerData layers[TerrainTileData::maxLayers];
	};

	struct Node
	{
		std::uint32_t tile;
		std::uint32_t x;
		std::uint32_t z;
		std::uint32_t level;
	};

	struct GeneratedTexture
	{
		std::shared_ptr<GraphicsTexture> texture;
		std::uint32_t descriptor = 0xFFFFFFFF;
	};

	// textures of released tiles, which no frame reads anymore, for the next ones
	struct TexturePool
	{
		std::vector<GeneratedTexture> textures;
	};

	// a part of a texture and what goes into it, row by row
	struct TextureCopy
	{
		const GeneratedTexture* texture = nullptr;
		GridRect rect;
		std::uint32_t texelSize = 0; // bytes
		std::function<void(std::uint32_t row, std::uint8_t* target)> writeRow; // 'row' counts from the start of 'rect'
	};

	// of one TerrainTileData, shared by all components which have it
	struct Resources
	{
		std::shared_ptr<const TerrainTileData> data; // kept, so that its address isn't reused
		TerrainLod::NodeHeights heights;
		GeneratedTexture heightTexture;
		GeneratedTexture holeTexture;
		std::array<GeneratedTexture, 2> weightTextures;
		std::vector<std::shared_ptr<Texture>> layerTextures;
		std::array<LayerData, TerrainTileData::maxLayers> layers = {};
		bool hasHoles = false;
		bool isUsed = false;
		std::uint64_t serial = 0;
		std::uint64_t revision = 0; // of the changes of the data, which the textures have
	};

	// a component in this frame
	struct Tile
	{
		const Resources* resources = nullptr;
		DirectX::XMFLOAT3 position = {};
	};

private:
	void CreateResources(Graphics& graphics, Resources& resources);
	// the parts which changed since the textures were written
	void Update(Graphics& graphics, Resources& resources);
	// parts of the textures of a tile, in samples, texels and cells
	void Upload(Graphics& graphics, Resources& resources, const GridRect& heights, const GridRect& weights, const GridRect& holes);
	GeneratedTexture CreateTexture(Graphics& graphics, unsigned int size, DXGI_FORMAT format);
	// through one buffer for all of them
	void Copy(Graphics& graphics, std::span<const TextureCopy> copies);
	std::uint32_t LoadLayerTexture(Graphics& graphics, Resources& resources, const std::string& path, TextureType type);
	void Release(Graphics& graphics, Resources& resources);

	void BuildTileData(float levelDistance);
	ViewDraws Select(const TerrainLod::View& view);
	void Draw(Graphics& graphics, CommandList* commandList, std::array<FoliagePass::DrawState, 2>& states, const ViewDraws& draws,
		unsigned int cameraIndex, std::uint32_t flags, float mipBias);

private:
	std::array<FoliagePass::DrawState, 2> m_states; // without and with holes
	std::array<FoliagePass::DrawState, 2> m_shadowStates;

	std::shared_ptr<ParticleBuffer> m_tileBuffer;
	std::shared_ptr<ParticleBuffer> m_nodeBuffer;
	std::shared_ptr<RootSignatureConstants> m_constants;
	std::shared_ptr<IndexBufferEntry> m_grid;

	std::shared_ptr<TexturePool> m_texturePool = std::make_shared<TexturePool>();
	std::unordered_map<const TerrainTileData*, Resources> m_resources;
	std::uint64_t m_nextSerial = 1;

	std::vector<Tile> m_tiles;
	std::vector<TileData> m_tileData;
	std::vector<Node> m_nodes; // of all views
	std::vector<TerrainLod::Node> m_selected;
	float m_lowest = 0.0f; // slab of all terrain
	float m_highest = 0.0f;
	float m_levelDistance = TerrainLod::defaultLevelDistance;

	TerrainSettings m_settings;
	ViewDraws m_cameraDraws;
	unsigned int m_cameraIndex = 0;
	float m_mipBias = 0.0f;
	TerrainStatistics m_statistics;
};
