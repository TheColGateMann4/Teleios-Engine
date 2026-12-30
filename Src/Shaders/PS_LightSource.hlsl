#include "Lighting.hlsli"

cbuffer constants : register(b1)
{
    int pointLightIndex;
};

float4 PSMain(float3 viewPosition : CAMERAPOSITION) : SV_TARGET
{
    return float4(ApplyFog(saturate(t_pointLights[pointLightIndex].color), viewPosition), 1.0f);
}