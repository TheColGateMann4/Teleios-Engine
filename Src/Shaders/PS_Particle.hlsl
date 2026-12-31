#include "Particle.hlsli"

Texture2D t_textures[] : register(t0, space3);
Texture2D t_depth : register(t3);

SamplerState s_sampler : register(s0);

struct VSOut
{
    float3 viewPosition : VIEW_POSITION;
    float4 color : COLOR;
    float3 light : LIGHT;
    float2 textureCoords : TEXCOORDS;
    float2 nextTextureCoords : NEXT_TEXCOORDS;
    float frameBlend : FRAME_BLEND;
    nointerpolation uint emitterIndex : EMITTER;
    float4 position : SV_POSITION;
};

// premultiplied alpha
float4 PSMain(VSOut input) : SV_TARGET
{
    const ParticleEmitterData emitter = t_emitters[input.emitterIndex];

    // the depth test, against the depth of the scene in front of this pixel
    const float depth = t_depth.Load(int3(input.position.xy, 0)).r;
    const float behind = t_frame[0].depthB / (depth - t_frame[0].depthA) - input.viewPosition.z;

    if (behind <= 0.0f)
        discard;

    const uint textureIndex = emitter.textureIndex;
    float4 sampled = t_textures[NonUniformResourceIndex(textureIndex)].Sample(s_sampler, input.textureCoords);

    if (input.frameBlend > 0.0f)
        sampled = lerp(sampled, t_textures[NonUniformResourceIndex(textureIndex)].Sample(s_sampler, input.nextTextureCoords), input.frameBlend);

    float alpha = input.color.a * sampled.a;

    // fades out towards surfaces, so that there is no hard edge
    if (emitter.softness > 0.0f)
        alpha *= saturate(behind / emitter.softness);

    // additive particles cover nothing, fog only dims them
    const float coverage = emitter.flags & _flagAdditive ? 0.0f : alpha;
    const float3 color = input.color.rgb * sampled.rgb * input.light * alpha;

    // the float target doesn't limit alpha by itself, more than 1 would take away from what is behind
    return float4(ApplyFog(color, input.viewPosition, coverage), saturate(coverage));
}
