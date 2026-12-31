// the rectangle of a water surface, without vertex buffers
#include "Water.hlsli"

struct CameraData
{
    row_major matrix view;
    row_major matrix projection;
};

cbuffer cameraTransforms : register(b1)
{
    CameraData cameras[128]; // has to match SceneLimits::maxCameraSlots
};

// X and Z, two triangles which are clockwise seen from above
static const float2 _corners[6] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, 1 }, { 1, -1 }, { -1, -1 } };

WaterVSOut VSMain(uint vertexID : SV_VertexID, uint instanceID : SV_InstanceID)
{
    const WaterInstance instance = t_instances[instanceID];

    const float2 local = _corners[vertexID] * instance.halfSize;
    const float2 axisZ = float2(-instance.axisX.y, instance.axisX.x);
    const float2 offset = instance.axisX * local.x + axisZ * local.y;

    WaterVSOut vsout;
    vsout.instance = instanceID;
    vsout.worldPosition = instance.center + float3(offset.x, 0.0f, offset.y);
    vsout.viewPosition = mul(float4(vsout.worldPosition, 1.0f), cameras[b_cameraTransformIndex].view).xyz;
    vsout.position = mul(float4(vsout.viewPosition, 1.0f), cameras[b_cameraTransformIndex].projection);

    return vsout;
}
