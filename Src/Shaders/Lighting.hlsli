// lights of the scene and their BRDF. Positions and directions are in the view space of the active camera.
// Passes which shade need the shadow maps and the comparison sampler at the registers below

struct PointLightData
{
    float3 position;
    float range;
    float3 color;
    float attenuationQuadratic;
    float attenuationLinear;
    float attenuationConstant;
    float nearZ; // of the shadow map
    float farZ;
    int shadowIndex; // cube of the shadow map array, -1 without one
    float3 padding;
};

struct SpotLightData
{
    float3 position;
    float range;
    float3 color;
    float attenuationQuadratic;
    float3 direction;
    float attenuationLinear;
    float attenuationConstant;
    float cosInnerAngle;
    float cosOuterAngle;
    int shadowIndex; // slice of the shadow map array, -1 without one
};

struct DirectionalLightData
{
    float3 direction; // the way the light travels
    int shadowIndex; // 0 for the light with the cascades
    float3 color;
    float padding1;
};

struct SceneLightingData
{
    uint pointLightCount;
    uint spotLightCount;
    uint directionalLightCount;
    int shadowPointLightIndex; // only used by the CPU
    float3 ambientSky;
    uint cascadesByPosition; // the cascades were fitted to another camera

    float3 ambientGround;
    float padding1;
    DirectionalLightData directionalLights[2];
    matrix inverseView;
    matrix spotShadows[4]; // from the view space of the camera to the clip space of the map
    matrix cascadeShadows[4];
    float4 cascadeEnds; // view depth
    float4 cascadeTexelSizes; // in the world

    // environment, in the world
    float3 fogColor;
    float fogDensity; // 0 without fog
    float fogStartDistance;
    float fogHeightFalloff;
    uint skyMode; // 0 texture, 1 gradient
    float starAmount;
    float3 skyZenith;
    float sunDiscSize;
    float3 skyHorizon;
    float sunGlow;
    float3 skyGround;
    float moonDiscSize;
    float3 sunDiscColor;
    float padding2;
    float3 moonDiscColor;
    float padding3;
};

// space 1, so they can't collide with slots of the passes
StructuredBuffer<SceneLightingData> t_sceneLighting : register(t0, space1);
StructuredBuffer<PointLightData> t_pointLights : register(t1, space1);
StructuredBuffer<SpotLightData> t_spotLights : register(t2, space1);

// shadow maps, unused ones are removed from shaders which don't shade
Texture2DArray t_cascadeShadows : register(t3, space1);
Texture2DArray t_spotShadows : register(t4, space1);

#ifndef POINT_SHADOW_REGISTER
#define POINT_SHADOW_REGISTER register(t5, space1)
#endif

TextureCubeArray t_pointShadows : POINT_SHADOW_REGISTER;

SamplerComparisonState s_shadow : register(s1, space1);

// have to match SceneLimits
static const uint _cascadeCount = 4;
static const float _cascadeResolution = 2048.0f;
static const float _spotShadowResolution = 1024.0f;
static const float _pointShadowResolution = 1024.0f;

// receivers are moved along their normal by this many texels of the map
static const float _normalOffsetTexels = 1.5f;

struct Surface
{
    float3 viewPosition;
    float3 N;
    float3 V;
    float3 diffuse;
    float3 F0;
    float roughness;
    float metalness;
    float occlusion; // part of the ambient light which arrives, the lights are not affected
};

// reflected light, apart since transparent surfaces only dim the diffuse part
struct ReflectedLight
{
    float3 diffuse;
    float3 specular;
};

void AddLight(inout ReflectedLight result, ReflectedLight light)
{
    result.diffuse += light.diffuse;
    result.specular += light.specular;
}

static const float _pi = 3.14159265358979f;

// density integrated along a ray from the camera. 'rise' is the y of its direction in the world
float GetFogDepth(float cameraHeight, float rise, float rayLength)
{
    const float falloff = t_sceneLighting[0].fogHeightFalloff;
    const float start = min(t_sceneLighting[0].fogStartDistance, rayLength);
    const float foggedLength = rayLength - start;

    // limited, so exp() can't overflow
    const float x = max(falloff * rise * foggedLength, -40.0f);
    const float startDensity = t_sceneLighting[0].fogDensity * exp(clamp(-falloff * (cameraHeight + rise * start), -40.0f, 40.0f));

    // average of exp(-t) for t from 0 to x, which is 0/0 for horizontal rays
    const float average = abs(x) > 0.001f ? (1.0f - exp(-x)) / x : 1.0f - 0.5f * x;

    return startDensity * foggedLength * average;
}

