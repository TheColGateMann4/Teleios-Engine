// shows the colors of the vertices of the mesh
void ShadeSurface(SurfaceInput input, inout SurfaceOutput surface)
{
    surface.diffuse = input.color.rgb * input.tint.rgb;
    surface.roughness = 0.35f;
}
