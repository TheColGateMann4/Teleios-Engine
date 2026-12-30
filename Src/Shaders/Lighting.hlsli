// lights of the scene and their BRDF. Positions and directions are in the view space of the active camera.
// Define POINT_SHADOW_MAP and POINT_SHADOW_SAMPLER before including to get the shadow of the point light which has one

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
    float padding;
};

struct DirectionalLightData
{
    float3 direction; // the way the light travels
    float padding0;
    float3 color;
    float padding1;
};

struct SceneLightingData
{
    uint pointLightCount;
    uint spotLightCount;
    uint directionalLightCount;
    int shadowPointLightIndex; // -1 without a point light shadow
    float3 ambientSky;
    float padding0;
    float3 ambientGround;
    float padding1;
    DirectionalLightData directionalLights[2];
    matrix inverseView;
};

// space 1, so they can't collide with slots of the passes
StructuredBuffer<SceneLightingData> t_sceneLighting : register(t0, space1);
StructuredBuffer<PointLightData> t_pointLights : register(t1, space1);
StructuredBuffer<SpotLightData> t_spotLights : register(t2, space1);

struct Surface
{
    float3 viewPosition;
    float3 N;
    float3 V;
    float3 diffuse;
    float3 F0;
    float roughness;
    float metalness;
};

static const float _pi = 3.14159265358979f;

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
float3 ShadeDirection(Surface surface, float3 L, float3 radiance)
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

    return (DiffuseBRDF + SpecularBRDF) * NdotL * radiance;
}

#ifdef POINT_SHADOW_MAP

#define FLT_EPSILON 0.00001f

float CalculateLightDepth(PointLightData pointlight, float3 positionInLightSpace)
{
    const float3 absSampleVec = abs(positionInLightSpace);
    const float viewZ = max(absSampleVec.x, max(absSampleVec.y, absSampleVec.z)); // selecting dominant axis
    const float farZ = pointlight.farZ;
    const float nearZ = pointlight.nearZ;

    return (farZ / (farZ - nearZ)) - (farZ * nearZ) / (viewZ * (farZ - nearZ));
}

bool IsPointLightOccluded(PointLightData pointlight, float3 viewPosition)
{
    const matrix inverseView = t_sceneLighting[0].inverseView;

    const float3 worldPosition = mul(inverseView, float4(viewPosition, 1.0f)).xyz;
    const float3 positionInLightSpace = worldPosition - mul(inverseView, float4(pointlight.position, 1.0f)).xyz;

    // the level is given, since derivatives are not defined inside the light loop
    const float sampledDepth = POINT_SHADOW_MAP.SampleLevel(POINT_SHADOW_SAMPLER, normalize(positionInLightSpace), 0.0f).r;
    const float calculatedDepth = CalculateLightDepth(pointlight, positionInLightSpace);

    return sampledDepth < (calculatedDepth - FLT_EPSILON);
}

#endif

float3 ShadePointLights(Surface surface)
{
    const uint count = t_sceneLighting[0].pointLightCount;

    float3 result = float3(0.0f, 0.0f, 0.0f);

    for (uint i = 0; i < count; i++)
    {
        const PointLightData light = t_pointLights[i];

        const float3 toLight = light.position - surface.viewPosition;
        const float distanceToLight = length(toLight);

        if (distanceToLight >= light.range)
            continue;

#ifdef POINT_SHADOW_MAP
        if ((int)i == t_sceneLighting[0].shadowPointLightIndex && IsPointLightOccluded(light, surface.viewPosition))
            continue;
#endif

        const float attenuation = GetAttenuation(light.attenuationConstant, light.attenuationLinear, light.attenuationQuadratic, light.range, distanceToLight);

        result += ShadeDirection(surface, normalize(toLight), light.color * attenuation);
    }

    return result;
}

float3 ShadeSpotLights(Surface surface)
{
    const uint count = t_sceneLighting[0].spotLightCount;

    float3 result = float3(0.0f, 0.0f, 0.0f);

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

        const float attenuation = GetAttenuation(light.attenuationConstant, light.attenuationLinear, light.attenuationQuadratic, light.range, distanceToLight);

        result += ShadeDirection(surface, L, light.color * (attenuation * cone * cone));
    }

    return result;
}

float3 ShadeDirectionalLights(Surface surface)
{
    const uint count = t_sceneLighting[0].directionalLightCount;

    float3 result = float3(0.0f, 0.0f, 0.0f);

    for (uint i = 0; i < count; i++)
    {
        const DirectionalLightData light = t_sceneLighting[0].directionalLights[i];

        result += ShadeDirection(surface, -light.direction, light.color);
    }

    return result;
}

// mixed between the ground and the sky color by how much the normal points up in the world
float3 ShadeAmbient(Surface surface)
{
    const float3 worldNormal = mul((float3x3)t_sceneLighting[0].inverseView, surface.N);

    return lerp(t_sceneLighting[0].ambientGround, t_sceneLighting[0].ambientSky, saturate(worldNormal.y * 0.5f + 0.5f)) * surface.diffuse;
}

float3 ShadeLights(Surface surface)
{
    return ShadePointLights(surface) + ShadeSpotLights(surface) + ShadeDirectionalLights(surface) + ShadeAmbient(surface);
}
