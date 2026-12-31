Texture2D t_textures[] : register(t0);
SamplerState s_sampler : register(s0);

cbuffer bloom : register(b0)
{
    uint b_sourceIndex;
    uint b_prefilter;
    float2 b_sourceTexelSize;
    float b_exposureScale;
    float b_threshold;
    float b_knee;
    float b_scatter;
};

// tent filter of the smaller level, blended into the larger one by the scatter value
float4 PSMain(float2 textureCoords : TEXCOORDS) : SV_TARGET
{
    float3 color = 0.0f;

    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++)
        {
            const float weight = (2 - abs(x)) * (2 - abs(y)) / 16.0f;

            color += weight * t_textures[b_sourceIndex].SampleLevel(s_sampler, textureCoords + float2(x, y) * b_sourceTexelSize, 0.0f).rgb;
        }

    // premultiplied: the larger level keeps the rest
    return float4(color * b_scatter, b_scatter);
}
