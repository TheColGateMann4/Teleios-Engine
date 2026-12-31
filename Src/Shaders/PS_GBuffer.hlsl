#ifdef TEXTURE_ANY
    Texture2D t_textures[] : register(t0);
    SamplerState s_sampler : register(s0);
#endif

cbuffer modelBuffer : register(b1)
{
    float3 b_ambient;
    float3 b_diffuse;

#ifdef METALNESS_PIPELINE
    float3 b_reflectivity;

    float b_metalness;
    float b_roughness;
#else
    float3 b_specularColor;
    bool b_specularMapOnlyOneChannel;

    float b_specular;
    float b_glosiness;
#endif
    
    float b_opacity;
}

#ifdef TEXTURE_ANY
    // of the pass, has to be the same as in PS_Depth
    cbuffer mipConstants : register(b3)
    {
        float b_mipBias;
    }

    float4 SampleTexture(uint id, float2 tc)
    {
        return t_textures[id].SampleBias(s_sampler, tc, b_mipBias);
    }

    cbuffer textureIds : register(b2)
    {
        #ifdef TEXTURE_DIFFUSE
            uint b_diffuseTextureID;
        #endif
        
        #ifdef TEXTURE_NORMAL
            uint b_normalTextureID;
        #endif
        
#if defined(METALNESS_PIPELINE)
        #ifdef METALNESS_ROUGHNESS_ONE_TEXTURE
            uint b_metalnessRoughnessTextureID;
        #else
            #ifdef TEXTURE_METALNESS
                    uint b_metalnessTextureID;
            #endif
                
            #ifdef TEXTURE_ROUGHNESS
                    uint b_roughnessTextureID;
            #endif
        #endif

        #ifdef TEXTURE_REFLECTIVITY
            uint b_reflectivityTextureID;
        #endif
      

#elif defined(SPECULAR_PIPELINE)
        #ifdef TEXTURE_SPECULAR
            uint b_specularTextureID;
        #endif
        
        #ifdef TEXTURE_GLOSINESS
            uint b_glosinessTextureID;
        #endif
#endif
         
        #ifdef TEXTURE_AMBIENT
            uint b_ambientTextureID;
        #endif
        
        #ifdef TEXTURE_OPACITY
            uint b_opacityTextureID;
        #endif
        
        #ifdef TEXTURE_ENVIRONMENT_MAP
            uint b_environmentMapID;
        #endif
    }
#endif

#define FLAG_WORKFLOW_METALNESS (1 << 0)
#define FLAG_WORKFLOW_SPECULAR (1 << 1)
#define FLAG_UNLIT (1 << 2)

float GetFlagData(uint flags)
{
    return flags / 255.0f;
}

#ifdef FORWARD_LIT
#include "Lighting.hlsli"

// premultiplied by the alpha, except the specular light
struct PSOut
{
    float4 color : SV_TARGET;
};
#else
// rt0 RGB: diffuse, A: roughness
// rt1 RGB: reflectivity, A: metalness
// rt2 RGB: normal A: flags

struct PSOut
{
    float4 rt0 : SV_TARGET0;
    float4 rt1 : SV_TARGET1;
    float4 rt2 : SV_TARGET2;
};
#endif

