// shared by the water shaders

struct WaterInstance // has to match WaterPass::Instance
{
    float3 center;
    float clarity;
    float2 axisX; // world X and Z
    float2 halfSize;
    float3 color;
    float roughness;
    float waveSize;
    float waveStrength;
    float waveSpeed;
    float padding;
};

StructuredBuffer<WaterInstance> t_instances : register(t0, space2);

// in the order of the constants of WaterPass
cbuffer waterConstants : register(b0)
{
    float b_projectionX; // _11 of the projection
    float b_projectionY; // _22
    float b_projectionZ; // _33
    float b_projectionW; // _43
    float b_time;
    float b_offsetX; // _31, the jitter
    float b_offsetY; // _32
    uint b_cameraTransformIndex;
};

struct WaterVSOut
{
    float3 worldPosition : WORLD_POSITION;
    float3 viewPosition : VIEW_POSITION;
    nointerpolation uint instance : INSTANCE;
    precise float4 position : SV_POSITION; // the depth draw has to hit the same depth
};
