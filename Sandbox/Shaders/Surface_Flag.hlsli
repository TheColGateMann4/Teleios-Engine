// cloth which is held at the left edge of its texture coordinates and waves more the further from it
#define SURFACE_HAS_VERTEX

void MoveVertex(SurfaceVertexInput input, inout SurfaceVertex vertex)
{
    const float frequency = input.parameters.frequency;
    const float phase = input.position.x * frequency + input.position.z * frequency * 0.4f - input.time * input.parameters.speed;
    const float hold = input.textureCoords.x;
    const float height = input.parameters.amplitude * hold;

    vertex.position.y += sin(phase) * height + sin(phase * 2.3f + 1.7f) * height * 0.25f;

    const float slope = (cos(phase) + cos(phase * 2.3f + 1.7f) * 0.575f) * frequency * height;
    vertex.normal = normalize(float3(-slope, 1.0f, -slope * 0.4f));
}

void ShadeSurface(SurfaceInput input, inout SurfaceOutput surface)
{
    const float weave = SampleSurfaceTexture(cloth, input.textureCoords * float2(2.0f, 1.25f)).r;

    // slanted stripes with a wavy edge
    const float across = input.textureCoords.x * 1.5f + input.textureCoords.y + sin((input.textureCoords.x - input.textureCoords.y) * 11.0f) * 0.06f;
    const float mark = smoothstep(-0.08f, 0.08f, sin(across * 10.0f));

    surface.diffuse = lerp(input.parameters.color.rgb, input.parameters.stripeColor.rgb, mark) * (0.75f + 0.25f * weave) * input.tint.rgb;
    surface.roughness = 0.75f;
}