PSOut PSMain(
#ifdef FORWARD_LIT
    float3 viewPosition : CAMERAPOSITION, // has to be in the order of VSOut
#endif

#ifdef INPUT_TEXCCORDS  
    float2 textureCoords : TEXCOORDS,
#endif

#ifdef INPUT_NORMAL  
    float3 normal : NORMAL,
#endif

#ifdef INPUT_TANGENT  
    float3 tangent : TANGENT,
#endif

#ifdef INPUT_BITANGENT  
    float3 bitangent : BITANGENT,
#endif

    bool isFrontFace : SV_IsFrontFace
)
{
    
#ifdef FLIP_TEXTURE_U
    textureCoords.x = 1.0f - textureCoords.x;
#endif

#ifdef TEXTURE_NORMAL
    {
        // transpose() since matrices on gpu have to be transposed
        const float3x3 tangentRotationMatrix = transpose(float3x3(
            tangent,
            bitangent,
            normal
        ));
        
        const float3 normalMapSample = SampleTexture(b_normalTextureID, textureCoords).rgb * 2.0f - 1.0f;
        
        normal = normalize(mul(tangentRotationMatrix, normalMapSample));
    }
#endif
    
#ifdef TEXTURE_DIFFUSE
    // render textures can be brighter than 1, a material colour is not
    float4 diffuseSample = saturate(SampleTexture(b_diffuseTextureID, textureCoords));
    float3 diffuse = diffuseSample.rgb;

#ifndef IGNORE_DIFFUSE_ALPHA
        float textureOpacity = diffuseSample.a;
#else
        float textureOpacity = b_opacity;
#endif
#else
    float3 diffuse = b_diffuse;
    float textureOpacity = b_opacity;
#endif
    
    
#if defined(METALNESS_PIPELINE)
    #ifdef METALNESS_ROUGHNESS_ONE_TEXTURE
        float3 metalnessRoughnessSample = SampleTexture(b_metalnessRoughnessTextureID, textureCoords).rgb;
        
        float metalness = metalnessRoughnessSample.b;
        float roughness = metalnessRoughnessSample.g;
    #else
        #ifdef TEXTURE_METALNESS
            float metalness = SampleTexture(b_metalnessTextureID, textureCoords).r;
        #else
            float metalness = b_metalness;
        #endif
            
        
        #ifdef TEXTURE_ROUGHNESS
            float roughness = SampleTexture(b_roughnessTextureID, textureCoords).r;
        #else
            float roughness = b_roughness;
        #endif
    #endif
        metalness = saturate(metalness);
        metalness = (metalness < 0.05f) ? 0.0f : metalness;
        
        roughness = clamp(roughness, 0.04f, 1.0f);   
        
    #ifdef TEXTURE_REFLECTIVITY
        float3 reflectivity = SampleTexture(b_reflectivityTextureID, textureCoords).rgb;
    #else
        float3 reflectivity = b_reflectivity;
    #endif
#elif defined (SPECULAR_PIPELINE)
    #ifdef TEXTURE_SPECULAR
        float3 specular = float3(0.0f, 0.0f, 0.0f);
        if(b_specularMapOnlyOneChannel)
        {
            const float specularSample = SampleTexture(b_specularTextureID, textureCoords).r;
            specular = float3(specularSample, specularSample, specularSample);
        }
        else
            specular = SampleTexture(b_specularTextureID, textureCoords).rgb; 
    #else
        float3 specular = b_specularColor;
    #endif
    
    #ifdef TEXTURE_GLOSINESS
        float glosiness = SampleTexture(b_glosinessTextureID, textureCoords).r;
    #else
        float glosiness = b_glosiness;
    #endif
#endif

    
    
#ifdef TEXTURE_AMBIENT
    float3 ambient = SampleTexture(b_ambientTextureID, textureCoords).rgb;
#else
    float3 ambient = b_ambient;
#endif
    
    
#ifdef TEXTURE_OPACITY
    float opacity = SampleTexture(b_opacityTextureID, textureCoords).r;
#else
    float opacity = b_opacity;
#endif
    
    if (!isFrontFace)
        normal = -normal;
    
    uint flags = 0;
#if defined(METALNESS_PIPELINE)
    flags |= FLAG_WORKFLOW_METALNESS;
#elif defined (SPECULAR_PIPELINE)
    flags |= FLAG_WORKFLOW_SPECULAR;
#endif    
#ifdef UNLIT
    flags |= FLAG_UNLIT;
#endif
    
    PSOut psout;
    
#ifdef FORWARD_LIT
#if defined(TEXTURE_DIFFUSE) && !defined(IGNORE_DIFFUSE_ALPHA)
    // cut away texels keep no specular light either
    clip(textureOpacity - 0.5f / 255.0f);
    const float alpha = saturate(opacity * textureOpacity);
#else
    const float alpha = saturate(opacity);
#endif
    
#ifdef UNLIT
    // shows its own colour, as screens do
    const float3 color = saturate(diffuse) * alpha;
#else
    Surface surface;
    surface.viewPosition = viewPosition;
    surface.N = normalize(normal);
    surface.V = normalize(-viewPosition);
    surface.diffuse = saturate(diffuse);
    // the screen space occlusion is that of the surfaces in the G-buffer
    surface.occlusion = 1.0f;
    
    // the same values as PS_Lightning reads from the G-buffer
#if defined(METALNESS_PIPELINE)
    surface.metalness = metalness;
    surface.roughness = max(roughness, 0.045f);
    surface.F0 = lerp(float3(0.04f, 0.04f, 0.04f), surface.diffuse, metalness) * saturate(reflectivity);
#elif defined (SPECULAR_PIPELINE)
    surface.metalness = 0.0f;
    surface.roughness = max(1.0f - saturate(glosiness), 0.045f);
    surface.F0 = saturate(specular);
#else
    surface.metalness = 0.0f;
    surface.roughness = 1.0f;
    surface.F0 = float3(0.0f, 0.0f, 0.0f);
#endif
    
    const ReflectedLight light = ShadeLights(surface);
    const float3 color = light.diffuse * alpha + light.specular;
#endif
    
    psout.color = float4(ApplyFog(color, viewPosition, alpha), alpha);
#else
#if defined(METALNESS_PIPELINE)
    psout.rt0 = float4(diffuse, roughness);
    psout.rt1 = float4(reflectivity, metalness);
#elif defined (SPECULAR_PIPELINE)
    psout.rt0 = float4(diffuse, glosiness);
    psout.rt1 = float4(specular, 0.0f);
#else
    psout.rt0 = float4(diffuse, 0.0f);
    psout.rt1 = float4(0.0f, 0.0f, 0.0f, 0.0f);
#endif
    
    // lighting pass decodes this from 0..1
    psout.rt2 = float4(normalize(normal) * 0.5f + 0.5f, GetFlagData(flags));
#endif
    
    return psout;
}