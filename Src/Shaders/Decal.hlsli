// shared by the decal shaders

struct DecalInstance // has to match DecalPass::Instance
{
    row_major float4x4 boxToView;
    row_major float4x4 viewToBox;
    float4 color; // alpha: opacity
    uint albedoIndex;
    uint normalIndex; // noTexture without a normal map
    float cosFadeStart;
    float cosFadeEnd;
    float normalStrength;
    float winding; // -1 for mirrored boxes
    float2 padding;
};

StructuredBuffer<DecalInstance> t_instances : register(t0, space2);

// in the order of the constants of DecalPass
cbuffer decalConstants : register(b0)
{
    float b_projectionX; // _11 of the projection
    float b_projectionY; // _22
    float b_projectionZ; // _33
    float b_projectionW; // _43
    float b_offsetX; // _31, the jitter
    float b_offsetY; // _32
    float b_mipBias;
    uint b_firstInstance;
};
