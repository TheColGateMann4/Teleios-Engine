// grass and other small plants, one instance for each copy
struct FoliageInstance // has to match FoliageInstance in Foliage.h
{
    float3 position;
    float angle;
    float scale;
    float rank;
    float variation;
    float padding;
};

struct FoliageVertex
{
    float3 position;
    float3 normal;
};

StructuredBuffer<FoliageInstance> t_instances : register(t0, space2);
StructuredBuffer<FoliageVertex> t_vertices : register(t1, space2);

struct CameraData
{
    row_major matrix view;
    row_major matrix projection;
};

cbuffer cameraTransforms : register(b1)
{
    CameraData cameras[128]; // has to match SceneLimits::maxCameraSlots
};

// in the order of the constants of FoliagePass
cbuffer foliageConstants : register(b2)
{
    uint b_cameraTransformIndex;
    uint b_firstInstance;
    uint b_firstVertex;
    float b_cameraX;
    float b_cameraY;
    float b_cameraZ;
    float b_time;
    float b_fullDistance;
    float b_endDistance;
    float b_endDensity;
    float b_fadeDistance;
    float b_windStrength;
    float b_windSpeed;
    float b_roughness;
    float b_height;
    float b_baseRed;
    float b_baseGreen;
    float b_baseBlue;
    float b_tipRed;
    float b_tipGreen;
    float b_tipBlue;
    float b_previousTime; // of the wind in the last frame
};

static const float _thinningBand = 0.1f; // Foliage::thinningBand

#ifdef OUTPUT_VELOCITY
#include "Velocity.hlsli"

struct VSOut
{
    float4 currentClip : CURRENT_CLIP; // without jitter
    float4 previousClip : PREVIOUS_CLIP;
    precise float4 position : SV_POSITION;
};
#else
struct VSOut
{
    float3 normal : NORMAL; // camera space
    float3 upNormal : UP_NORMAL;
    float4 color : COLOR; // alpha: roughness
    // precise, so that the velocity variant passes the depth test against this one
    precise float4 position : SV_POSITION;
};
#endif

// of a copy as the camera and the wind of one frame shape it
float3 GetPosition(FoliageInstance instance, FoliageVertex meshVertex, float3 cameraPosition, float time)
{
    // copies shrink to nothing before thinning or the end distance removes them, so nothing pops
    const float cameraDistance = distance(instance.position, cameraPosition);
    const float range = b_endDistance - b_fullDistance;
    const float part = range > 0.0f ? saturate((cameraDistance - b_fullDistance) / range) : 0.0f;
    const float density = lerp(1.0f, b_endDensity, part);
    const float scale = instance.scale
        * saturate((density * (1.0f + _thinningBand) - instance.rank) / _thinningBand)
        * saturate((b_endDistance - cameraDistance) / b_fadeDistance);

    float sine;
    float cosine;
    sincos(instance.angle, sine, cosine);

    const float3 local = meshVertex.position * scale;
    float3 position = float3(local.x * cosine - local.z * sine, local.y, local.x * sine + local.z * cosine) + instance.position;

    // waves of wind which pass over the field, the foot stays where it is
    const float heightPart = saturate(meshVertex.position.y / b_height);
    const float phase = time * b_windSpeed + instance.position.x * 0.35f + instance.position.z * 0.21f + instance.variation * 1.5f;
    const float sway = (sin(phase) + 0.35f * sin(phase * 2.7f + instance.variation * 6.0f)) * b_windStrength * heightPart * heightPart * saturate(scale);
    position.xz += float2(0.83f, 0.55f) * sway;

    return position;
}

VSOut VSMain(uint vertexID : SV_VertexID, uint instanceID : SV_InstanceID)
{
    const FoliageInstance instance = t_instances[b_firstInstance + instanceID];
    const FoliageVertex meshVertex = t_vertices[b_firstVertex + vertexID];

    const float3 position = GetPosition(instance, meshVertex, float3(b_cameraX, b_cameraY, b_cameraZ), b_time);

    const float4x4 view = cameras[b_cameraTransformIndex].view;

    VSOut vsout;
#ifdef OUTPUT_VELOCITY
    const float3 previousPosition = GetPosition(instance, meshVertex, b_previousCameraPosition.xyz, b_previousTime);

    vsout.currentClip = mul(float4(position, 1.0f), b_viewProjection);
    vsout.previousClip = mul(float4(previousPosition, 1.0f), b_previousViewProjection);
#else
    float sine;
    float cosine;
    sincos(instance.angle, sine, cosine);

    const float3 normal = float3(meshVertex.normal.x * cosine - meshVertex.normal.z * sine, meshVertex.normal.y, meshVertex.normal.x * sine + meshVertex.normal.z * cosine);
    const float heightPart = saturate(meshVertex.position.y / b_height);

    vsout.normal = mul(normal, (float3x3)view);
    vsout.upNormal = mul(float3(0.0f, 1.0f, 0.0f), (float3x3)view);
    vsout.color.rgb = lerp(float3(b_baseRed, b_baseGreen, b_baseBlue), float3(b_tipRed, b_tipGreen, b_tipBlue), heightPart)
        * lerp(0.75f, 1.25f, instance.variation);
    vsout.color.a = b_roughness;
#endif
    vsout.position = mul(mul(float4(position, 1.0f), view), cameras[b_cameraTransformIndex].projection);

    return vsout;
}
