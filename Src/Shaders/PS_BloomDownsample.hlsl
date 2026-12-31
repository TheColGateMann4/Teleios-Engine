#include "Bloom.hlsli"

Texture2D t_textures[] : register(t0);
SamplerState s_sampler : register(s0);

cbuffer bloom : register(b0)
{
    uint b_sourceIndex;
    uint b_prefilter; // the first level reads the scene
    float2 b_sourceTexelSize;
    float b_exposureScale;
    float b_threshold;
    float b_knee;
    float b_scatter;
};

float3 Read(float2 textureCoords, float x, float y)
{
    float3 color = t_textures[b_sourceIndex].SampleLevel(s_sampler, textureCoords + float2(x, y) * b_sourceTexelSize, 0.0f).rgb;

    if (b_prefilter)
    {
        // max and min also replace NaN and infinity, which would spread over the whole picture
        color = min(max(color, 0.0f) * b_exposureScale, 64000.0f);
        color = GetBright(color, b_threshold, b_knee);
    }

    return color;
}

// weight of a group of samples. In the first level bright groups count less, so that
// single bright pixels don't flicker as large glows
float GetWeight(float3 color)
{
    return b_prefilter ? 1.0f / (1.0f + dot(color, float3(0.2126f, 0.7152f, 0.0722f))) : 1.0f;
}

// 13 samples in five overlapping squares
float4 PSMain(float2 textureCoords : TEXCOORDS) : SV_TARGET
{
    const float3 a = Read(textureCoords, -2.0f, -2.0f);
    const float3 b = Read(textureCoords, 0.0f, -2.0f);
    const float3 c = Read(textureCoords, 2.0f, -2.0f);
    const float3 d = Read(textureCoords, -2.0f, 0.0f);
    const float3 e = Read(textureCoords, 0.0f, 0.0f);
    const float3 f = Read(textureCoords, 2.0f, 0.0f);
    const float3 g = Read(textureCoords, -2.0f, 2.0f);
    const float3 h = Read(textureCoords, 0.0f, 2.0f);
    const float3 i = Read(textureCoords, 2.0f, 2.0f);
    const float3 j = Read(textureCoords, -1.0f, -1.0f);
    const float3 k = Read(textureCoords, 1.0f, -1.0f);
    const float3 l = Read(textureCoords, -1.0f, 1.0f);
    const float3 m = Read(textureCoords, 1.0f, 1.0f);

    const float3 groups[5] =
    {
        (j + k + l + m) * 0.25f,
        (a + b + d + e) * 0.25f,
        (b + c + e + f) * 0.25f,
        (d + e + g + h) * 0.25f,
        (e + f + h + i) * 0.25f
    };
    const float weights[5] = { 0.5f, 0.125f, 0.125f, 0.125f, 0.125f };

    float3 color = 0.0f;
    float totalWeight = 0.0f;

    for (uint group = 0; group < 5; group++)
    {
        const float weight = weights[group] * GetWeight(groups[group]);

        color += groups[group] * weight;
        totalWeight += weight;
    }

    return float4(color / totalWeight, 1.0f);
}
