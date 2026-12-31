// horizon based ambient occlusion at half of the size of the window.
// Output R: part of the ambient light which arrives, G: depth in view space for the depth aware filters

Texture2D t_normal : register(t2); // camera space, stored as 0..1
Texture2D t_depth : register(t3);

cbuffer ambientOcclusion : register(b0)
{
    uint b_sourceIndex;
    uint b_padding;
    float2 b_direction;
    float2 b_inverseProjectionScale; // 1 / _11 and 1 / _22 of the projection
    float2 b_depthValues; // _33 and _43 of the projection
    float b_radius;
    float b_intensity;
    float b_power;
    float b_fadeDistance;
};

static const uint _directions = 8;
static const uint _steps = 4;
static const float _bias = 0.1f; // cosine above the surface which doesn't count yet
static const float _maxScreenRadius = 0.1f; // of the screen height, limits the cost of near surfaces
static const float _pi2 = 6.28318531f;

float GetViewDepth(float depth)
{
    return b_depthValues.y / (depth - b_depthValues.x);
}

// position in view space of a pixel of the depth buffer
float3 GetViewPosition(int2 pixel, float depth, float2 size)
{
    const float2 uv = (pixel + 0.5f) / size;
    const float z = GetViewDepth(depth);

    return float3((uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f)) * b_inverseProjectionScale * z, z);
}

float4 PSMain(float2 textureCoords : TEXCOORDS, float4 position : SV_POSITION) : SV_TARGET
{
    float2 size;
    t_depth.GetDimensions(size.x, size.y);

    // each pixel of this target stands for the top left one of four of the window
    const int2 pixel = int2(position.xy) * 2;
    const float depth = t_depth.Load(int3(pixel, 0)).r;

    if (depth >= 1.0f)
        return float4(1.0f, 60000.0f, 0.0f, 0.0f);

    const float3 center = GetViewPosition(pixel, depth, size);
    const float3 normal = normalize(t_normal.Load(int3(pixel, 0)).rgb * 2.0f - 1.0f);

    // the radius in pixels of the window
    const float screenRadius = min(b_radius / (center.z * b_inverseProjectionScale.y) * size.y * 0.5f, _maxScreenRadius * size.y);
    const float fade = 1.0f - smoothstep(0.75f * b_fadeDistance, b_fadeDistance, center.z);

    if (screenRadius < 2.0f || fade <= 0.0f)
        return float4(1.0f, center.z, 0.0f, 0.0f);

    // interleaved gradient noise turns the directions and moves the steps, the same in each frame
    const float2 noisePosition = fmod(floor(position.xy), 4.0f);
    const float turn = frac(52.9829189f * frac(dot(noisePosition, float2(0.06711056f, 0.00583715f))));
    const float offset = frac((noisePosition.x + 2.0f * noisePosition.y) * 0.25f + noisePosition.x * 0.0625f);

    float occlusion = 0.0f;

    for (uint i = 0; i < _directions; i++)
    {
        float2 direction;
        sincos((i + turn) * _pi2 / _directions, direction.y, direction.x);

        // the highest horizon along this direction
        float horizon = 0.0f;

        for (uint step = 0; step < _steps; step++)
        {
            // closer together near the center
            const float part = (step + 0.25f + 0.75f * offset) / _steps;
            const int2 samplePixel = pixel + int2(round(direction * max(part * part * screenRadius, step + 1.5f)));

            // nothing is known outside of the screen
            if (any(samplePixel < 0) || any(samplePixel >= int2(size)))
                break;

            const float sampleDepth = t_depth.Load(int3(samplePixel, 0)).r;
            const float3 difference = GetViewPosition(samplePixel, sampleDepth, size) - center;
            const float distanceSquared = max(dot(difference, difference), 0.000001f);

            const float cosine = dot(normal, difference) / sqrt(distanceSquared);
            const float falloff = saturate(1.0f - distanceSquared / (b_radius * b_radius));

            horizon = max(horizon, saturate((cosine - _bias) / (1.0f - _bias)) * falloff);
        }

        occlusion += horizon;
    }

    occlusion = saturate(occlusion / _directions * 2.0f * b_intensity) * fade;

    return float4(pow(1.0f - occlusion, b_power), center.z, 0.0f, 0.0f);
}
