// what the shaders of the engine and a surface shader of an application see of each other.
// The application's file writes
//     void ShadeSurface(SurfaceInput input, inout SurfaceOutput surface)
// and optionally, after "#define SURFACE_HAS_VERTEX",
//     void MoveVertex(SurfaceVertexInput input, inout SurfaceVertex vertex)
// which all passes call, so that depth, shadows and velocity fit the picture. The whole file is also compiled
// into the vertex shaders, so it may not use what only pixel shaders have, like clip() or ddx().
// The registers are in space4, which no shader of the engine uses

// of the material. Has to match Material::CreateSurfaceBuffer
cbuffer surfaceConstants : register(b0, space4)
{
    float b_surfaceTime;
    float b_surfacePreviousTime;
#define SURFACE_CURRENT(type, name) type b_current_##name;
    SURFACE_PARAMETER_LIST(SURFACE_CURRENT)
    // starts a register, so the values of the last frame are packed like the current ones
    float4 b_surfaceSeparator;
#define SURFACE_PREVIOUS(type, name) type b_previous_##name;
    SURFACE_PARAMETER_LIST(SURFACE_PREVIOUS)
#define SURFACE_TEXTURE_ID(name) uint b_texture_##name;
    SURFACE_TEXTURE_LIST(SURFACE_TEXTURE_ID)
};

Texture2D t_surfaceTextures[] : register(t0, space4);
SamplerState s_surfaceSampler : register(s0, space4);

// usable in ShadeSurface, and in MoveVertex where it reads the largest mip
#ifdef SURFACE_VERTEX_STAGE
#define SampleSurfaceTexture(name, uv) t_surfaceTextures[b_texture_##name].SampleLevel(s_surfaceSampler, uv, 0.0f)
#else
#ifndef TEXTURE_ANY
// of the pass
cbuffer mipConstants : register(b3)
{
    float b_mipBias;
}
#endif
#define SampleSurfaceTexture(name, uv) t_surfaceTextures[b_texture_##name].SampleBias(s_surfaceSampler, uv, b_mipBias)
#endif

struct SurfaceParameters
{
    float unused_; // a shader may have no parameters
#define SURFACE_MEMBER(type, name) type name;
    SURFACE_PARAMETER_LIST(SURFACE_MEMBER)
};

// of the last frame, for velocity
SurfaceParameters GetSurfaceParameters(bool isPrevious)
{
    SurfaceParameters parameters;
    parameters.unused_ = 0.0f;
#define SURFACE_LOAD(type, name) parameters.name = isPrevious ? b_previous_##name : b_current_##name;
    SURFACE_PARAMETER_LIST(SURFACE_LOAD)

    return parameters;
}

struct SurfaceVertexInput
{
    float3 position; // in the space of the mesh, after skinning
    float3 normal;
    float2 textureCoords;
    float4 color;
    float4 tint; // of the instance, see InstancePropertiesComponent
    float4 data; // of the instance, of the last frame while the velocity of the last frame is found
    float time;
    float4x4 objectToWorld; // mul(float4(position, 1), objectToWorld)
    SurfaceParameters parameters;
};

// what MoveVertex may change
struct SurfaceVertex
{
    float3 position;
    float3 normal;
};

struct SurfaceInput
{
    float2 textureCoords;
    float3 worldPosition;
    float3 objectPosition;
    float3 viewNormal; // of the mesh, without the normal map
    float4 color;
    float4 tint;
    float4 data;
    float2 screenPosition; // in pixels
    float time;
    SurfaceParameters parameters;
};

// holds the values of the material when ShadeSurface is called
struct SurfaceOutput
{
    float3 diffuse;
    float opacity; // of transparent materials and of shaders which clip
    float metalness;
    float roughness;
    float3 reflectivity;
    float3 normal; // in view space
    float3 emissive; // of shaders registered as emissive
};

#include SURFACE_SHADER_FILE
