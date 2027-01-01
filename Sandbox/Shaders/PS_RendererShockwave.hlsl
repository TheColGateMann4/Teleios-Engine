// of AfterScene: a ring on the screen which bends what is behind it and splits its colors
#include "Effect.hlsli"

cbuffer constants : register(b0)
{
    float2 b_center; // in uv
    float b_radius; // in parts of the height of the screen
    float b_strength;
    float b_width;
};

float4 PSMain(EffectInput input) : SV_TARGET
{
    const float aspect = b_targetSize.x * b_texelSize.y;
    const float2 offset = (input.uv - b_center) * float2(aspect, 1.0f);
    const float distanceToCenter = max(length(offset), 0.0001f);
    const float x = (distanceToCenter - b_radius) / b_width;

    if (abs(x) >= 1.0f)
        return t_sceneColor.SampleLevel(s_linear, input.uv, 0.0f);

    const float wave = sin(x * 3.14159265f) * (1.0f - x * x);
    const float2 bend = offset / distanceToCenter / float2(aspect, 1.0f) * wave * b_strength;

    float3 color;
    color.r = t_sceneColor.SampleLevel(s_linear, input.uv - bend * 1.2f, 0.0f).r;
    color.g = t_sceneColor.SampleLevel(s_linear, input.uv - bend, 0.0f).g;
    color.b = t_sceneColor.SampleLevel(s_linear, input.uv - bend * 0.8f, 0.0f).b;

    // a faint light at the crest, so that it is also seen over plain areas
    color += (1.0f - x * x) * b_strength * 1.5f;

    return float4(color, 1.0f);
}
