// a node of the quadtree of a tile, see TerrainLod. Without vertex buffers: SV_VertexID is the vertex of the grid
#include "Terrain.hlsli"

struct CameraData
{
    row_major matrix view;
    row_major matrix projection;
};

cbuffer cameraTransforms : register(b1)
{
    CameraData cameras[128]; // has to match SceneLimits::maxCameraSlots
};

// of a sample. Those of the far edge take the far corner, so that neighbors get exactly the same position
float3 GetSamplePosition(TerrainTileData tile, uint2 samplePoint)
{
    const float height = t_textures[NonUniformResourceIndex(tile.heightTexture)].Load(int3(samplePoint, 0)).r;

    return float3(
        samplePoint.x == tile.cells ? tile.farCorner.x : tile.position.x + samplePoint.x * tile.cellSize,
        tile.position.y + (tile.lowest + height * tile.range),
        samplePoint.y == tile.cells ? tile.farCorner.y : tile.position.z + samplePoint.y * tile.cellSize);
}

VSOut VSMain(uint vertexID : SV_VertexID, uint instanceID : SV_InstanceID)
{
    const TerrainNode node = t_nodes[b_firstNode + instanceID];
    const TerrainTileData tile = t_tiles[node.tile];

    // tiles with fewer cells than the grid get triangles without area beyond their edge
    const uint2 grid = min(uint2(vertexID % (_gridCells + 1), vertexID / (_gridCells + 1)), tile.gridCells.xx);
    const uint2 origin = uint2(node.x, node.z);
    const uint2 own = origin + (grid << node.level);
    const uint2 target = origin + ((grid & ~1u) << node.level);

    const float3 fine = GetSamplePosition(tile, own);
    const float2 offset = fine.xz - float2(b_eyeX, b_eyeZ);
    const float eyeDistance = sqrt(offset.x * offset.x + offset.y * offset.y + b_verticalDistance * b_verticalDistance);
    const float morph = (b_flags & _flagMorph) != 0
        ? saturate((eyeDistance - tile.morphStart[node.level / 4][node.level % 4]) * tile.morphInverse[node.level / 4][node.level % 4])
        : 0.0f;

    // not lerp, so that both ends are exact
    const float3 position = fine * (1.0f - morph) + GetSamplePosition(tile, target) * morph;

    VSOut vsout;
    vsout.cells = lerp(float2(own), float2(target), morph);
    vsout.grid = float2(grid);
    vsout.tile = node.tile;
    vsout.level = node.level;
    vsout.viewRotation = (float3x3)cameras[b_cameraTransformIndex].view;
    vsout.position = mul(mul(float4(position, 1.0f), cameras[b_cameraTransformIndex].view), cameras[b_cameraTransformIndex].projection);

    return vsout;
}
