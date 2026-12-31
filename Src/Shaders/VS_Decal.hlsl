// the box of a decal, without vertex buffers
#include "Decal.hlsli"

struct VSOut
{
    nointerpolation uint instance : INSTANCE;
    float4 position : SV_POSITION;
};

// corner of a face by its normal and up, two triangles which are clockwise seen from outside
static const float3 _normals[6] = { { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 } };
static const float3 _ups[6] = { { 0, 1, 0 }, { 0, 1, 0 }, { 0, 1, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
static const float2 _corners[6] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, 1 }, { 1, -1 }, { -1, -1 } };

VSOut VSMain(uint vertexID : SV_VertexID, uint instanceID : SV_InstanceID)
{
    const uint index = b_firstInstance + instanceID;
    const DecalInstance instance = t_instances[index];

    const float3 normal = _normals[vertexID / 6];
    const float3 up = _ups[vertexID / 6];
    const float3 right = cross(normal, up);
    const float2 corner = _corners[vertexID % 6];

    float3 local = 0.5f * (normal + right * corner.x + up * corner.y);
    // a mirrored box would turn its faces inside out
    local.x *= instance.winding;

    const float3 view = mul(float4(local, 1.0f), instance.boxToView).xyz;

    VSOut vsout;
    vsout.instance = index;
    // there is no depth test, z in the middle keeps the near and far planes from cutting faces away
    vsout.position = float4(view.x * b_projectionX + view.z * b_offsetX, view.y * b_projectionY + view.z * b_offsetY, 0.5f * view.z, view.z);

    return vsout;
}
