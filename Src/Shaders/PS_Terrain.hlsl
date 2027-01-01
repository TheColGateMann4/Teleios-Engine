// terrain into the G-buffer, as PS_GBuffer of the metalness workflow
#include "Terrain.hlsli"

SamplerState s_layers : register(s0); // wraps
SamplerState s_clamp : register(s1);

// rt0 RGB: diffuse, A: roughness
// rt1 RGB: reflectivity, A: metalness
// rt2 RGB: normal A: flags
struct PSOut
{
    float4 rt0 : SV_TARGET0;
    float4 rt1 : SV_TARGET1;
    float4 rt2 : SV_TARGET2;
};

#define FLAG_WORKFLOW_METALNESS (1 << 0)
#define PICKED_LAYERS 4

static const float _defaultRoughness = 0.9f;

static const float3 _levelColors[8] = {
    { 0.8f, 0.1f, 0.1f }, { 0.9f, 0.5f, 0.05f }, { 0.8f, 0.8f, 0.05f }, { 0.1f, 0.7f, 0.1f },
    { 0.05f, 0.7f, 0.7f }, { 0.1f, 0.2f, 0.85f }, { 0.6f, 0.1f, 0.8f }, { 0.5f, 0.5f, 0.5f }
};

// height in metres at a position in cells, which may lie one cell beyond the tile if there is a neighbor
float GetHeight(TerrainTileData tile, float2 cells)
{
    uint texture = tile.heightTexture;
    float lowest = tile.lowest;
    float range = tile.range;

    int side = -1;

    if (cells.x < 0.0f)
        side = 0;
    else if (cells.x > tile.cells)
        side = 1;
    else if (cells.y < 0.0f)
        side = 2;
    else if (cells.y > tile.cells)
        side = 3;

    if (side >= 0 && tile.neighborTextures[side] != _noTexture)
    {
        texture = tile.neighborTextures[side];
        lowest = tile.neighborLowest[side];
        range = tile.neighborRange[side];

        const float shift = float(tile.cells);
        cells += side == 0 ? float2(shift, 0.0f) : side == 1 ? float2(-shift, 0.0f) : side == 2 ? float2(0.0f, shift) : float2(0.0f, -shift);
    }

    const float2 uv = (cells + 0.5f) / float(tile.cells + 1);

    return lowest + t_textures[NonUniformResourceIndex(texture)].SampleLevel(s_clamp, uv, 0.0f).r * range;
}

// slope along one axis over two cells, over fewer at an edge without a neighbor
float GetSlope(TerrainTileData tile, float2 cells, float2 axis, uint lowSide, uint highSide)
{
    const float along = dot(cells, axis);
    const float low = tile.neighborTextures[lowSide] != _noTexture ? along - 1.0f : max(along - 1.0f, 0.0f);
    const float high = tile.neighborTextures[highSide] != _noTexture ? along + 1.0f : min(along + 1.0f, float(tile.cells));

    const float2 across = cells * (1.0f - axis);

    return (GetHeight(tile, across + axis * high) - GetHeight(tile, across + axis * low)) / ((high - low) * tile.cellSize);
}

