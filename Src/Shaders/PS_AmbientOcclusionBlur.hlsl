// one direction of a blur which doesn't cross edges in depth, it removes the noise pattern of the occlusion

Texture2D t_textures[] : register(t0);

cbuffer ambientOcclusion : register(b0)
{
    uint b_sourceIndex;
    uint b_padding;
    float2 b_direction;
    float2 b_inverseProjectionScale;
    float2 b_depthValues;
    float b_radius;
    float b_intensity;
    float b_power;
    float b_fadeDistance;
};

float4 PSMain(float2 textureCoords : TEXCOORDS, float4 position : SV_POSITION) : SV_TARGET
{
    const int2 pixel = int2(position.xy);
    const float2 center = t_textures[b_sourceIndex].Load(int3(pixel, 0)).rg;

    float2 size;
    t_textures[b_sourceIndex].GetDimensions(size.x, size.y);

    float occlusion = center.r;
    float totalWeight = 1.0f;

    for (int i = -3; i <= 3; i++)
    {
        if (i == 0)
            continue;

        const int2 samplePixel = clamp(pixel + i * int2(b_direction), int2(0, 0), int2(size) - 1);
        const float2 value = t_textures[b_sourceIndex].Load(int3(samplePixel, 0)).rg;

        const float depthWeight = saturate(1.0f - abs(value.g - center.g) / (0.03f * center.g + 0.02f));
        const float weight = exp(-i * i / 8.0f) * depthWeight;

        occlusion += value.r * weight;
        totalWeight += weight;
    }

    return float4(occlusion / totalWeight, center.g, 0.0f, 0.0f);
}
