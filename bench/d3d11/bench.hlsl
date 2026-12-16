// Shaders for bench.cpp; compiled to DXBC by tests/dxvk-native/gen_shaders.py.

cbuffer Sprite : register(b0)
{
    float4 rect;  // x, y, width, height in clip space
    float4 tint;
};

Texture2D<float4> image : register(t0);
SamplerState linearSampler : register(s0);

struct SpriteOut
{
    float4 pos : SV_Position;
    float2 tex : TEXCOORD;
};

// vs_5_0 vs_sprite
SpriteOut vs_sprite(uint id : SV_VertexID)
{
    float2 corner = float2(id & 1, id >> 1);
    SpriteOut o;
    o.pos = float4(rect.xy + corner * rect.zw, 0.5, 1.0);
    o.tex = corner;
    return o;
}

// ps_5_0 ps_sprite
float4 ps_sprite(SpriteOut i) : SV_Target
{
    return image.Sample(linearSampler, i.tex) * tint;
}

// vs_5_0 vs_screen
SpriteOut vs_screen(uint id : SV_VertexID)
{
    float2 corner = float2((id << 1) & 2, id & 2);
    SpriteOut o;
    o.pos = float4(corner * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.5, 1.0);
    o.tex = corner;
    return o;
}

// ps_5_0 ps_screen
float4 ps_screen(SpriteOut i) : SV_Target
{
    float2 texel = float2(1.0 / 1280.0, 1.0 / 720.0);
    float4 sum = image.Sample(linearSampler, i.tex) * 4.0;
    sum += image.Sample(linearSampler, i.tex + float2(texel.x, 0.0));
    sum += image.Sample(linearSampler, i.tex - float2(texel.x, 0.0));
    sum += image.Sample(linearSampler, i.tex + float2(0.0, texel.y));
    sum += image.Sample(linearSampler, i.tex - float2(0.0, texel.y));
    return sum / 8.0;
}
