// of RendererEchoPass: bright things leave a fading trail. What stands still keeps its color exactly
Texture2D t_current : register(t0); // the scene before this pass
Texture2D t_history : register(t1); // what this pass wrote in the last frame

SamplerState s_point : register(s0);

cbuffer constants : register(b0)
{
    float b_decay; // part of the trail which stays, 0 in the first frame
    float b_threshold; // of brightness, darker trails are not drawn
};

float4 PSMain(float2 uv : TEXCOORDS) : SV_TARGET
{
    const float4 current = t_current.SampleLevel(s_point, uv, 0.0f);
    const float3 trail = t_history.SampleLevel(s_point, uv, 0.0f).rgb * b_decay;
    const float weight = saturate((max(trail.r, max(trail.g, trail.b)) - b_threshold) * 4.0f);

    return float4(lerp(current.rgb, max(current.rgb, trail), weight), current.a);
}
