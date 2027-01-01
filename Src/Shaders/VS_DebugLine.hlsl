// lines of DebugDraw, without vertex buffers

struct LineVertex // has to match DebugVertex
{
    float3 position;
    uint color;
};

StructuredBuffer<LineVertex> t_vertices : register(t0);

cbuffer debugLine : register(b0)
{
    uint b_firstVertex;
    uint b_cameraTransformIndex;
    float b_depthScale;
};

struct CameraData
{
    row_major matrix view;
    row_major matrix projection;
};

cbuffer cameraTransforms : register(b1)
{
    CameraData cameras[128]; // has to match SceneLimits::maxCameraSlots
};

struct VSOut
{
    float4 color : COLOR;
    float4 position : SV_POSITION;
};

VSOut VSMain(uint vertexID : SV_VertexID)
{
    const LineVertex vertex = t_vertices[b_firstVertex + vertexID];

    float3 viewPosition = mul(float4(vertex.position, 1.0f), cameras[b_cameraTransformIndex].view).xyz;

    // towards the camera, which doesn't move it on screen
    viewPosition *= b_depthScale;

    VSOut vsout;
    vsout.color = float4(
        vertex.color & 0xff,
        (vertex.color >> 8) & 0xff,
        (vertex.color >> 16) & 0xff,
        vertex.color >> 24) / 255.0f;
    vsout.position = mul(float4(viewPosition, 1.0f), cameras[b_cameraTransformIndex].projection);

    return vsout;
}
