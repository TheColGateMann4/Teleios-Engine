// keeps the material and lets thin bands of light run up over it, by the height in the world
void ShadeSurface(SurfaceInput input, inout SurfaceOutput surface)
{
    const float phase = frac(input.worldPosition.y * input.parameters.density - input.time * input.parameters.speed);
    const float band = smoothstep(0.78f, 0.86f, phase) * (1.0f - smoothstep(0.9f, 0.98f, phase));

    surface.diffuse *= input.tint.rgb;
    surface.emissive = input.parameters.color.rgb * band * input.parameters.glowStrength;
}
