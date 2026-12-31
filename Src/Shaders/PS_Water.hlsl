// water over the picture which is behind it: refraction of a copy of it, color by the depth, reflection of the sky and the lights
Texture2D t_depth : register(t3);
Texture2D t_scene : register(t4); // the picture without water, HDR
SamplerState s_linear : register(s0);

#include "Lighting.hlsli"
#include "Water.hlsli"

static const float _reflectivity = 0.02f; // of water seen straight from above
static const float _shoreDepth = 0.25f; // over which the water begins, in meters
static const float _refraction = 0.6f; // meters by which steep waves move what is seen, in water of 1 m and more

float Hash(float2 cell)
{
    float3 p = frac(float3(cell.xyx) * 0.1031f);
    p += dot(p, p.yzx + 33.33f);

    return frac((p.x + p.y) * p.z);
}

// slope of value noise with cells of size 1
float2 NoiseSlope(float2 position)
{
    const float2 cell = floor(position);
    const float2 f = position - cell;

    const float2 smooth = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
    const float2 slope = 30.0f * f * f * (f * (f - 2.0f) + 1.0f);

    const float a = Hash(cell);
    const float b = Hash(cell + float2(1.0f, 0.0f));
    const float c = Hash(cell + float2(0.0f, 1.0f));
    const float d = Hash(cell + float2(1.0f, 1.0f));

    return slope * float2(lerp(b - a, d - c, smooth.y), lerp(c - a, d - b, smooth.x));
}

// two layers which move across each other. A layer whose waves are smaller than a pixel fades out
float2 GetWaveSlope(WaterInstance instance, float2 position, float footprint)
{
    static const float2x2 turn = { 0.8f, -0.6f, 0.6f, 0.8f };

    const float2 moved = b_time * instance.waveSpeed * float2(0.8f, 0.6f);
    const float smallSize = instance.waveSize * 0.37f;

    const float2 large = NoiseSlope((position + moved) / instance.waveSize) * saturate(1.5f - 3.0f * footprint / instance.waveSize);
    const float2 small = mul(NoiseSlope(mul(turn, position - moved.yx * 0.7f) / smallSize), turn) * saturate(1.5f - 3.0f * footprint / smallSize);

    return (large + 0.6f * small) * instance.waveStrength;
}

float GetViewDepth(float depth)
{
    return b_projectionW / (depth - b_projectionZ);
}

float3 GetViewPosition(int2 pixel, float depth, float2 size)
{
    const float2 uv = (pixel + 0.5f) / size;
    const float z = GetViewDepth(depth);

    return float3((uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f) - float2(b_offsetX, b_offsetY)) / float2(b_projectionX, b_projectionY) * z, z);
}

float GetWorldHeight(float3 viewPosition)
{
    return mul(t_sceneLighting[0].inverseView, float4(viewPosition, 1.0f)).y;
}

float3 GetSkyColor(float3 direction)
{
    // textured skies are not read, the ambient color stands for them
    if (t_sceneLighting[0].skyMode != 1)
        return t_sceneLighting[0].ambientSky;

    return lerp(t_sceneLighting[0].skyHorizon, t_sceneLighting[0].skyZenith, sqrt(saturate(direction.y)));
}

float4 PSMain(WaterVSOut input) : SV_TARGET
{
    float2 size;
    t_depth.GetDimensions(size.x, size.y);

    const int2 pixel = int2(input.position.xy);
    const float sceneDepth = t_depth.Load(int3(pixel, 0)).r;

    // the depth test, the depth buffer is read here
    if (input.position.z > sceneDepth)
        discard;

    const WaterInstance instance = t_instances[input.instance];

    const float footprint = max(length(ddx(input.worldPosition.xz)), length(ddy(input.worldPosition.xz)));
    const float2 slope = GetWaveSlope(instance, input.worldPosition.xz, footprint);
    const float3 worldNormal = normalize(float3(-slope.x, 1.0f, -slope.y));

    // the view matrix only turns, so its inverse is used from the other side
    const float3x3 toWorld = (float3x3)t_sceneLighting[0].inverseView;
    const float3 normal = mul(worldNormal, toWorld);
    const float3 viewUp = mul(float3(0.0f, 1.0f, 0.0f), toWorld);

    const float waterDepth = input.worldPosition.y - GetWorldHeight(GetViewPosition(pixel, sceneDepth, size));

    // what is behind, moved by the waves
    int2 behindPixel = pixel;
    float behindDepth = sceneDepth;
    {
        const float2 tilt = (normal - viewUp).xy * (_refraction * saturate(waterDepth));
        const float2 offset = tilt * float2(b_projectionX, -b_projectionY) * 0.5f / max(input.viewPosition.z, 1.0f);
        const int2 moved = clamp(int2(input.position.xy + offset * size), int2(0, 0), int2(size) - 1);
        const float movedDepth = t_depth.Load(int3(moved, 0)).r;

        // nothing which stands in front of the water may appear in it
        if (movedDepth > input.position.z)
        {
            behindPixel = moved;
            behindDepth = movedDepth;
        }
    }

    const float3 behind = t_scene.Load(int3(behindPixel, 0)).rgb;
    const float thickness = length(GetViewPosition(behindPixel, behindDepth, size) - input.viewPosition);

    Surface surface;
    surface.viewPosition = input.viewPosition;
    surface.N = normal;
    surface.V = normalize(-input.viewPosition);
    surface.diffuse = instance.color;
    surface.F0 = _reflectivity;
    surface.roughness = instance.roughness;
    surface.metalness = 0.0f;
    surface.occlusion = 1.0f;

    const ReflectedLight light = ShadeLights(surface);

    const float3 view = normalize(mul(toWorld, surface.V));
    float3 reflected = reflect(-view, worldNormal);
    // waves can turn the ray downwards, where only other water would be
    reflected.y = abs(reflected.y);

    // the soft shore: in very shallow water only the bed is seen
    const float shore = saturate(waterDepth / _shoreDepth);
    const float fresnel = FrenselSchlick(surface.F0, saturate(dot(surface.N, surface.V))).x * shore;
    const float transmittance = lerp(1.0f, exp(-thickness / instance.clarity), shore);

    const float3 own = light.diffuse * (1.0f - transmittance) * (1.0f - fresnel) + GetSkyColor(reflected) * fresnel + light.specular * shore;
    const float behindWeight = transmittance * (1.0f - fresnel);

    // the picture behind already has its fog
    return float4(ApplyFog(own, input.viewPosition, 1.0f - behindWeight) + behind * behindWeight, 1.0f);
}
