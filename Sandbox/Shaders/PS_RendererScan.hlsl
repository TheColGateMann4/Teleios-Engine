// of AfterPostProcess, multiplied with the finished picture: dark corners and scan lines
#include "Effect.hlsli"

cbuffer constants : register(b0)
{
    float b_vignette; // 0 to 1
    float b_lines; // 0 to 1
    float b_lineHeight; // in pixels
};

float4 PSMain(EffectInput input) : SV_TARGET
{
    const float corner = smoothstep(0.45f, 1.35f, length((input.uv - 0.5f) * 2.0f));
    const float stripe = 0.5f + 0.5f * cos(input.uv.y * b_targetSize.y / b_lineHeight * 6.2831853f);

    return float4(((1.0f - b_vignette * corner) * (1.0f - b_lines * stripe)).xxx, 1.0f);
}
