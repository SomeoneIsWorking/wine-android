// Compute shaders for d3d11_bc7.cpp; compiled to DXBC by gen_shaders.py.

Texture2D<float4> image : register(t0);
RWByteAddressBuffer texels : register(u0);

// cs_5_0 cs_texels
[numthreads(8, 8, 1)]
void cs_texels(uint3 id : SV_DispatchThreadID)
{
    uint width, height;
    image.GetDimensions(width, height);
    if (id.x < width && id.y < height)
    {
        uint4 c = uint4(round(saturate(image.Load(int3(id.xy, 0))) * 255.0));
        texels.Store((id.y * width + id.x) * 4, c.x | (c.y << 8) | (c.z << 16) | (c.w << 24));
    }
}
