// part of the colour which glows. The knee is how far below the threshold it fades in
float3 GetBright(float3 color, float threshold, float knee)
{
    const float brightness = max(color.r, max(color.g, color.b));

    float soft = clamp(brightness - threshold + knee, 0.0f, 2.0f * knee);
    soft = soft * soft / (4.0f * knee + 0.0001f);

    return color * (max(soft, brightness - threshold) / max(brightness, 0.0001f));
}
