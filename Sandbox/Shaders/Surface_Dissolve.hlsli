// leaves out what lies below a noise threshold, with a glowing rim around the holes
void ShadeSurface(SurfaceInput input, inout SurfaceOutput surface)
{
    const float3 cell = input.objectPosition * input.parameters.scale;
    const float noise = frac(sin(dot(floor(cell), float3(12.9898f, 78.233f, 37.719f))) * 43758.5453f);
    const float amount = saturate(input.parameters.amount + input.data.x);

    surface.opacity = noise - amount + 0.5f;
    surface.diffuse *= input.tint.rgb;

    if (noise - amount < 0.08f && amount > 0.0f)
        surface.emissive = input.parameters.glow.rgb * input.parameters.glowStrength;
}
