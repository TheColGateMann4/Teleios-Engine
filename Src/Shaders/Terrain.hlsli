// shared by the shaders of the terrain. The structs have to match those of TerrainPass
struct TerrainLayerData
{
    uint albedo;
    uint normal;
    uint orm;
    float inverseRepeat;
    float3 tint;
    uint hidesRepetition;
    float2 uvOffset; // of the corner of the tile in repetitions
    float2 padding2;
};

#define MAX_LAYERS 8

struct TerrainTileData
{
    float3 position; // of the low corner
    float cellSize;
    float2 farCorner; // x and z of the high corner
    float lowest; // of a height of 0
    float range;

    uint cells; // per side
    uint gridCells; // of one node
    uint heightTexture;
    uint holeTexture;

    uint2 weightTextures;
    uint layerCount;
    uint padding;

    uint4 neighborTextures; // heights of the tiles beyond -x, +x, -z, +z
    float4 neighborLowest; // in the space of this tile
    float4 neighborRange;

    float4 morphStart[3]; // one for each level
    float4 morphInverse[3];

    TerrainLayerData layers[MAX_LAYERS];
};

struct TerrainNode
{
    uint tile;
    uint x; // first cell
    uint z;
    uint level;
};

StructuredBuffer<TerrainTileData> t_tiles : register(t0, space2);
StructuredBuffer<TerrainNode> t_nodes : register(t1, space2);
Texture2D t_textures[] : register(t0, space3);

static const uint _noTexture = 0xFFFFFFFF;
static const uint _gridCells = 32; // TerrainLod::maxGridCells

static const uint _flagLevels = 1 << 0;
static const uint _flagWireframe = 1 << 1;
static const uint _flagMorph = 1 << 2;

// in the order of the constants of TerrainPass
cbuffer terrainConstants : register(b0)
{
    uint b_cameraTransformIndex;
    uint b_firstNode;
    uint b_flags;
    float b_eyeX;
    float b_eyeZ;
    float b_verticalDistance;
    float b_mipBias;
};

struct VSOut
{
    float2 cells : CELLS; // position in cells of the tile
    float2 grid : GRID; // vertex of the node, for the wireframe
    nointerpolation uint tile : TILE;
    nointerpolation uint level : LEVEL;
    nointerpolation float3x3 viewRotation : VIEW; // of the camera, whose buffer only the vertex shader sees
    float4 position : SV_POSITION;
};

// holes are cells, so this is the same at every level of detail
bool IsHole(TerrainTileData tile, float2 cells)
{
    const int2 cell = clamp(int2(floor(cells)), int2(0, 0), int2(tile.cells - 1, tile.cells - 1));

    return t_textures[NonUniformResourceIndex(tile.holeTexture)].Load(int3(cell, 0)).r > 0.5f;
}
