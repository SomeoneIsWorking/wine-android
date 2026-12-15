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

Texture2D<float4> null_texture : register(t0);
Texture2D<uint4> null_uint_texture : register(t1);
Buffer<uint> null_buffer : register(t2);
RWTexture2D<uint> null_image : register(u2);

// cs_5_0 cs_null
[numthreads(1, 1, 1)]
void cs_null(uint index : SV_GroupIndex)
{
    result.Store4(0, asuint(null_texture.Load(int3(0, 0, 0))));
    result.Store4(16, null_uint_texture.Load(int3(0, 0, 0)));
    result.Store(32, null_buffer.Load(0));
    result.Store(36, null_image[int2(0, 0)]);
}
