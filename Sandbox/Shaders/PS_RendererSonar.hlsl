// of AfterOpaque, added to the scene: a sphere of light which grows through the world. It takes the color of what it
// passes, and metal and smooth surfaces answer more strongly
#include "Effect.hlsli"

cbuffer constants : register(b0)
{
    float3 b_center;
    float b_radius;
    float3 b_waveColor;
    float b_strength;
};

float4 PSMain(EffectInput input) : SV_TARGET
{
    const float depth = t_depth.SampleLevel(s_point, input.uv, 0.0f);

    if (depth >= 1.0f)
        return 0.0f;

    const float3 position = GetWorldPosition(input.uv, depth);
    const float distanceToCenter = distance(position, b_center);

    // sharp at the front, a tail behind
    const float behind = b_radius - distanceToCenter;
    const float ring = behind < 0.0f ? saturate(1.0f + behind * 20.0f) : saturate(1.0f - behind / 1.2f);

    const float4 albedo = t_albedo.SampleLevel(s_point, input.uv, 0.0f); // A: roughness
    const float4 material = t_material.SampleLevel(s_point, input.uv, 0.0f); // A: metalness
    const float3 viewNormal = t_normals.SampleLevel(s_point, input.uv, 0.0f).rgb * 2.0f - 1.0f;
    const float3 normal = normalize(mul((float3x3)b_inverseView, viewNormal));
    const float facing = 0.4f + 0.6f * saturate(dot(normal, normalize(b_center - position)));

    // lines every half metre, which show the shape of what the wave crosses
    const float3 cell = abs(frac(position * 2.0f) - 0.5f);
    const float grid = step(0.46f, max(cell.x, max(cell.y, cell.z)));

    const float answer = 0.25f + albedo.rgb.g + 2.0f * material.a + (1.0f - albedo.a);

    return float4(b_waveColor * ring * ring * facing * (answer * 0.5f + grid) * b_strength, 0.0f);
}
