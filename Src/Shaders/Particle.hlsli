// buffers of the particle shaders, written by ParticleRenderData. Matrices are of row vectors

#include "Lighting.hlsli"

struct ParticleInstance
{
    float3 position;
    float size;
    float3 velocity;
    float rotation;
    uint color; // red in the low byte, without the intensity
    float frame;
    float normalizedAge;
    uint emitterIndex;
};

struct ParticleEmitterData
{
    uint textureIndex;
    uint flags;
    float softness;
    float intensity;
    float stretch;
    uint columns;
    uint rows;
    float padding;
};

struct ParticleFrameData
{
    row_major matrix view;
    row_major matrix projection;
    float depthA; // view depth is depthB / (depth - depthA)
    float depthB;
    uint billboardCount;
    uint padding;
};

StructuredBuffer<ParticleInstance> t_instances : register(t0, space2);
StructuredBuffer<ParticleEmitterData> t_emitters : register(t1, space2);
StructuredBuffer<ParticleFrameData> t_frame : register(t2, space2);

// have to match ParticleRenderData.cpp
static const uint _flagAdditive = 1;
static const uint _flagLit = 2;
static const uint _flagStretched = 4;
static const uint _flagLoopFrames = 8;
static const uint _flagDefaultTexture = 16;

float4 UnpackColor(uint color)
{
    return float4(color & 0xFF, (color >> 8) & 0xFF, (color >> 16) & 0xFF, color >> 24) / 255.0f;
}

// light arriving at a particle which faces the camera
float3 GetParticleLight(float3 viewPosition, float3 normal)
{
    Surface surface;
    surface.viewPosition = viewPosition;
    surface.N = normal;
    surface.V = normalize(-viewPosition);
    surface.diffuse = float3(1.0f, 1.0f, 1.0f);
    surface.F0 = float3(0.0f, 0.0f, 0.0f);
    surface.roughness = 1.0f;
    surface.metalness = 0.0f;
    surface.occlusion = 1.0f;

    return ShadeLights(surface).diffuse;
}
