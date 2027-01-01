// of AfterGBuffer: paints what looks upward white, before lighting, so that the snow is lit and shadowed
#include "Effect.hlsli"

cbuffer constants : register(b0)
{
    float3 b_color;
    float b_amount; // 0 to 1
};

float4 PSMain(EffectInput input) : SV_TARGET
{
    // the albedo, which an effect of AfterGBuffer reads as the scene color
    const float4 albedo = t_sceneColor.SampleLevel(s_point, input.uv, 0.0f);
    const float depth = t_depth.SampleLevel(s_point, input.uv, 0.0f);

    if (depth >= 1.0f)
        return albedo;

    const float3 viewNormal = t_normals.SampleLevel(s_point, input.uv, 0.0f).rgb * 2.0f - 1.0f;
    const float3 normal = normalize(mul((float3x3)b_inverseView, viewNormal));
    const float3 position = GetWorldPosition(input.uv, depth);

    // drifts, so that the edge of the snow isn't a plain contour
    const float drift = sin(position.x * 7.0f + sin(position.z * 5.0f)) * sin(position.z * 9.0f + sin(position.x * 4.0f)) * 0.12f;
    const float cover = saturate((normal.y + drift - (1.0f - b_amount)) * 4.0f);

    return float4(lerp(albedo.rgb, b_color, cover), albedo.a);
}
