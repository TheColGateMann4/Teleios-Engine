// turns the scene, which is linear and may be brighter than 1, into what the screen shows

#include "Bloom.hlsli"

Texture2D t_scene : register(t0);
Texture2D t_bloom : register(t1); // half of the size, exposed
SamplerState s_sampler : register(s0);

cbuffer postProcess : register(b0)
{
    float3 b_colorFilter;
    float b_exposureScale;
    uint b_toneMapping;
    float b_contrast;
    float b_saturation;
    uint b_srgbOutput;
    float b_vignetteStrength;
    float b_vignetteRadius;
    float b_vignetteSoftness;
    uint b_dither;
    float b_bloomIntensity;
    float b_bloomThreshold;
    float b_bloomKnee;
};

#define TONE_MAPPING_ACES 1
#define TONE_MAPPING_REINHARD 2
#define TONE_MAPPING_NEUTRAL 3

static const float _middleGrey = 0.18f;

// fit of the ACES reference and output transforms by Stephen Hill
float3 ToneMapAces(float3 color)
{
    static const float3x3 inputMatrix =
    {
        { 0.59719f, 0.35458f, 0.04823f },
        { 0.07600f, 0.90834f, 0.01566f },
        { 0.02840f, 0.13383f, 0.83777f }
    };
    static const float3x3 outputMatrix =
    {
        { 1.60475f, -0.53108f, -0.07367f },
        { -0.10208f, 1.10813f, -0.00605f },
        { -0.00327f, -0.07276f, 1.07602f }
    };

    const float3 v = mul(inputMatrix, color);
    const float3 a = v * (v + 0.0245786f) - 0.000090537f;
    const float3 b = v * (0.983729f * v + 0.4329510f) + 0.238081f;

    return mul(outputMatrix, a / b);
}

// the highlight compression of Khronos PBR Neutral, without its offset for Fresnel reflections,
// which would darken everything
float3 ToneMapNeutral(float3 color)
{
    static const float start = 0.8f;
    static const float desaturation = 0.15f;

    const float peak = max(color.r, max(color.g, color.b));

    if (peak < start)
        return color;

    const float d = 1.0f - start;
    const float newPeak = 1.0f - d * d / (peak + d - start);
    const float white = 1.0f - 1.0f / (desaturation * (peak - newPeak) + 1.0f);

    // very bright colours go towards white
    return lerp(color * (newPeak / peak), newPeak, white);
}

float3 EncodeSrgb(float3 color)
{
    const float3 low = color * 12.92f;
    const float3 high = 1.055f * pow(color, 1.0f / 2.4f) - 0.055f;

    return float3(
        color.r <= 0.0031308f ? low.r : high.r,
        color.g <= 0.0031308f ? low.g : high.g,
        color.b <= 0.0031308f ? low.b : high.b);
}

float4 PSMain(float2 textureCoords : TEXCOORDS, float4 position : SV_POSITION) : SV_TARGET
{
    // max and min also replace NaN and infinity
    float3 color = min(max(t_scene.Load(int3(position.xy, 0)).rgb, 0.0f), 65000.0f);

    color *= b_exposureScale;

    // part of the bright light is moved into the glow around it, so that the picture doesn't gain light
    if (b_bloomIntensity > 0.0f)
    {
        const float3 bloom = t_bloom.SampleLevel(s_sampler, textureCoords, 0.0f).rgb;

        color = max(color + b_bloomIntensity * (bloom - GetBright(color, b_bloomThreshold, b_bloomKnee)), 0.0f);
    }

    color *= b_colorFilter;

    if (b_contrast != 1.0f)
        color = _middleGrey * pow(color / _middleGrey, b_contrast);

    if (b_saturation != 1.0f)
        color = max(lerp(dot(color, float3(0.2126f, 0.7152f, 0.0722f)), color, b_saturation), 0.0f);

    if (b_toneMapping == TONE_MAPPING_ACES)
        color = ToneMapAces(color);
    else if (b_toneMapping == TONE_MAPPING_REINHARD)
        color = color / (1.0f + color);
    else if (b_toneMapping == TONE_MAPPING_NEUTRAL)
        color = ToneMapNeutral(color);

    if (b_vignetteStrength > 0.0f)
    {
        // 0 in the middle of the screen, 1 in the corners
        const float distance = length(textureCoords - 0.5f) * sqrt(2.0f);

        color *= 1.0f - b_vignetteStrength * smoothstep(b_vignetteRadius, b_vignetteRadius + b_vignetteSoftness, distance);
    }

    color = saturate(color);

    if (b_srgbOutput)
        color = EncodeSrgb(color);

    if (b_dither)
    {
        // interleaved gradient noise, fixed for each pixel
        const float noise = frac(52.9829189f * frac(dot(position.xy, float2(0.06711056f, 0.00583715f))));

        color += (noise - 0.5f) / 255.0f;
    }

    return float4(color, 1.0f);
}
