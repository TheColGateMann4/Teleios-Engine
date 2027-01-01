// premultiplied colors in sRGB, as the swap chain stores them

Texture2D t_textures[] : register(t0);
SamplerState s_sampler : register(s0);

cbuffer draw : register(b0)
{
    float2 b_translation;
    uint b_textureIndex;
    uint b_flags;
};

#define TEXTURED 1
#define STRAIGHT_ALPHA 2
#define ENCODE_SRGB 4
#define OPAQUE_TEXTURE 8

float3 LinearToSrgb(float3 color)
{
    return select(color <= 0.0031308f, color * 12.92f, 1.055f * pow(color, 1.0f / 2.4f) - 0.055f);
}

float4 PSMain(float4 color : COLOR, float2 textureCoords : TEXCOORD) : SV_TARGET
{
    if (!(b_flags & TEXTURED))
        return color;

    float4 texel = t_textures[b_textureIndex].Sample(s_sampler, textureCoords);

    if (b_flags & ENCODE_SRGB)
        texel.rgb = LinearToSrgb(saturate(texel.rgb));

    if (b_flags & OPAQUE_TEXTURE)
        texel.a = 1.0f;

    if (b_flags & STRAIGHT_ALPHA)
        texel.rgb *= texel.a;

    return texel * color;
}