float GetCameraHeight()
{
    return mul(t_sceneLighting[0].inverseView, float4(0.0f, 0.0f, 0.0f, 1.0f)).y;
}

// exponential fog by distance, thinner higher up in the world. 'coverage' is the alpha of premultiplied colors,
// which get only that much of the fog
float3 ApplyFog(float3 color, float3 viewPosition, float coverage)
{
    if (t_sceneLighting[0].fogDensity <= 0.0f)
        return color;

    const float rayLength = length(viewPosition);
    const float rise = mul((float3x3)t_sceneLighting[0].inverseView, viewPosition).y / max(rayLength, 0.0001f);

    return lerp(t_sceneLighting[0].fogColor * coverage, color, exp(-GetFogDepth(GetCameraHeight(), rise, rayLength)));
}

float3 ApplyFog(float3 color, float3 viewPosition)
{
    return ApplyFog(color, viewPosition, 1.0f);
}

float NormalDistribution(float alpha, float NdotH)
{
    const float alpha2 = alpha * alpha;
    const float denominator = NdotH * NdotH * (alpha2 - 1.0f) + 1.0f;
    return alpha2 / (3.14159265 * denominator * denominator);
}

float GeometrySchlickGGX(float NdotX, float roughness)
{
    float r = roughness + 1.0f;
    float k = (r * r) / 8.0f;
    return NdotX / (NdotX * (1.0f - k) + k);
}

float GeometrySmith(float NdotV, float NdotL, float roughness)
{
    return GeometrySchlickGGX(NdotV, roughness) *
           GeometrySchlickGGX(NdotL, roughness);
}

float3 FrenselSchlick(float3 F0, float VdotH)
{
    return F0 + (1.0f - F0) * pow(1.0f - VdotH, 5.0f);
}

// the window fades the light to nothing at its range
float GetAttenuation(float constant, float linearFactor, float quadratic, float range, float distanceToLight)
{
    const float relative = distanceToLight / range;
    const float window = saturate(1.0f - relative * relative * relative * relative);

    return window * window / (constant + (linearFactor * distanceToLight) + (quadratic * distanceToLight * distanceToLight));
}

// light arriving from direction L with the given radiance
ReflectedLight ShadeDirection(Surface surface, float3 L, float3 radiance)
{
    const float alpha = surface.roughness * surface.roughness;
    const float3 lambert = surface.diffuse / _pi;

    const float3 H = normalize(surface.V + L); // halfway vector

    const float NdotV = max(dot(surface.V, surface.N), 0.0f);
    const float NdotL = max(dot(surface.N, L), 0.0f);
    const float NdotH = max(dot(surface.N, H), 0.0f);
    const float VdotH = max(dot(surface.V, H), 0.0f);

    const float3 Ks = FrenselSchlick(surface.F0, VdotH);
    const float3 Kd = (1.0f - Ks) * (1.0f - surface.metalness);

    const float3 cookTorranceNumerator = NormalDistribution(alpha, NdotH) * GeometrySmith(NdotV, NdotL, surface.roughness) * Ks;
    const float cookTorranceDenominator = max(4.0f * NdotV * NdotL, 0.000001f);
    const float3 cookTorrance = cookTorranceNumerator / cookTorranceDenominator;

    const float3 DiffuseBRDF = Kd * lambert;
    const float3 SpecularBRDF = cookTorrance;

    ReflectedLight result;
    result.diffuse = DiffuseBRDF * NdotL * radiance;
    result.specular = SpecularBRDF * NdotL * radiance;

    return result;
}

// 3x3 filter over a slice of a 2D shadow map, 1 where nothing is in the way. Levels are given, since derivatives are not defined inside the light loops
float SampleShadowMap(Texture2DArray shadowMap, float resolution, uint slice, float3 ndc)
{
    // behind the far plane nothing was drawn
    if (ndc.z >= 1.0f)
        return 1.0f;

    const float2 uv = float2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f);

    float result = 0.0f;

    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++)
            result += shadowMap.SampleCmpLevelZero(s_shadow, float3(uv + float2(x, y) / resolution, slice), ndc.z);

    return result / 9.0f;
}

