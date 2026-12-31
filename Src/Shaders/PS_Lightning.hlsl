SamplerState s_sampler : register(s0);

Texture2D t_rt0 : register(t0);
Texture2D t_rt1 : register(t1);
Texture2D t_rt2 : register(t2);

Texture2D t_depth : register(t3);

#define POINT_SHADOW_REGISTER register(t4)
#include "Lighting.hlsli"

cbuffer transforms : register(b2)
{
    matrix b_inverseProjection;
    matrix b_inverseView;
};

float4 GetClipPosition(float2 texcoords, float depth)
{
    float2 ndc;
    ndc.x = texcoords.x * 2.0f - 1.0f;
    ndc.y = 1.0f - texcoords.y * 2.0f;
  
    return float4(ndc, depth, 1.0f);
}

float3 GetCameraViewPosition(float4 clipPosition)
{  
    const float4 view = mul(b_inverseProjection, clipPosition);

    return view.xyz / view.w;
}

#define FLAG_WORKFLOW_METALNESS (1 << 0)
#define FLAG_WORKFLOW_SPECULAR (1 << 1)
#define FLAG_UNLIT (1 << 2)

uint GetFlags(float flagData)
{
    return (uint)round(flagData * 255.0f);
}

float4 PSMain(float2 textureCoords : TEXCOORDS) : SV_TARGET
{
    const float4 rt0sample = t_rt0.Sample(s_sampler, textureCoords);
    const float4 rt1sample = t_rt1.Sample(s_sampler, textureCoords);
    const float4 rt2sample = t_rt2.Sample(s_sampler, textureCoords);
    const float depth = t_depth.Sample(s_sampler, textureCoords).r;
    
    const float3 diffuse = rt0sample.rgb;
    const float3 normal = rt2sample.rgb * 2.0f - 1.0f;
    uint flags = GetFlags(rt2sample.a);
    
    float roughness = 0.0f;
    float metalness = 0.0f;
    float3 F0 = float3(0.0f, 0.0f, 0.0f);
    
    if (flags & FLAG_WORKFLOW_METALNESS)
    {   
        roughness = rt0sample.a;
        metalness = rt1sample.a;
        const float3 reflectivity = rt1sample.rgb;
        F0 = lerp(float3(0.04, 0.04, 0.04), diffuse, metalness) * reflectivity;
    }
    else if (flags & FLAG_WORKFLOW_SPECULAR)
    {
        const float glosiness = rt0sample.a;
        roughness = 1.0f - glosiness;
        metalness = 0.0f;
        F0 = rt1sample.rgb;
    }
    
    // a roughness of 0 gives NaN in the normal distribution
    roughness = max(roughness, 0.045f);
    
    const float4 clipPosition = GetClipPosition(textureCoords, depth);
    const float3 viewPosition = GetCameraViewPosition(clipPosition);
    
    // shows its own colour, as screens do
    if (flags & FLAG_UNLIT)
        return float4(ApplyFog(diffuse, viewPosition), 1.0f);
    
    Surface surface;
    surface.viewPosition = viewPosition;
    surface.N = normalize(normal);
    surface.V = normalize(-viewPosition);
    surface.diffuse = diffuse;
    surface.F0 = F0;
    surface.roughness = roughness;
    surface.metalness = metalness;

    const ReflectedLight light = ShadeLights(surface);

    return float4(ApplyFog(saturate(light.diffuse + light.specular), viewPosition), 1.0f);
}
