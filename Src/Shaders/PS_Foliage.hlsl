// into the G-buffer, as PS_GBuffer of the metalness workflow without reflections
struct VSOut
{
    float3 normal : NORMAL;
    float3 upNormal : UP_NORMAL;
    float4 color : COLOR;
    float4 position : SV_POSITION;
};

// rt0 RGB: diffuse, A: roughness
// rt1 RGB: reflectivity, A: metalness
// rt2 RGB: normal A: flags
struct PSOut
{
    float4 rt0 : SV_TARGET0;
    float4 rt1 : SV_TARGET1;
    float4 rt2 : SV_TARGET2;
};

#define FLAG_WORKFLOW_METALNESS (1 << 0)

PSOut PSMain(VSOut input, bool isFrontFace : SV_IsFrontFace)
{
    float3 normal = normalize(input.normal);

    if (!isFrontFace)
        normal = -normal;

    // mostly lit as the ground is, a thin blade would otherwise be black from one side
    normal = normalize(lerp(normal, normalize(input.upNormal), 0.65f));

    PSOut psout;
    psout.rt0 = float4(saturate(input.color.rgb), input.color.a);
    psout.rt1 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    psout.rt2 = float4(normal * 0.5f + 0.5f, FLAG_WORKFLOW_METALNESS / 255.0f);

    return psout;
}
