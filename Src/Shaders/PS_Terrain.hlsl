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

// of layers which hide their repetition: size of the noise, in waves for each repetition, and its number of shifts
static const float _noiseFrequency = 0.15f;
static const float _bandCount = 8.0f;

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

float GetRandom(int2 corner)
{
    uint value = (uint(corner.x) * 0x9E3779B1u) ^ (uint(corner.y) * 0x85EBCA77u);
    value = (value ^ (value >> 15)) * 0x2C1B3C6Du;
    value = (value ^ (value >> 12)) * 0x297A2D39u;

    return float((value ^ (value >> 15)) & 0xFFFFu) / 65535.0f;
}

// smooth, from 0 to 1
float GetNoise(float2 position)
{
    const int2 corner = int2(floor(position));
    const float2 part = smoothstep(0.0f, 1.0f, frac(position));

    return lerp(
        lerp(GetRandom(corner), GetRandom(corner + int2(1, 0)), part.x),
        lerp(GetRandom(corner + int2(0, 1)), GetRandom(corner + int2(1, 1)), part.x), part.y);
}

// how a texture lies on the ground
struct LayerPlace
{
    float2 uv;
    float2 uvX; // change of uv to the next pixel
    float2 uvY;
    float2 turn; // cosine and sine
};

float2 Turn(float2 value, float2 turn)
{
    return float2(value.x * turn.x - value.y * turn.y, value.x * turn.y + value.y * turn.x);
}

LayerPlace GetTurnedPlace(float2 uv, float2 uvX, float2 uvY, float band)
{
    LayerPlace place;
    sincos(band * 2.4f, place.turn.y, place.turn.x);
    place.uv = Turn(uv, place.turn) + sin(float2(3.0f, 7.0f) * band);
    place.uvX = Turn(uvX, place.turn);
    place.uvY = Turn(uvY, place.turn);

    return place;
}

float4 SampleLayer(uint texture, LayerPlace place)
{
    return t_textures[NonUniformResourceIndex(texture)].SampleGrad(s_layers, place.uv, place.uvX, place.uvY);
}

struct LayerSurface
{
    float3 color;
    float3 normal;
    float2 surface; // roughness and metalness
};

LayerSurface ReadLayer(TerrainLayerData layer, LayerPlace place)
{
    LayerSurface result = { layer.tint, float3(0.0f, 0.0f, 1.0f), float2(_defaultRoughness, 0.0f) };

    if (layer.albedo != _noTexture)
        result.color *= SampleLayer(layer.albedo, place).rgb;

    if (layer.normal != _noTexture)
    {
        result.normal = SampleLayer(layer.normal, place).rgb * 2.0f - 1.0f;
        result.normal.xy = Turn(result.normal.xy, float2(place.turn.x, -place.turn.y)); // back to the axes of the world
    }

    if (layer.orm != _noTexture)
        result.surface = SampleLayer(layer.orm, place).gb;

    return result;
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
            const float2 uvX = metresX * layer.inverseRepeat;
            const float2 uvY = metresY * layer.inverseRepeat;
            LayerSurface result;

            // repetitions show when a texture lies in the same way everywhere. Here each band of a noise has its own
            // turn and shift, and neighboring bands are blended. All of it follows the world, so that it goes on in the next tile
            [branch]
            if (layer.hidesRepetition)
            {
                const float2 world = (tile.position.xz + input.cells * tile.cellSize) * layer.inverseRepeat;
                const float2 uv = world * float2(1.0f, -1.0f);
                const float band = GetNoise(world * _noiseFrequency) * _bandCount;
                const float blend = smoothstep(0.25f, 0.75f, frac(band));

                result = ReadLayer(layer, GetTurnedPlace(uv, uvX, uvY, floor(band)));

                [branch]
                if (blend > 0.0f)
                {
                    const LayerSurface next = ReadLayer(layer, GetTurnedPlace(uv, uvX, uvY, floor(band) + 1.0f));

                    result.color = lerp(result.color, next.color, blend);
                    result.normal = lerp(result.normal, next.normal, blend);
                    result.surface = lerp(result.surface, next.surface, blend);
                }
            }
            else
            {
                const LayerPlace place = { layer.uvOffset + metres * layer.inverseRepeat, uvX, uvY, float2(1.0f, 0.0f) };
                result = ReadLayer(layer, place);
            }

            albedo += result.color * weight;
            mapNormal += result.normal * weight;
            roughness += result.surface.x * weight;
            metalness += result.surface.y * weight;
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
