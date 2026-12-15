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

RWBuffer<uint> window : register(u1);
ByteAddressBuffer window_view : register(t3);
StructuredBuffer<uint2> structured : register(t4);

// cs_5_0 cs_bounds
[numthreads(1, 1, 1)]
void cs_bounds(uint index : SV_GroupIndex)
{
    uint inside = index + 4;
    uint outside = index + 8;
    result.Store(0, window_view.Load(inside * 4));
    result.Store(4, window_view.Load(outside * 4));
    result.Store(8, structured[index + 1].y);
    result.Store(12, structured[index + 4].y);
    window[outside] = 0xdeadu;
    uint previous;
    InterlockedAdd(window[outside], 1, previous);
    result.Store(16, previous);
    InterlockedAdd(window[inside], 1, previous);
    result.Store(20, previous);
}
