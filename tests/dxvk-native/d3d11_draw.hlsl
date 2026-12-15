// Shaders for d3d11_draw.cpp; compiled to DXBC by gen_shaders.py.

cbuffer Draw : register(b0)
{
    float4 color;
    float depth;
    float discardLeft;
};

// vs_5_0 vs_main
float4 vs_main(uint id : SV_VertexID) : SV_Position
{
    // Counter-clockwise on screen, so back-facing under D3D's defaults.
    float2 p = float2((id << 1) & 2, id & 2);
    return float4(p * 2.0 - 1.0, depth, 1.0);
}

// ps_5_0 ps_main
float4 ps_main(float4 pos : SV_Position) : SV_Target
{
    if (discardLeft > 0.0 && pos.x < 32.0)
        discard;
    return color;
}

struct ViewportOut
{
    float4 pos : SV_Position;
    uint viewport : SV_ViewportArrayIndex;
};

// vs_5_0 vs_viewport
ViewportOut vs_viewport(uint id : SV_VertexID)
{
    ViewportOut o;
    o.pos = vs_main(id);
    o.viewport = 0;
    return o;
}

// vs_5_0 vs_buffer
float4 vs_buffer(float2 pos : POSITION) : SV_Position
{
    return float4(pos, depth, 1.0);
}

struct DualOut
{
    float4 color : SV_Target0;
    float4 factor : SV_Target1;
};

// ps_5_0 ps_dual
DualOut ps_dual(float4 pos : SV_Position)
{
    DualOut o;
    o.color = float4(0.0, 1.0, 0.0, 1.0);
    o.factor = float4(0.0, 1.0, 1.0, 1.0);
    return o;
}

struct WideOut
{
    float4 pos : SV_Position;
    float4 tex : TEXCOORD0;
};

// vs_5_0 vs_wide
WideOut vs_wide(uint id : SV_VertexID)
{
    WideOut o;
    o.pos = vs_main(id);
    o.tex = float4(0.0, 1.0, 1.0, 1.0);
    return o;
}

// ps_5_0 ps_narrow
float4 ps_narrow(float4 pos : SV_Position, float2 tex : TEXCOORD0) : SV_Target
{
    return float4(tex, 0.0, 1.0);
}
