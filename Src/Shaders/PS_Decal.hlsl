// paints a decal into the G-buffer, onto the surface which the depth buffer has inside of the box
#include "Decal.hlsli"

Texture2D t_depth : register(t3);
Texture2D t_textures[] : register(t0, space3);
SamplerState s_sampler : register(s0);

struct VSOut
{
    nointerpolation uint instance : INSTANCE;
    float4 position : SV_POSITION;
};

// rt0 of the G-buffer, A is the weight of the color and the roughness
// rt2 of the G-buffer, A is the weight of the normal
struct PSOut
{
    float4 color : SV_TARGET0;
    float4 normal : SV_TARGET1;
};

static const uint _noTexture = 0xFFFFFFFF;

float3 GetViewPosition(int2 pixel, float2 size)
{
    const float depth = t_depth.Load(int3(pixel, 0)).r;
    const float z = b_projectionW / (depth - b_projectionZ);
    const float2 uv = (pixel + 0.5f) / size;

    return float3((uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f) - float2(b_offsetX, b_offsetY)) / float2(b_projectionX, b_projectionY) * z, z);
}

// towards the next pixel, from the neighbor whose depth is closer, so that edges of objects don't count
float3 GetDerivative(float3 center, int2 pixel, int2 step, float2 size)
{
    const float3 after = GetViewPosition(min(pixel + step, int2(size) - 1), size) - center;
    const float3 before = center - GetViewPosition(max(pixel - step, int2(0, 0)), size);

    const bool isAtStart = any(pixel - step < 0);
    const bool isAtEnd = any(pixel + step >= int2(size));

    return isAtStart || (!isAtEnd && abs(after.z) < abs(before.z)) ? after : before;
}

PSOut PSMain(VSOut input)
{
    const DecalInstance instance = t_instances[input.instance];

    float2 size;
    t_depth.GetDimensions(size.x, size.y);

    const int2 pixel = int2(input.position.xy);

    // the sky has no surface
    if (t_depth.Load(int3(pixel, 0)).r >= 1.0f)
        discard;

    const float3 position = GetViewPosition(pixel, size);
    const float3 local = mul(float4(position, 1.0f), instance.viewToBox).xyz;

    if (any(abs(local) > 0.5f))
        discard;

    const float3 alongX = GetDerivative(position, pixel, int2(1, 0), size);
    const float3 alongY = GetDerivative(position, pixel, int2(0, 1), size);

    float3 normal = normalize(cross(alongY, alongX));

    if (dot(normal, position) > 0.0f)
        normal = -normal;

    // of the box, the projection goes along its Z
    const float3 axisX = normalize(instance.boxToView[0].xyz);
    const float3 axisY = normalize(instance.boxToView[1].xyz);
    const float3 axisZ = normalize(instance.boxToView[2].xyz);

    const float facing = dot(normal, -axisZ);
    const float range = max(instance.cosFadeStart - instance.cosFadeEnd, 0.0001f);
    const float part = saturate((facing - instance.cosFadeEnd) / range);
    float weight = part * part * (3.0f - 2.0f * part); // Decals::GetAngleFade

    // and fades out towards the front and back of the box
    weight *= saturate((0.5f - abs(local.z)) * 10.0f);

    // derivatives of the surface, those of the hardware would jump at its edges
    const float2 uv = float2(local.x + 0.5f, 0.5f - local.y);
    // sharper mips while the upscaler adds the detail back
    const float mipScale = exp2(b_mipBias);
    const float2 uvX = mul(alongX, (float3x3)instance.viewToBox).xy * float2(1.0f, -1.0f) * mipScale;
    const float2 uvY = mul(alongY, (float3x3)instance.viewToBox).xy * float2(1.0f, -1.0f) * mipScale;

    const float4 albedo = t_textures[NonUniformResourceIndex(instance.albedoIndex)].SampleGrad(s_sampler, uv, uvX, uvY);

    weight *= albedo.a * instance.color.a;

    if (weight <= 0.0f)
        discard;

    PSOut psout;
    psout.color = float4(saturate(albedo.rgb * instance.color.rgb), weight);
    psout.normal = float4(0.0f, 0.0f, 0.0f, 0.0f);

    if (instance.normalIndex != _noTexture)
    {
        float3 sampled = t_textures[NonUniformResourceIndex(instance.normalIndex)].SampleGrad(s_sampler, uv, uvX, uvY).rgb * 2.0f - 1.0f;
        sampled.xy *= instance.normalStrength;

        // the image lies on the surface: its axes are those of the box, turned into the plane of the surface
        const float3 tangent = normalize(axisX - normal * dot(normal, axisX) + 0.0001f * axisY);
        const float3 down = -axisY;
        const float3 bitangent = normalize(down - normal * dot(normal, down) - tangent * dot(tangent, down) + 0.0001f * axisZ);

        const float3 result = normalize(tangent * sampled.x + bitangent * sampled.y + normal * max(sampled.z, 0.001f));

        psout.normal = float4(result * 0.5f + 0.5f, weight);
    }

    return psout;
}
