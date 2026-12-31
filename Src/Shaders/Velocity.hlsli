// shared by the velocity shaders. Has to match velocityBuffer of Scene::InitializeCameraBuffer
cbuffer velocityConstants : register(b4)
{
    row_major matrix b_viewProjection; // of the active camera, without jitter
    row_major matrix b_previousViewProjection;
    row_major matrix b_viewModelViewProjection;
    row_major matrix b_previousViewModelViewProjection;
    row_major matrix b_reprojection; // from clip space of this frame into that of the last one
    row_major matrix b_skyReprojection; // the same for the sky
    float4 b_previousCameraPosition;
    float4 b_jitterAndSize; // xy: jitter in UV, zw: render size
};
