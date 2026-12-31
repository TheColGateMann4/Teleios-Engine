// one quad for each billboard and trail segment, without vertex buffers
#include "Particle.hlsli"

struct TrailPoint
{
    float3 position;
    float width;
    float3 tangent; // towards the head
    uint color;
    float u; // 0 at the head
    uint emitterIndex;
    float2 padding;
};

// billboards: index of the instance, from back to front. Then trails: first point of the segment
StructuredBuffer<uint> t_order : register(t3, space2);
StructuredBuffer<TrailPoint> t_trailPoints : register(t4, space2);

struct VSOut
{
    float3 viewPosition : VIEW_POSITION;
    float4 color : COLOR;
    float3 light : LIGHT;
    float2 textureCoords : TEXCOORDS;
    float2 nextTextureCoords : NEXT_TEXCOORDS; // of the next flipbook frame
    float frameBlend : FRAME_BLEND;
    nointerpolation uint emitterIndex : EMITTER;
    float4 position : SV_POSITION;
};

static const float2 _corners[6] =
{
    float2(-1.0f, 1.0f), float2(1.0f, 1.0f), float2(-1.0f, -1.0f),
    float2(-1.0f, -1.0f), float2(1.0f, 1.0f), float2(1.0f, -1.0f)
};

float2 GetFrameCoords(float2 textureCoords, uint frame, ParticleEmitterData emitter)
{
    return (textureCoords + float2(frame % emitter.columns, frame / emitter.columns)) / float2(emitter.columns, emitter.rows);
}

void MakeBillboard(inout VSOut vsout, uint index, float2 corner)
{
    const ParticleInstance particle = t_instances[index];
    const ParticleEmitterData emitter = t_emitters[particle.emitterIndex];
    const float4x4 view = t_frame[0].view;

    const float3 center = mul(float4(particle.position, 1.0f), view).xyz;
    const float halfSize = particle.size * 0.5f;

    float3 offset;

    if (emitter.flags & _flagStretched)
    {
        // stretched along the movement across the screen
        const float3 velocity = mul(particle.velocity, (float3x3) view);
        const float3 toParticle = normalize(center);
        const float3 across = velocity - toParticle * dot(velocity, toParticle);
        const float speed = length(across);
        const float3 axisY = speed > 0.00001f ? across / speed : float3(0.0f, 1.0f, 0.0f);
        const float3 axisX = normalize(cross(axisY, toParticle));

        offset = axisX * (corner.x * halfSize) + axisY * (corner.y * (halfSize + 0.5f * speed * emitter.stretch));
    }
    else
    {
        float sine;
        float cosine;
        sincos(particle.rotation, sine, cosine);

        offset = float3(corner.x * cosine - corner.y * sine, corner.x * sine + corner.y * cosine, 0.0f) * halfSize;
    }

    const float2 textureCoords = float2(corner.x * 0.5f + 0.5f, 0.5f - corner.y * 0.5f);

    const uint frameCount = emitter.columns * emitter.rows;
    const uint frame = (uint) max(particle.frame, 0.0f);
    const uint current = frame % frameCount;
    const uint next = emitter.flags & _flagLoopFrames ? (current + 1) % frameCount : min(current + 1, frameCount - 1);

    vsout.viewPosition = center + offset;
    vsout.color = UnpackColor(particle.color);
    vsout.textureCoords = GetFrameCoords(textureCoords, current, emitter);
    vsout.nextTextureCoords = GetFrameCoords(textureCoords, next, emitter);
    vsout.frameBlend = frameCount > 1 ? frac(particle.frame) : 0.0f;
    vsout.emitterIndex = particle.emitterIndex;
}

void MakeTrail(inout VSOut vsout, uint firstPoint, float2 corner)
{
    // the top of the quad is the point nearer to the head
    const TrailPoint trailPoint = t_trailPoints[corner.y > 0.0f ? firstPoint : firstPoint + 1];
    const float4x4 view = t_frame[0].view;

    const float3 center = mul(float4(trailPoint.position, 1.0f), view).xyz;
    const float3 side = cross(mul(trailPoint.tangent, (float3x3) view), center);
    const float sideLength = length(side);

    vsout.viewPosition = center + (sideLength > 0.0000001f ? side / sideLength : float3(1.0f, 0.0f, 0.0f)) * (corner.x * 0.5f * trailPoint.width);
    vsout.color = UnpackColor(trailPoint.color);

    // the spot gives a soft cross section, other textures run from head to tail
    const float u = t_emitters[trailPoint.emitterIndex].flags & _flagDefaultTexture ? 0.5f : trailPoint.u;

    vsout.textureCoords = float2(u, corner.x * 0.5f + 0.5f);
    vsout.nextTextureCoords = vsout.textureCoords;
    vsout.frameBlend = 0.0f;
    vsout.emitterIndex = trailPoint.emitterIndex;
}

VSOut VSMain(uint vertexID : SV_VertexID)
{
    const uint quad = vertexID / 6;
    const float2 corner = _corners[vertexID % 6];

    VSOut vsout = (VSOut) 0;

    if (quad < t_frame[0].billboardCount)
        MakeBillboard(vsout, t_order[quad], corner);
    else
        MakeTrail(vsout, t_order[quad], corner);

    const ParticleEmitterData emitter = t_emitters[vsout.emitterIndex];

    vsout.color.rgb *= emitter.intensity;

    // lit at the vertices, with a normal towards the camera
    vsout.light = emitter.flags & _flagLit ? GetParticleLight(vsout.viewPosition, normalize(-vsout.viewPosition)) : float3(1.0f, 1.0f, 1.0f);

    vsout.position = mul(float4(vsout.viewPosition, 1.0f), t_frame[0].projection);

    return vsout;
}
