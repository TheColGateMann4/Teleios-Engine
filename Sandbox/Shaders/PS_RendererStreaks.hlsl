// of AfterUpscaling, added to the output: bright places get long horizontal streaks, as with an anamorphic lens
#include "Effect.hlsli"

cbuffer constants : register(b0)
{
    float3 b_tint;
    float b_strength;
    float b_threshold;
    float b_length; // in parts of the width
};

// close enough together that a small bright spot gives a line, not dots
static const int sampleCount = 48;

float4 PSMain(EffectInput input) : SV_TARGET
{
    float3 sum = 0.0f;

    for (int i = -sampleCount; i <= sampleCount; i++)
    {
        const float part = i / (float)sampleCount;
        const float2 uv = input.uv + float2(part * b_length, 0.0f);
        const float3 color = t_sceneColor.SampleLevel(s_linear, uv, 0.0f).rgb;

        sum += max(color - b_threshold, 0.0f) * pow(1.0f - abs(part), 2.0f);
    }

    return float4(sum * b_tint * b_strength / sampleCount * 4.0f, 0.0f);
}
