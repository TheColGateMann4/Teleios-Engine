Texture2D t_textures[] : register(t0);
SamplerState s_sampler : register(s0);

#include "Lighting.hlsli"

cbuffer skyboxTextureIndexConstants : register(b0)
{
    unsigned int b_skyboxTextureIndex;
};


cbuffer transforms : register(b1)
{
    matrix b_inverseProjection;
    matrix b_inverseView;
};

// fog of the sky is that of a point this far along the ray, and only near the horizon
static const float _skyFogDistance = 1000.0f;
static const float _skyFogHeight = 0.3f; // y of the ray direction

float3 ReconstructViewRay(float2 uv)
{
    float2 ndc;
    ndc.x = uv.x * 2.0f - 1.0f;
    ndc.y = 1.0f - uv.y * 2.0f;
    
    float4 clip = float4(ndc, 1.0f, 1.0f);
    float4 view = mul(b_inverseProjection, clip);
    return normalize(view.xyz / view.w);
}

float2 DirectionToMap(float3 dir)
{
    dir = normalize(dir);

    float2 uv;
    uv.x = 0.5f + atan2(dir.x, dir.z) / (2.0f * _pi);
    uv.y = 0.5f - asin(dir.y) / _pi;

    return uv;
}

float4 SampleTexture(uint id, float2 tc)
{
    return t_textures[id].Sample(s_sampler, tc);
}

float Hash(float3 cell)
{
    cell = frac(cell * 0.3183099f + float3(0.1f, 0.2f, 0.3f));
    cell *= 17.0f;

    return frac(cell.x * cell.y * cell.z * (cell.x + cell.y + cell.z));
}

// a few cells of a grid around the camera hold a star at their center
float GetStars(float3 worldRay)
{
    const float3 position = worldRay * 150.0f;
    const float3 cell = floor(position);
    const float random = Hash(cell);

    if (random < 0.985f)
        return 0.0f;

    return smoothstep(0.45f, 0.15f, length(position - cell - 0.5f)) * (0.4f + 0.6f * (random - 0.985f) / 0.015f);
}

// 1 inside a disc around the direction
float GetDisc(float cosAngle, float size)
{
    return 1.0f - smoothstep(size * 0.85f, max(size, 0.0001f), acos(clamp(cosAngle, -1.0f, 1.0f)));
}

// directions of the lights are in view space, like the view ray
float3 GetGradientSky(float3 viewRay, float3 worldRay)
{
    const SceneLightingData scene = t_sceneLighting[0];

    float3 color = worldRay.y >= 0.0f
        ? lerp(scene.skyHorizon, scene.skyZenith, sqrt(saturate(worldRay.y)))
        : lerp(scene.skyHorizon, scene.skyGround, smoothstep(0.0f, 0.15f, -worldRay.y));

    // nothing of the sky objects below the horizon
    const float aboveHorizon = smoothstep(-0.005f, 0.005f, worldRay.y);

    color += GetStars(worldRay) * scene.starAmount * saturate(worldRay.y * 8.0f);

    if (scene.directionalLightCount > 0)
    {
        const float cosAngle = dot(viewRay, -scene.directionalLights[0].direction);
        const float glow = pow(saturate(cosAngle), 256.0f) + 0.3f * pow(saturate(cosAngle), 12.0f);

        color += scene.sunDiscColor * (scene.sunGlow * glow * aboveHorizon);
        color = lerp(color, scene.sunDiscColor, GetDisc(cosAngle, scene.sunDiscSize) * aboveHorizon);
    }

    if (scene.directionalLightCount > 1)
    {
        const float cosAngle = dot(viewRay, -scene.directionalLights[1].direction);
        const float visibility = max(scene.moonDiscColor.r, max(scene.moonDiscColor.g, scene.moonDiscColor.b));

        // a black moon is not drawn, instead of a black disc
        color = lerp(color, scene.moonDiscColor, GetDisc(cosAngle, scene.moonDiscSize) * aboveHorizon * saturate(visibility * 4.0f));
    }

    return color;
}

float4 PSMain(float2 textureCoords : TEXCOORDS) : SV_TARGET
{
    const float3 viewRay = ReconstructViewRay(textureCoords);
    const float3 worldRay = normalize(mul((float3x3) b_inverseView, viewRay));

    float3 color;

    if (t_sceneLighting[0].skyMode == 1)
        color = GetGradientSky(viewRay, worldRay);
    else
        color = SampleTexture(b_skyboxTextureIndex, DirectionToMap(worldRay)).rgb;

    // distant objects fade into the sky near the horizon
    if (t_sceneLighting[0].fogDensity > 0.0f)
    {
        const float fog = 1.0f - exp(-GetFogDepth(GetCameraHeight(), worldRay.y, _skyFogDistance));
        const float nearHorizon = 1.0f - smoothstep(0.0f, _skyFogHeight, worldRay.y);

        color = lerp(color, t_sceneLighting[0].fogColor, fog * nearHorizon);
    }

    return float4(color, 1.0f);
}