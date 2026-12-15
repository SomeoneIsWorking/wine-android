// Compute shader for d3d11_draw.cpp; compiled to DXBC by gen_shaders.py.

RWByteAddressBuffer result : register(u0);
groupshared uint shared_value;

// cs_5_0 cs_main
[numthreads(64, 1, 1)]
void cs_main(uint index : SV_GroupIndex)
{
    if (index == 0)
        shared_value = 42;
    GroupMemoryBarrierWithGroupSync();
    result.Store(index * 4, shared_value + index);
}
