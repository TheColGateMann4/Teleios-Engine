// shadow maps of tiles with holes, tiles without are drawn without a pixel shader
#include "Terrain.hlsli"

void PSMain(VSOut input)
{
    if (IsHole(t_tiles[input.tile], input.cells))
        discard;
}
