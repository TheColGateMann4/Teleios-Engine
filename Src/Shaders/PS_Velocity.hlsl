// writes the velocity: UV of the last frame minus UV of this one, both without jitter
struct PSIn
{
    float4 currentClip : CURRENT_CLIP;
    float4 previousClip : PREVIOUS_CLIP;
    float4 position : SV_POSITION;
};

float2 PSMain(PSIn input) : SV_TARGET
{
    // behind the camera of the last frame there is no position on its screen
    if (input.previousClip.w <= 0.0f)
        return float2(0.0f, 0.0f);

    return (input.previousClip.xy / input.previousClip.w - input.currentClip.xy / input.currentClip.w) * float2(0.5f, -0.5f);
}
