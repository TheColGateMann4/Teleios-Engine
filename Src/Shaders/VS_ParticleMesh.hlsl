// meshes drawn once for each particle of an emitter
#include "Particle.hlsli"

struct MeshVertex
{
    float3 position;
    float3 normal;
    float2 textureCoords;
};

StructuredBuffer<MeshVertex> t_vertices : register(t3, space2);

cbuffer drawConstants : register(b0)
{
    uint b_firstInstance;
    uint b_firstVertex;
};

struct VSOut
{
    float3 viewPosition : VIEW_POSITION;
    float3 normal : NORMAL;
    float4 color : COLOR;
    float2 textureCoords : TEXCOORDS;
    nointerpolation uint emitterIndex : EMITTER;
    float4 position : SV_POSITION;
};

// particles have only one angle, they turn around a tilted axis
static const float3 _rotationAxis = float3(0.3229f, 0.9225f, 0.2109f);

float3 Rotate(float3 value, float sine, float cosine)
{
    return value * cosine + cross(_rotationAxis, value) * sine + _rotationAxis * (dot(_rotationAxis, value) * (1.0f - cosine));
}

VSOut VSMain(uint vertexID : SV_VertexID, uint instanceID : SV_InstanceID)
{
    const MeshVertex meshVertex = t_vertices[b_firstVertex + vertexID];
    const ParticleInstance particle = t_instances[b_firstInstance + instanceID];
    const float4x4 view = t_frame[0].view;

    float sine;
    float cosine;
    sincos(particle.rotation, sine, cosine);

    const float3 worldPosition = Rotate(meshVertex.position * particle.size, sine, cosine) + particle.position;

    VSOut vsout;
    vsout.viewPosition = mul(float4(worldPosition, 1.0f), view).xyz;
    vsout.normal = mul(Rotate(meshVertex.normal, sine, cosine), (float3x3) view);
    vsout.color = UnpackColor(particle.color);
    vsout.color.rgb *= t_emitters[particle.emitterIndex].intensity;
    vsout.textureCoords = meshVertex.textureCoords;
    vsout.emitterIndex = particle.emitterIndex;
    vsout.position = mul(float4(vsout.viewPosition, 1.0f), t_frame[0].projection);

    return vsout;
}
