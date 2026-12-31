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

#ifdef AMBIENT_OCCLUSION
// half of the size of the window, R: occlusion, G: view depth of the pixel it was computed for
Texture2D t_ambientOcclusion : register(t5);

// the four nearest values, without those of surfaces at another depth
float GetAmbientOcclusion(int2 pixel, float viewDepth)
{
    int2 size;
    t_ambientOcclusion.GetDimensions(size.x, size.y);

    // 1x1 while the effect is off
    if (size.x <= 1)
        return 1.0f;

    // texel k was computed for the pixel 2k
    const int2 base = pixel / 2;
    const float2 part = (pixel - base * 2) * 0.5f;

    float result = 0.0f;
    float totalWeight = 0.0f;

    for (int y = 0; y < 2; y++)
        for (int x = 0; x < 2; x++)
        {
            const float2 value = t_ambientOcclusion.Load(int3(min(base + int2(x, y), size - 1), 0)).rg;

            const float bilinear = (x ? part.x : 1.0f - part.x) * (y ? part.y : 1.0f - part.y);
            const float difference = abs(value.g - viewDepth) / viewDepth;
            // the small part decides if all of them are of other surfaces
            const float weight = bilinear * saturate(1.0f - difference * 20.0f) + 0.00001f / (difference + 0.001f);

            result += value.r * weight;
            totalWeight += weight;
        }

    return result / totalWeight;
}
#endif

#define FLAG_WORKFLOW_METALNESS (1 << 0)
#define FLAG_WORKFLOW_SPECULAR (1 << 1)
#define FLAG_UNLIT (1 << 2)

uint GetFlags(float flagData)
{
    return (uint)round(flagData * 255.0f);
}

float4 PSMain(float2 textureCoords : TEXCOORDS, float4 position : SV_POSITION) : SV_TARGET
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
#ifdef AMBIENT_OCCLUSION
    surface.occlusion = GetAmbientOcclusion(int2(position.xy), viewPosition.z);
#else
    surface.occlusion = 1.0f;
#endif

    const ReflectedLight light = ShadeLights(surface);

    return float4(ApplyFog(light.diffuse + light.specular, viewPosition), 1.0f);
}
