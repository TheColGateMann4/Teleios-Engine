#include "Lighting.hlsli"

cbuffer constants : register(b1)
{
    int pointLightIndex;
};

float4 PSMain() : SV_TARGET
{
    return float4(t_pointLights[pointLightIndex].color, 1.0f);
}