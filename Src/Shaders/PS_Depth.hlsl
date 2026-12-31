Texture2D t_textures[] : register(t0);
SamplerState s_sampler : register(s0);

// of the pass, as PS_GBuffer has it: the G-buffer draw has to keep the same texels
cbuffer mipConstants : register(b3)
{
    float b_mipBias;
}

float4 SampleTexture(uint id, float2 tc)
{
    return t_textures[id].SampleBias(s_sampler, tc, b_mipBias);
}

cbuffer textureIds : register(b2)
{
    uint b_diffuseTextureID;
}

void PSMain(float2 textureCoords : TEXCOORDS)
{
    float textureOpacity = SampleTexture(b_diffuseTextureID, textureCoords).a;
    
    // alpha test at one half, textures with smooth alpha would lose their edges with a higher value
    clip(textureOpacity - 0.5f);
}