// a ball of dark crust which pulses and swells, with glowing veins
#define SURFACE_HAS_VERTEX

float CoreHash(float3 cell)
{
    return frac(sin(dot(cell, float3(127.1f, 311.7f, 74.7f))) * 43758.5453f);
}

// smooth noise between 0 and 1
float CoreNoise(float3 position)
{
    const float3 cell = floor(position);
    float3 t = position - cell;
    t = t * t * (3.0f - 2.0f * t);

    const float bottomBack = lerp(CoreHash(cell), CoreHash(cell + float3(1.0f, 0.0f, 0.0f)), t.x);
    const float topBack = lerp(CoreHash(cell + float3(0.0f, 1.0f, 0.0f)), CoreHash(cell + float3(1.0f, 1.0f, 0.0f)), t.x);
    const float bottomFront = lerp(CoreHash(cell + float3(0.0f, 0.0f, 1.0f)), CoreHash(cell + float3(1.0f, 0.0f, 1.0f)), t.x);
    const float topFront = lerp(CoreHash(cell + float3(0.0f, 1.0f, 1.0f)), CoreHash(cell + float3(1.0f, 1.0f, 1.0f)), t.x);

    return lerp(lerp(bottomBack, topBack, t.y), lerp(bottomFront, topFront, t.y), t.z);
}

float GetCoreNoise(float3 position, float time, SurfaceParameters parameters)
{
    const float3 moved = position * parameters.scale + float3(0.0f, -time * parameters.speed * 0.5f, 0.0f);

    return CoreNoise(moved) * 0.7f + CoreNoise(moved * 2.3f + time * parameters.speed * 0.3f) * 0.3f;
}

float GetCorePulse(float time, SurfaceParameters parameters)
{
    return 0.5f + 0.5f * sin(time * parameters.speed * 2.0f);
}

void MoveVertex(SurfaceVertexInput input, inout SurfaceVertex vertex)
{
    const float noise = GetCoreNoise(input.position, input.time, input.parameters);
    const float swell = (noise - 0.5f) * 1.6f + (GetCorePulse(input.time, input.parameters) - 0.5f) * 0.4f;

    // the normal of the sphere stays, the veins hide that the lighting doesn't follow the bumps
    vertex.position += input.normal * swell * input.parameters.amplitude;
}

void ShadeSurface(SurfaceInput input, inout SurfaceOutput surface)
{
    const float noise = GetCoreNoise(input.objectPosition, input.time, input.parameters);
    const float vein = pow(saturate(1.0f - abs(noise - 0.5f) * 5.0f), 2.0f);
    const float pulse = 0.65f + 0.35f * GetCorePulse(input.time, input.parameters);

    surface.diffuse = float3(0.05f, 0.03f, 0.03f) * input.tint.rgb;
    surface.roughness = 0.75f;
    surface.emissive = input.parameters.glow.rgb * input.parameters.glowStrength * (vein + 0.04f) * pulse;
}
