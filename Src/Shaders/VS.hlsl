struct TransformModelData
{
    row_major matrix transform;
};

StructuredBuffer<TransformModelData> modelTransforms : register(t0);

// tint and data of each object, indexed like the transforms. Has to match InstancePropertiesData
struct InstanceProperties
{
    float4 tint;
    float4 data;
    float4 previousData; // of the last frame
};

StructuredBuffer<InstanceProperties> instanceProperties : register(t6);

#ifndef NUM_CAMERAS
#define NUM_CAMERAS 128 // has to match SceneLimits::maxCameraSlots
#endif

struct CameraData
{
    row_major matrix view;
    row_major matrix projection;
};

cbuffer cameraTransforms : register(b1)
{
	CameraData cameras[NUM_CAMERAS];
};

cbuffer cameraConstants : register(b2)
{
    int cameraTransformIndex;
}

// scene indices of the visible instances of all draws
StructuredBuffer<uint> instanceSceneIndices : register(t1);

cbuffer instanceConstants : register(b3)
{
    uint firstInstance;
}

#ifdef INPUT_SKINNING
struct SkinMatrixData
{
    row_major matrix transform;
};

// skinning matrices of all skins, and the first one of the skin of each scene index
StructuredBuffer<SkinMatrixData> skinMatrices : register(t2);
StructuredBuffer<uint> skinOffsets : register(t3);
#endif

#ifdef OUTPUT_VELOCITY
#include "Velocity.hlsli"

// of the last frame
StructuredBuffer<TransformModelData> previousTransforms : register(t4);

#ifdef INPUT_SKINNING
StructuredBuffer<SkinMatrixData> previousSkinMatrices : register(t5);
#endif
#endif

// after the skinning and velocity buffers, which Surface.hlsli knows nothing about
#ifdef SURFACE_SHADER
#define SURFACE_VERTEX_STAGE
#include "Surface.hlsli"

// where the vertex is moved, in the space of the mesh
SurfaceVertex GetSurfaceVertex(SurfaceVertexInput input, bool isPrevious)
{
    SurfaceVertex vertex;
    vertex.position = input.position;
    vertex.normal = input.normal;

    input.time = isPrevious ? b_surfacePreviousTime : b_surfaceTime;
    input.parameters = GetSurfaceParameters(isPrevious);

#ifdef SURFACE_HAS_VERTEX
    MoveVertex(input, vertex);
#endif

    return vertex;
}
#endif

struct VSOut
{
#ifdef OUTPUT_VELOCITY
	float4 currentClip : CURRENT_CLIP; // without jitter
	float4 previousClip : PREVIOUS_CLIP;
#endif

#ifdef OUTPUT_CAMAERAPOS
	float3 cameraPosition : CAMERAPOSITION;
#endif

// some variants read the attributes only to move the vertex
#ifndef SURFACE_NO_OUTPUTS
#ifdef INPUT_TEXCCORDS  
	float2 textureCoords : TEXCOORDS;
#endif

#ifdef INPUT_NORMAL
	float3 normal : NORMAL;
#endif

#ifdef INPUT_TANGENT  
     float3 tangent : TANGENT;
#endif	

#ifdef INPUT_BITANGENT  
     float3 bitangent : BITANGENT;
#endif	

#ifdef SURFACE_SHADER
	float3 worldPosition : WORLDPOSITION;
	float3 objectPosition : OBJECTPOSITION;
	float4 color : SURFACECOLOR;
#endif

#ifdef INPUT_NORMAL
	// only the lit variants and those which clip, which all have normals
	nointerpolation float4 tint : INSTANCETINT;
#ifdef SURFACE_SHADER
	nointerpolation float4 data : INSTANCEDATA;
#endif
#endif
#endif

	// precise, so that the velocity variant passes the depth test against the others
	precise float4 position : SV_POSITION;
};

