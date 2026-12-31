// velocity of what only moves because the camera does, from the depth buffer
#include "Velocity.hlsli"

Texture2D t_depth : register(t0);

float2 PSMain(float2 textureCoords : TEXCOORDS, float4 position : SV_POSITION) : SV_TARGET
{
    const float depth = t_depth.Load(int3(position.xy, 0)).r;
    // the depth was drawn with jitter, so the surface of this pixel is here without it
    const float2 uv = position.xy / b_jitterAndSize.zw - b_jitterAndSize.xy;
    const float4 clip = float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), depth, 1.0f);

    const float4 previous = depth >= 1.0f ? mul(clip, b_skyReprojection) : mul(clip, b_reprojection);

    if (previous.w <= 0.0f)
        return float2(0.0f, 0.0f);

    return (previous.xy / previous.w - clip.xy) * float2(0.5f, -0.5f);
}