PSOut PSMain(VSOut input)
{
    const TerrainTileData tile = t_tiles[input.tile];

#ifdef HOLES
    if (IsHole(tile, input.cells))
        discard;
#endif

    // from the heights and not from the triangles, so that it doesn't change with the level of detail
    const float2 cells = clamp(input.cells, 0.0f, float(tile.cells));
    const float slopeX = GetSlope(tile, cells, float2(1.0f, 0.0f), 0, 1);
    const float slopeZ = GetSlope(tile, cells, float2(0.0f, 1.0f), 2, 3);
    float3 normal = normalize(float3(-slopeX, 1.0f, -slopeZ));

    // weights of all layers
    const float2 tileUv = cells / float(tile.cells);
    float weights[MAX_LAYERS] = { 1, 0, 0, 0, 0, 0, 0, 0 };
    {
        const float4 first = t_textures[NonUniformResourceIndex(tile.weightTextures.x)].SampleLevel(s_clamp, tileUv, 0.0f);
        const float4 second = tile.weightTextures.y != _noTexture
            ? t_textures[NonUniformResourceIndex(tile.weightTextures.y)].SampleLevel(s_clamp, tileUv, 0.0f)
            : float4(0.0f, 0.0f, 0.0f, 0.0f);

        [unroll]
        for (uint i = 0; i < 4; i++)
        {
            weights[i] = first[i];
            weights[i + 4] = second[i];
        }
    }

    // the strongest ones
    uint picked[PICKED_LAYERS];
    float pickedWeights[PICKED_LAYERS];
    uint used = 0;

    [unroll]
    for (uint i = 0; i < PICKED_LAYERS; i++)
    {
        uint best = 0;
        float bestWeight = -1.0f;

        [unroll]
        for (uint layer = 0; layer < MAX_LAYERS; layer++)
            if (!(used & (1u << layer)) && weights[layer] > bestWeight)
            {
                best = layer;
                bestWeight = weights[layer];
            }

        used |= 1u << best;
        picked[i] = best;
        pickedWeights[i] = bestWeight;
    }

    // what the strongest of the others has is taken off, so that nothing jumps when two of them change places
    float left = 0.0f;

    [unroll]
    for (uint layer = 0; layer < MAX_LAYERS; layer++)
        if (!(used & (1u << layer)))
            left = max(left, weights[layer]);

    float total = 0.0f;

    [unroll]
    for (uint i = 0; i < PICKED_LAYERS; i++)
    {
        pickedWeights[i] = max(pickedWeights[i] - left, 0.0f);
        total += pickedWeights[i];
    }

    if (total <= 0.0f)
    {
        pickedWeights[0] = 1.0f;
        total = 1.0f;
    }

    // textures lie along the world, v towards -z, so that they aren't mirrored seen from above
    const float mipScale = exp2(b_mipBias);
    const float2 metres = input.cells * tile.cellSize * float2(1.0f, -1.0f);
    const float2 metresX = ddx(metres) * mipScale;
    const float2 metresY = ddy(metres) * mipScale;

    float3 albedo = 0.0f;
    float3 mapNormal = 0.0f;
    float roughness = 0.0f;
    float metalness = 0.0f;

    [unroll]
    for (uint i = 0; i < PICKED_LAYERS; i++)
    {
        const float weight = pickedWeights[i] / total;

        [branch]
        if (weight > 0.0f)
        {
            const TerrainLayerData layer = tile.layers[picked[i]];
            const float2 uv = layer.uvOffset + metres * layer.inverseRepeat;
            const float2 uvX = metresX * layer.inverseRepeat;
            const float2 uvY = metresY * layer.inverseRepeat;

            float3 color = layer.tint;
            float3 sampledNormal = float3(0.0f, 0.0f, 1.0f);
            float2 surface = float2(_defaultRoughness, 0.0f); // roughness and metalness

            if (layer.albedo != _noTexture)
                color *= t_textures[NonUniformResourceIndex(layer.albedo)].SampleGrad(s_layers, uv, uvX, uvY).rgb;

            if (layer.normal != _noTexture)
                sampledNormal = t_textures[NonUniformResourceIndex(layer.normal)].SampleGrad(s_layers, uv, uvX, uvY).rgb * 2.0f - 1.0f;

            if (layer.orm != _noTexture)
                surface = t_textures[NonUniformResourceIndex(layer.orm)].SampleGrad(s_layers, uv, uvX, uvY).gb;

            albedo += color * weight;
            mapNormal += sampledNormal * weight;
            roughness += surface.x * weight;
            metalness += surface.y * weight;
        }
    }

    // the axes of the textures turned into the plane of the surface
    {
        const float3 tangent = normalize(float3(1.0f, 0.0f, 0.0f) - normal * normal.x);
        const float3 bitangent = cross(tangent, normal); // towards -z on flat ground
        const float3 result = tangent * mapNormal.x + bitangent * mapNormal.y + normal * max(mapNormal.z, 0.001f);

        normal = normalize(result);
    }

    if (b_flags & _flagLevels)
        albedo = _levelColors[input.level % 8];

    if (b_flags & _flagWireframe)
    {
        // the edges of the cells of the node and the diagonal from low to high
        const float3 lines = float3(input.grid, input.grid.x - input.grid.y);
        const float3 distances = abs(frac(lines + 0.5f) - 0.5f) / max(fwidth(lines), 0.0001f);

        albedo = lerp(float3(0.0f, 0.0f, 0.0f), albedo, saturate(min(distances.x, min(distances.y, distances.z)) - 0.25f));
    }

    metalness = saturate(metalness);

    PSOut psout;
    psout.rt0 = float4(saturate(albedo), clamp(roughness, 0.04f, 1.0f));
    psout.rt1 = float4(1.0f, 1.0f, 1.0f, metalness < 0.05f ? 0.0f : metalness);
    psout.rt2 = float4(normalize(mul(normal, input.viewRotation)) * 0.5f + 0.5f, FLAG_WORKFLOW_METALNESS / 255.0f);

    return psout;
}