VSOut VSMain(
	float3 position : POSITION
    , uint instanceID : SV_InstanceID // doesn't include the start instance of the draw
	
#ifdef INPUT_TEXCCORDS  
     , float2 textureCoords : TEXCOORDS
#endif

#ifdef INPUT_NORMAL  
     , float3 normal : NORMAL
#endif	

#ifdef INPUT_TANGENT  
     , float3 tangent : TANGENT
#endif	

#ifdef INPUT_BITANGENT  
     , float3 bitangent : BITANGENT
#endif	

#ifdef INPUT_COLOR
     , float4 color : COLOR
#endif

#ifdef INPUT_SKINNING
     , uint4 blendIndices : BLENDINDICES
     , float4 blendWeights : BLENDWEIGHT
#endif

	)
{
#ifdef OUTPUT_VELOCITY
    const float3 localPosition = position;
#endif

#ifdef INPUT_SKINNING
    {
        const uint firstMatrix = skinOffsets[instanceSceneIndices[firstInstance + instanceID]];
        
        // precise, since depth, shadow and G-buffer variants have to get exactly the same position
        precise matrix skin =
            skinMatrices[firstMatrix + blendIndices.x].transform * blendWeights.x +
            skinMatrices[firstMatrix + blendIndices.y].transform * blendWeights.y +
            skinMatrices[firstMatrix + blendIndices.z].transform * blendWeights.z +
            skinMatrices[firstMatrix + blendIndices.w].transform * blendWeights.w;
        
        precise float3 skinnedPosition = mul(float4(position, 1.0f), skin).xyz;
        position = skinnedPosition;
        
#ifdef INPUT_NORMAL  
        normal = mul(normal, (float3x3)skin);
#endif

#ifdef INPUT_TANGENT  
        tangent = mul(tangent, (float3x3)skin);
#endif

#ifdef INPUT_BITANGENT  
        bitangent = mul(bitangent, (float3x3)skin);
#endif
    }
#endif
    
    row_major matrix transform = modelTransforms[instanceSceneIndices[firstInstance + instanceID]].transform;
    
#ifdef SURFACE_SHADER
    SurfaceVertexInput surfaceInput = (SurfaceVertexInput)0;
    surfaceInput.position = position;
#ifdef INPUT_NORMAL
    surfaceInput.normal = normal;
#endif
#ifdef INPUT_TEXCCORDS
    surfaceInput.textureCoords = textureCoords;
#endif
#ifdef INPUT_COLOR
    surfaceInput.color = color;
#else
    surfaceInput.color = 1.0f;
#endif
    {
        const InstanceProperties properties = instanceProperties[instanceSceneIndices[firstInstance + instanceID]];
        surfaceInput.tint = properties.tint;
        surfaceInput.data = properties.data;
    }
    surfaceInput.objectToWorld = transform;

    {
        const SurfaceVertex vertex = GetSurfaceVertex(surfaceInput, false);
        position = vertex.position;
#ifdef INPUT_NORMAL
        normal = vertex.normal;
#endif
    }
#endif

    matrix transformInCameraSpace = mul(transform, cameras[cameraTransformIndex].view);
    matrix transformInCameraView = mul(transformInCameraSpace, cameras[cameraTransformIndex].projection);
    
	VSOut vsout;

#ifdef OUTPUT_VELOCITY
    {
        const uint sceneIndex = instanceSceneIndices[firstInstance + instanceID];
        float3 previousPosition = localPosition;
        
#ifdef INPUT_SKINNING
        const uint firstMatrix = skinOffsets[sceneIndex];
        
        const matrix previousSkin =
            previousSkinMatrices[firstMatrix + blendIndices.x].transform * blendWeights.x +
            previousSkinMatrices[firstMatrix + blendIndices.y].transform * blendWeights.y +
            previousSkinMatrices[firstMatrix + blendIndices.z].transform * blendWeights.z +
            previousSkinMatrices[firstMatrix + blendIndices.w].transform * blendWeights.w;
        
        previousPosition = mul(float4(localPosition, 1.0f), previousSkin).xyz;
#endif

#ifdef SURFACE_SHADER
        {
            SurfaceVertexInput previousInput = surfaceInput;
            previousInput.position = previousPosition;
            previousInput.data = instanceProperties[sceneIndex].previousData;
            previousInput.objectToWorld = previousTransforms[sceneIndex].transform;

            previousPosition = GetSurfaceVertex(previousInput, true).position;
        }
#endif

        const float4 worldPosition = mul(float4(position, 1.0f), transform);
        const float4 previousWorldPosition = mul(float4(previousPosition, 1.0f), previousTransforms[sceneIndex].transform);
        
#ifdef VIEW_MODEL_VELOCITY
        vsout.currentClip = mul(worldPosition, b_viewModelViewProjection);
        vsout.previousClip = mul(previousWorldPosition, b_previousViewModelViewProjection);
#else
        vsout.currentClip = mul(worldPosition, b_viewProjection);
        vsout.previousClip = mul(previousWorldPosition, b_previousViewProjection);
#endif
    }
#endif

#ifdef OUTPUT_CAMAERAPOS
	vsout.cameraPosition = (float3)mul(float4(position, 1.0f), transformInCameraSpace);
#endif

#ifndef SURFACE_NO_OUTPUTS
#ifdef INPUT_TEXCCORDS  
     vsout.textureCoords = textureCoords;
#endif

#ifdef INPUT_NORMAL  
     vsout.normal = mul(normal, (float3x3)transformInCameraSpace);
#endif

#ifdef INPUT_TANGENT  
     vsout.tangent = mul(tangent, (float3x3)transformInCameraSpace);
#endif

#ifdef INPUT_BITANGENT  
     vsout.bitangent = mul(bitangent, (float3x3)transformInCameraSpace);
#endif

#ifdef SURFACE_SHADER
    vsout.worldPosition = mul(float4(position, 1.0f), transform).xyz;
    vsout.objectPosition = position;
    vsout.color = surfaceInput.color;
#endif

#ifdef INPUT_NORMAL
    vsout.tint = instanceProperties[instanceSceneIndices[firstInstance + instanceID]].tint;
#ifdef SURFACE_SHADER
    vsout.data = surfaceInput.data;
#endif
#endif
#endif


    vsout.position = mul(float4(position, 1.0f), transformInCameraView);

	return vsout;
}