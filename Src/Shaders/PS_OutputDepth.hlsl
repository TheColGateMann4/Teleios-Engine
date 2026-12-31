// the depth of the scene at the output size, nearest sampled so that no depth between two surfaces appears
Texture2D<float> t_depth : register(t3);

float PSMain(float2 textureCoords : TEXCOORDS) : SV_Depth
{
    float2 size;
    t_depth.GetDimensions(size.x, size.y);

    return t_depth.Load(int3(textureCoords * size, 0));
}
