#include "Particle.hlsli"

Texture2D t_textures[] : register(t0, space3);

SamplerState s_sampler : register(s0);

struct VSOut
{
    float3 viewPosition : VIEW_POSITION;
    float3 normal : NORMAL;
    float4 color : COLOR;
    float2 textureCoords : TEXCOORDS;
    nointerpolation uint emitterIndex : EMITTER;
    float4 position : SV_POSITION;
};

float4 PSMain(VSOut input) : SV_TARGET
{
    const ParticleEmitterData emitter = t_emitters[input.emitterIndex];

    float4 color = input.color;

    // without a texture of its own the mesh has only the color of the particle
    if (!(emitter.flags & _flagDefaultTexture))
        color *= t_textures[NonUniformResourceIndex(emitter.textureIndex)].Sample(s_sampler, input.textureCoords);

    // cut out, meshes are not blended
    clip(color.a - 0.5f);

    if (emitter.flags & _flagLit)
        color.rgb *= GetParticleLight(input.viewPosition, normalize(input.normal));

    return float4(ApplyFog(saturate(color.rgb), input.viewPosition), 1.0f);
}