float SampleCascade(Surface surface, uint cascade)
{
    const float3 position = surface.viewPosition + surface.N * (t_sceneLighting[0].cascadeTexelSizes[cascade] * _normalOffsetTexels);
    const float3 ndc = mul(t_sceneLighting[0].cascadeShadows[cascade], float4(position, 1.0f)).xyz;

    return SampleShadowMap(t_cascadeShadows, _cascadeResolution, cascade, ndc);
}

// far enough from the edges that the filter stays on the map
bool IsInCascade(Surface surface, uint cascade)
{
    const float3 position = surface.viewPosition + surface.N * (t_sceneLighting[0].cascadeTexelSizes[cascade] * _normalOffsetTexels);
    const float3 ndc = mul(t_sceneLighting[0].cascadeShadows[cascade], float4(position, 1.0f)).xyz;
    const float edge = 1.0f - 4.0f / _cascadeResolution;

    return abs(ndc.x) < edge && abs(ndc.y) < edge && ndc.z > 0.0f && ndc.z < 1.0f;
}

float GetDirectionalShadow(Surface surface)
{
    // the finest cascade which holds the point, no shadow outside of all of them
    if (t_sceneLighting[0].cascadesByPosition != 0)
    {
        for (uint i = 0; i < _cascadeCount; i++)
            if (IsInCascade(surface, i))
                return SampleCascade(surface, i);

        return 1.0f;
    }

    const float4 ends = t_sceneLighting[0].cascadeEnds;
    const float depth = surface.viewPosition.z;

    uint cascade = 0;

    while (cascade < _cascadeCount && depth >= ends[cascade])
        cascade++;

    if (cascade == _cascadeCount)
        return 1.0f;

    float result = SampleCascade(surface, cascade);

    // the last tenth of a cascade fades to the next one, that of the last one to no shadow
    const float begin = cascade == 0 ? 0.0f : ends[cascade - 1];
    const float fadeStart = ends[cascade] - 0.1f * (ends[cascade] - begin);

    if (depth > fadeStart)
    {
        const float next = cascade + 1 < _cascadeCount ? SampleCascade(surface, cascade + 1) : 1.0f;

        result = lerp(result, next, saturate((depth - fadeStart) / (ends[cascade] - fadeStart)));
    }

    return result;
}

float GetSpotShadow(SpotLightData light, Surface surface)
{
    const float cosOuter = max(light.cosOuterAngle, 0.05f);
    const float tanOuter = sqrt(1.0f - cosOuter * cosOuter) / cosOuter;

    // size of a texel at the depth of the surface along the axis of the light
    const float depth = max(dot(surface.viewPosition - light.position, light.direction), 0.0f);
    const float texelSize = 2.0f * depth * tanOuter / _spotShadowResolution;

    const float3 position = surface.viewPosition + surface.N * (texelSize * _normalOffsetTexels);
    const float4 clip = mul(t_sceneLighting[0].spotShadows[light.shadowIndex], float4(position, 1.0f));

    if (clip.w <= 0.0f)
        return 1.0f;

    return SampleShadowMap(t_spotShadows, _spotShadowResolution, light.shadowIndex, clip.xyz / clip.w);
}

float GetPointShadow(PointLightData light, Surface surface)
{
    const float3x3 toWorld = (float3x3)t_sceneLighting[0].inverseView;

    // the faces look along the axes, so the depth is the largest component
    const float3 fromLight = mul(toWorld, surface.viewPosition - light.position);
    const float3 absFromLight = abs(fromLight);
    const float texelSize = 2.0f * max(absFromLight.x, max(absFromLight.y, absFromLight.z)) / _pointShadowResolution;

    const float3 direction = fromLight + mul(toWorld, surface.N) * (texelSize * _normalOffsetTexels);
    const float3 absDirection = abs(direction);
    const float viewZ = max(absDirection.x, max(absDirection.y, absDirection.z));

    const float depth = (light.farZ / (light.farZ - light.nearZ)) - (light.farZ * light.nearZ) / (viewZ * (light.farZ - light.nearZ));

    if (depth >= 1.0f)
        return 1.0f;

    // two axes across the direction
    const float3 helper = abs(direction.y) < 0.9f * length(direction) ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
    const float3 tangent = normalize(cross(helper, direction)) * texelSize;
    const float3 bitangent = normalize(cross(direction, tangent)) * texelSize;

    const float3 offsets[4] = { tangent + bitangent, tangent - bitangent, -tangent + bitangent, -tangent - bitangent };

    float result = 0.0f;

    for (uint i = 0; i < 4; i++)
        result += t_pointShadows.SampleCmpLevelZero(s_shadow, float4(direction + offsets[i], light.shadowIndex), depth);

    return result / 4.0f;
}

