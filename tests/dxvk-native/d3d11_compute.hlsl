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

Texture2D<float4> block_texture : register(t5);

// cs_5_0 cs_block
[numthreads(4, 4, 1)]
void cs_block(uint3 id : SV_GroupThreadID)
{
    uint4 c = uint4(round(saturate(block_texture.Load(int3(id.xy, 0))) * 255.0));
    result.Store((id.y * 4 + id.x) * 4, c.x | (c.y << 8) | (c.z << 16) | (c.w << 24));
}

RWTexture2D<float4> store_image : register(u3);
RWBuffer<float4> store_buffer : register(u4);

// cs_5_0 cs_store
[numthreads(4, 4, 1)]
void cs_store(uint3 id : SV_GroupThreadID)
{
    store_image[id.xy] = float4(id.x * 0.25, id.y * 0.25, 0.5, 1.0);
    store_buffer[id.y * 4 + id.x] = float4(id.x * 0.25, 0.0, 1.0, 1.0);
}

// cs_5_0 cs_block_float
[numthreads(4, 4, 1)]
void cs_block_float(uint3 id : SV_GroupThreadID)
{
    result.Store3((id.y * 4 + id.x) * 12, asuint(block_texture.Load(int3(id.xy, 0)).rgb));
}
