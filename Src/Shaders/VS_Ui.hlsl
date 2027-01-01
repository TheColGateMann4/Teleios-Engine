// geometry of the interface, positions are in its pixels

cbuffer draw : register(b0)
{
    float2 b_translation;
    uint b_textureIndex;
    uint b_flags;
};

// pixels to clip space, with the transform of the element
cbuffer transform : register(b1)
{
    float4x4 b_transform;
};

struct Input
{
    float2 position : POSITION;
    float4 color : COLOR; // premultiplied
    float2 textureCoords : TEXCOORD;
};

struct Output
{
    float4 color : COLOR;
    float2 textureCoords : TEXCOORD;
    float4 position : SV_POSITION;
};

Output VSMain(Input input)
{
    Output output;

    output.color = input.color;
    output.textureCoords = input.textureCoords;
    output.position = mul(b_transform, float4(input.position + b_translation, 0.0f, 1.0f));

    return output;
}
