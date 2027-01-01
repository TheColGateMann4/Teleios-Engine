// what a FullscreenEffectPass binds for its pixel shader. The constants of the effect are a cbuffer at b0,
// which the shader declares itself, in the order of the layout of its description.
// Inputs are only bound if the description asks for them

Texture2D t_sceneColor : register(t0); // what the target held before the effect
Texture2D<float> t_depth : register(t1); // of the scene, 1 at the far plane
Texture2D t_normals : register(t2); // camera space stored as 0..1
Texture2D t_albedo : register(t3); // rt0: diffuse, A: roughness
Texture2D t_material : register(t4); // rt1: reflectivity, A: metalness

SamplerState s_linear : register(s0); // both clamp
SamplerState s_point : register(s1);

cbuffer effectCamera : register(b1)
{
    matrix b_inverseProjection; // jittered while upscaled, as the depth was drawn
    matrix b_inverseView;
    float3 b_cameraPosition;
    float b_padding;
    float2 b_targetSize; // in pixels
    float2 b_texelSize;
};

// of VS_Fullscreen
struct EffectInput
{
    float2 uv : TEXCOORDS;
};

// position in camera space of a value of t_depth
float3 GetViewPosition(float2 uv, float depth)
{
    const float4 clip = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, depth, 1.0f);
    const float4 view = mul(b_inverseProjection, clip);

    return view.xyz / view.w;
}

float3 GetWorldPosition(float2 uv, float depth)
{
    return mul(b_inverseView, float4(GetViewPosition(uv, depth), 1.0f)).xyz;
}
