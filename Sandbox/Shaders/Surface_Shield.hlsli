// a force field: nearly clear where one looks straight through it, bright at its rim, with lines which run up
void ShadeSurface(SurfaceInput input, inout SurfaceOutput surface)
{
    // the normal is in camera space, so its z says how much the surface faces the camera
    const float rim = pow(1.0f - saturate(abs(input.viewNormal.z)), 2.0f);
    const float phase = frac(input.objectPosition.y * input.parameters.density - input.time * input.parameters.speed);
    const float band = smoothstep(0.75f, 0.9f, phase) * (1.0f - smoothstep(0.92f, 1.0f, phase));

    surface.diffuse = input.parameters.color.rgb * input.tint.rgb;
    surface.opacity = saturate(0.06f + rim * 0.7f + band * 0.25f);
    surface.roughness = 0.1f;
    surface.emissive = input.parameters.color.rgb * (rim * 1.5f + band * 0.8f) * input.parameters.glowStrength;
}
