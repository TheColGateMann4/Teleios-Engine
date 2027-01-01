// a flag or water like sheet: waves which run along x, coloured by their height
#define SURFACE_HAS_VERTEX

float GetWaveHeight(float3 position, float time, SurfaceParameters parameters, out float slope)
{
    const float phase = position.x * parameters.frequency + position.z * parameters.frequency * 0.35f + time * parameters.speed;

    slope = cos(phase) * parameters.frequency * parameters.amplitude;

    return sin(phase) * parameters.amplitude;
}

void MoveVertex(SurfaceVertexInput input, inout SurfaceVertex vertex)
{
    float slope;
    vertex.position.y += GetWaveHeight(input.position, input.time, input.parameters, slope);
    vertex.normal = normalize(input.normal + float3(-slope, 0.0f, -slope * 0.35f) * abs(input.normal.y));
}

void ShadeSurface(SurfaceInput input, inout SurfaceOutput surface)
{
    const float stripes = SampleSurfaceTexture(pattern, input.textureCoords).r;
    float slope;
    const float height = GetWaveHeight(input.objectPosition, input.time, input.parameters, slope);
    const float crest = saturate(height / max(input.parameters.amplitude, 0.001f));

    surface.diffuse = lerp(input.parameters.color.rgb, float3(1.0f, 1.0f, 1.0f), crest * 0.35f) * (0.6f + 0.4f * stripes) * input.tint.rgb;
    surface.roughness = input.parameters.roughness;
}
