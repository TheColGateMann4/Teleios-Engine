// of AfterOpaque: dark lines where the depth jumps or the normal turns
#include "Effect.hlsli"

cbuffer constants : register(b0)
{
    float3 b_color;
    float b_thickness; // in pixels
    float b_depthThreshold;
    float b_normalThreshold;
    float b_strength;
};

// the inverse of the distance is linear across the screen for flat surfaces, so they have no second difference
float GetInverseDistance(float2 uv)
{
    return 1.0f / max(GetViewPosition(uv, t_depth.SampleLevel(s_point, uv, 0.0f)).z, 0.001f);
}

float3 GetNormal(float2 uv)
{
    return t_normals.SampleLevel(s_point, uv, 0.0f).rgb * 2.0f - 1.0f;
}

float4 PSMain(EffectInput input) : SV_TARGET
{
    const float2 x = float2(b_texelSize.x * b_thickness, 0.0f);
    const float2 y = float2(0.0f, b_texelSize.y * b_thickness);

    const float center = GetInverseDistance(input.uv);
    const float horizontal = GetInverseDistance(input.uv - x) + GetInverseDistance(input.uv + x) - 2.0f * center;
    const float vertical = GetInverseDistance(input.uv - y) + GetInverseDistance(input.uv + y) - 2.0f * center;
    const float depthEdge = step(b_depthThreshold, (abs(horizontal) + abs(vertical)) / center);

    float normalEdge = 0.0f;

    if (t_depth.SampleLevel(s_point, input.uv, 0.0f) < 1.0f)
    {
        const float turn = length(GetNormal(input.uv + x) - GetNormal(input.uv - x)) + length(GetNormal(input.uv + y) - GetNormal(input.uv - y));
        normalEdge = step(b_normalThreshold, turn);
    }

    return float4(b_color, max(depthEdge, normalEdge) * b_strength);
}