ReflectedLight ShadePointLights(Surface surface)
{
    const uint count = t_sceneLighting[0].pointLightCount;

    ReflectedLight result = (ReflectedLight)0;

    for (uint i = 0; i < count; i++)
    {
        const PointLightData light = t_pointLights[i];

        const float3 toLight = light.position - surface.viewPosition;
        const float distanceToLight = length(toLight);

        if (distanceToLight >= light.range)
            continue;

        const float3 L = toLight / distanceToLight;
        const float shadow = light.shadowIndex >= 0 && dot(surface.N, L) > 0.0f ? GetPointShadow(light, surface) : 1.0f;

        if (shadow <= 0.0f)
            continue;

        const float attenuation = GetAttenuation(light.attenuationConstant, light.attenuationLinear, light.attenuationQuadratic, light.range, distanceToLight);

        AddLight(result, ShadeDirection(surface, L, light.color * (attenuation * shadow)));
    }

    return result;
}

ReflectedLight ShadeSpotLights(Surface surface)
{
    const uint count = t_sceneLighting[0].spotLightCount;

    ReflectedLight result = (ReflectedLight)0;

    for (uint i = 0; i < count; i++)
    {
        const SpotLightData light = t_spotLights[i];

        const float3 toLight = light.position - surface.viewPosition;
        const float distanceToLight = length(toLight);

        if (distanceToLight >= light.range)
            continue;

        const float3 L = normalize(toLight);
        const float cone = saturate((dot(-L, light.direction) - light.cosOuterAngle) / max(light.cosInnerAngle - light.cosOuterAngle, 0.0001f));

        if (cone <= 0.0f)
            continue;

        const float shadow = light.shadowIndex >= 0 && dot(surface.N, L) > 0.0f ? GetSpotShadow(light, surface) : 1.0f;

        if (shadow <= 0.0f)
            continue;

        const float attenuation = GetAttenuation(light.attenuationConstant, light.attenuationLinear, light.attenuationQuadratic, light.range, distanceToLight);

        AddLight(result, ShadeDirection(surface, L, light.color * (attenuation * cone * cone * shadow)));
    }

    return result;
}

ReflectedLight ShadeDirectionalLights(Surface surface)
{
    const uint count = t_sceneLighting[0].directionalLightCount;

    ReflectedLight result = (ReflectedLight)0;

    for (uint i = 0; i < count; i++)
    {
        const DirectionalLightData light = t_sceneLighting[0].directionalLights[i];

        const float shadow = light.shadowIndex >= 0 && dot(surface.N, -light.direction) > 0.0f ? GetDirectionalShadow(surface) : 1.0f;

        AddLight(result, ShadeDirection(surface, -light.direction, light.color * shadow));
    }

    return result;
}

// mixed between the ground and the sky color by how much the normal points up in the world
float3 ShadeAmbient(Surface surface)
{
    const float3 worldNormal = mul((float3x3)t_sceneLighting[0].inverseView, surface.N);

    return lerp(t_sceneLighting[0].ambientGround, t_sceneLighting[0].ambientSky, saturate(worldNormal.y * 0.5f + 0.5f)) * surface.diffuse * surface.occlusion;
}

// the ambient light is part of the diffuse one
ReflectedLight ShadeLights(Surface surface)
{
    ReflectedLight result = ShadePointLights(surface);
    AddLight(result, ShadeSpotLights(surface));
    AddLight(result, ShadeDirectionalLights(surface));
    result.diffuse += ShadeAmbient(surface);

    return result;
}
