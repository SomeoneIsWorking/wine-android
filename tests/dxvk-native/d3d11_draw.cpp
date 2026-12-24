// Draws known scenes through DXVK native on the device's Vulkan driver and checks pixels read back:
// depth test and write, depth bias, stencil test and write, cull mode, discard, dual-source
// blending, vertices from a strided vertex buffer, an MSAA resolve, two viewports with a shader
// that selects one, a vertex output wider than the pixel shader reads, groupshared memory in
// compute, zeroes read from unbound resources, buffer accesses through views at an offset below the
// device's alignment and past a view's end (loads read zero, stores and atomics are dropped),
// stores to images and typed buffers whose shaders declare no format, a UAV clear and GenerateMips,
// BC1 to BC4 blocks and a block of every BC6H and BC7 mode read back as texels, and a frame shaped
// like Hades': an indexed draw into a screen-sized typeless BGRA target, sampled into a BGRA target,
// and Hades' sprite vertex shader, whose inputs and outputs share their names.
// Prints one PASS or FAIL line per check; exits nonzero on any failure.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <d3d11.h>

#include "d3d11_draw_shaders.h"

namespace {

constexpr UINT Size = 64;

constexpr unsigned Black = 0xff000000u;
constexpr unsigned Red = 0xff0000ffu;
constexpr unsigned Green = 0xff00ff00u;
constexpr unsigned Blue = 0xffff0000u;
constexpr unsigned White = 0xffffffffu;
constexpr unsigned Yellow = 0xff00ffffu;

struct DrawConstants {
    float color[4];
    float depth;
    float discardLeft;
    float pad[2];
};

class Harness {
public:
    bool init()
    {
        D3D_FEATURE_LEVEL level = {};
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                       D3D11_SDK_VERSION, &m_device, &level, &m_context);
        std::printf("D3D11CreateDevice hr=0x%08x level=0x%x\n", unsigned(hr), unsigned(level));
        if (FAILED(hr)) {
            return false;
        }

        m_target = createTarget(1);
        m_device->CreateRenderTargetView(m_target, nullptr, &m_rtv);

        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = Size;
        desc.Height = Size;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        m_device->CreateTexture2D(&desc, nullptr, &m_depth);
        m_device->CreateDepthStencilView(m_depth, nullptr, &m_dsv);

        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        m_device->CreateTexture2D(&desc, nullptr, &m_staging);

        D3D11_BUFFER_DESC cb = {};
        cb.ByteWidth = sizeof(DrawConstants);
        cb.Usage = D3D11_USAGE_DYNAMIC;
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        m_device->CreateBuffer(&cb, nullptr, &m_constants);

        m_device->CreateVertexShader(vs_main, sizeof(vs_main), nullptr, &m_vs);
        m_device->CreateVertexShader(vs_viewport, sizeof(vs_viewport), nullptr, &m_vsViewport);
        m_device->CreateVertexShader(vs_buffer, sizeof(vs_buffer), nullptr, &m_vsBuffer);

        const D3D11_INPUT_ELEMENT_DESC element = {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0,
                                                  D3D11_INPUT_PER_VERTEX_DATA, 0};
        m_device->CreateInputLayout(&element, 1, vs_buffer, sizeof(vs_buffer), &m_layout);
        m_device->CreatePixelShader(ps_main, sizeof(ps_main), nullptr, &m_ps);
        m_device->CreatePixelShader(ps_dual, sizeof(ps_dual), nullptr, &m_psDual);
        m_device->CreateVertexShader(vs_wide, sizeof(vs_wide), nullptr, &m_vsWide);
        m_device->CreatePixelShader(ps_narrow, sizeof(ps_narrow), nullptr, &m_psNarrow);
        m_device->CreatePixelShader(ps_sample, sizeof(ps_sample), nullptr, &m_psSample);
        m_device->CreateVertexShader(vs_color_tex, sizeof(vs_color_tex), nullptr, &m_vsColorTex);
        m_device->CreatePixelShader(ps_late_tex, sizeof(ps_late_tex), nullptr, &m_psLateTex);
        m_device->CreatePixelShader(ps_late_sample, sizeof(ps_late_sample), nullptr, &m_psLateSample);
        m_device->CreateComputeShader(cs_main, sizeof(cs_main), nullptr, &m_cs);
        D3D11_SAMPLER_DESC sampler = {};
        sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.MaxLOD = D3D11_FLOAT32_MAX;
        m_device->CreateSamplerState(&sampler, &m_sampler);
        m_device->CreateComputeShader(cs_null, sizeof(cs_null), nullptr, &m_csNull);
        m_device->CreateComputeShader(cs_bounds, sizeof(cs_bounds), nullptr, &m_csBounds);
        m_device->CreateComputeShader(cs_block, sizeof(cs_block), nullptr, &m_csBlock);
        m_device->CreateComputeShader(cs_store, sizeof(cs_store), nullptr, &m_csStore);
        m_device->CreateComputeShader(cs_block_float, sizeof(cs_block_float), nullptr,
                                      &m_csBlockFloat);

        D3D11_VIEWPORT viewport = {0.0f, 0.0f, float(Size), float(Size), 0.0f, 1.0f};
        m_context->RSSetViewports(1, &viewport);
        m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_context->VSSetShader(m_vs, nullptr, 0);
        m_context->PSSetShader(m_ps, nullptr, 0);
        m_context->VSSetConstantBuffers(0, 1, &m_constants);
        m_context->PSSetConstantBuffers(0, 1, &m_constants);
        return m_vs && m_vsBuffer && m_layout && m_ps && m_psDual && m_vsWide && m_psNarrow &&
               m_psSample && m_vsColorTex && m_psLateTex && m_psLateSample &&
               m_cs && m_csNull &&
               m_csBounds && m_csBlock && m_csStore && m_csBlockFloat;
    }

    void depthTest()
    {
        bind(m_rtv, m_dsv);
        clear(m_rtv, 0.0f, 0.0f, 0.0f);
        m_context->ClearDepthStencilView(m_dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
        setRasterizer(D3D11_CULL_NONE);
        setDepth(true, D3D11_COMPARISON_LESS, true);
        draw(1.0f, 0.0f, 0.0f, 0.5f, false);
        draw(0.0f, 1.0f, 0.0f, 0.7f, false);
        check("depth less keeps the nearer draw", pixel(m_target, 48, 32), Red);

        setDepth(true, D3D11_COMPARISON_GREATER, false);
        draw(0.0f, 0.0f, 1.0f, 0.3f, false);
        check("depth greater rejects a nearer draw", pixel(m_target, 48, 32), Red);
    }

    void depthBiasTest()
    {
        bind(m_rtv, m_dsv);
        clear(m_rtv, 0.0f, 0.0f, 0.0f);
        m_context->ClearDepthStencilView(m_dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
        setRasterizer(D3D11_CULL_NONE);
        setDepth(true, D3D11_COMPARISON_LESS, true);
        draw(1.0f, 0.0f, 0.0f, 0.5f, false);
        setRasterizer(D3D11_CULL_NONE, -1000);
        draw(0.0f, 1.0f, 0.0f, 0.5f, false);
        check("negative depth bias pulls an equal draw in front", pixel(m_target, 48, 32), Green);

        setRasterizer(D3D11_CULL_NONE);
        draw(0.0f, 0.0f, 1.0f, 0.5f, false);
        check("without depth bias an equal draw stays behind", pixel(m_target, 48, 32), Green);
    }

    void stencilTest()
    {
        bind(m_rtv, m_dsv);
        clear(m_rtv, 0.0f, 0.0f, 0.0f);
        m_context->ClearDepthStencilView(m_dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
        setRasterizer(D3D11_CULL_NONE);
        setStencil(D3D11_COMPARISON_ALWAYS, D3D11_STENCIL_OP_REPLACE, 1);
        draw(1.0f, 0.0f, 0.0f, 0.5f, false);
        setStencil(D3D11_COMPARISON_EQUAL, D3D11_STENCIL_OP_KEEP, 0);
        draw(0.0f, 1.0f, 0.0f, 0.5f, false);
        check("stencil equal to 0 rejects where 1 was written", pixel(m_target, 48, 32), Red);

        setStencil(D3D11_COMPARISON_EQUAL, D3D11_STENCIL_OP_KEEP, 1);
        draw(0.0f, 0.0f, 1.0f, 0.5f, false);
        check("stencil equal to 1 passes where 1 was written", pixel(m_target, 48, 32), Blue);
        setDepth(false, D3D11_COMPARISON_ALWAYS, false);
    }

    void cullTest()
    {
        bind(m_rtv, m_dsv);
        setDepth(true, D3D11_COMPARISON_LESS, true);
        setRasterizer(D3D11_CULL_BACK);
        draw(1.0f, 1.0f, 1.0f, 0.1f, false);
        check("cull back drops a back-facing draw", pixel(m_target, 48, 32), Red);

        setRasterizer(D3D11_CULL_FRONT);
        draw(1.0f, 1.0f, 1.0f, 0.1f, false);
        check("cull front keeps a back-facing draw", pixel(m_target, 48, 32), White);
    }

    void discardTest()
    {
        bind(m_rtv, nullptr);
        clear(m_rtv, 0.0f, 0.0f, 0.0f);
        setRasterizer(D3D11_CULL_NONE);
        setDepth(false, D3D11_COMPARISON_ALWAYS, false);
        draw(1.0f, 1.0f, 0.0f, 0.5f, true);
        check("discard leaves the left half", pixel(m_target, 8, 32), Black);
        check("discard draws the right half", pixel(m_target, 48, 32), Yellow);
    }

    // Output 0 is green and output 1 is (0, 1, 1, 1) over a red target.
    void dualSourceBlendTest()
    {
        bind(m_rtv, nullptr);
        setRasterizer(D3D11_CULL_NONE);
        setDepth(false, D3D11_COMPARISON_ALWAYS, false);
        m_context->PSSetShader(m_psDual, nullptr, 0);

        clear(m_rtv, 1.0f, 0.0f, 0.0f);
        setBlend(D3D11_BLEND_ONE, D3D11_BLEND_SRC1_ALPHA, D3D11_BLEND_ZERO, D3D11_BLEND_SRC1_ALPHA);
        draw(0.0f, 0.0f, 0.0f, 0.5f, false);
        check("dual-source alpha factor scales the target", pixel(m_target, 32, 32), Yellow);

        clear(m_rtv, 1.0f, 0.0f, 0.0f);
        setBlend(D3D11_BLEND_ZERO, D3D11_BLEND_SRC1_COLOR, D3D11_BLEND_ZERO, D3D11_BLEND_ONE);
        draw(0.0f, 0.0f, 0.0f, 0.5f, false);
        check("dual-source color factor multiplies the target", pixel(m_target, 32, 32), Black);

        m_context->OMSetBlendState(nullptr, nullptr, 0xffffffffu);
        m_context->PSSetShader(m_ps, nullptr, 0);
    }

    void vertexBufferTest()
    {
        // Each vertex is a position followed by padding the layout skips.
        const float vertices[] = {-1.0f, -1.0f, 9.0f, 9.0f, -1.0f, 3.0f, 9.0f, 9.0f,
                                  3.0f,  -1.0f, 9.0f, 9.0f};
        D3D11_BUFFER_DESC desc = {};
        desc.ByteWidth = sizeof(vertices);
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        const D3D11_SUBRESOURCE_DATA data = {vertices, 0, 0};
        ID3D11Buffer *buffer = nullptr;
        m_device->CreateBuffer(&desc, &data, &buffer);

        bind(m_rtv, nullptr);
        clear(m_rtv, 0.0f, 0.0f, 0.0f);
        setRasterizer(D3D11_CULL_NONE);
        setDepth(false, D3D11_COMPARISON_ALWAYS, false);
        const UINT stride = 4 * sizeof(float);
        const UINT offset = 0;
        m_context->IASetVertexBuffers(0, 1, &buffer, &stride, &offset);
        m_context->IASetInputLayout(m_layout);
        m_context->VSSetShader(m_vsBuffer, nullptr, 0);
        draw(0.0f, 1.0f, 0.0f, 0.5f, false);
        check("strided vertex buffer draws the triangle", pixel(m_target, 56, 56), Green);

        m_context->VSSetShader(m_vs, nullptr, 0);
        m_context->IASetInputLayout(nullptr);
        buffer->Release();
    }

    // Hades draws its scene into a screen-sized B8G8R8A8_TYPELESS target through UNORM views and
    // samples it into the back buffer with an indexed draw.
    void typelessFrameTest()
    {
        ID3D11Texture2D *scene = createTexture(2800, 1840, DXGI_FORMAT_B8G8R8A8_TYPELESS,
                                               D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
        ID3D11Texture2D *back = createTexture(Size, Size, DXGI_FORMAT_B8G8R8A8_UNORM,
                                              D3D11_BIND_RENDER_TARGET);
        D3D11_RENDER_TARGET_VIEW_DESC rtvDesc = {};
        rtvDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        rtvDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        ID3D11RenderTargetView *sceneRtv = nullptr;
        m_device->CreateRenderTargetView(scene, &rtvDesc, &sceneRtv);
        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
        srvDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;
        ID3D11ShaderResourceView *sceneSrv = nullptr;
        m_device->CreateShaderResourceView(scene, &srvDesc, &sceneSrv);
        ID3D11RenderTargetView *backRtv = nullptr;
        m_device->CreateRenderTargetView(back, nullptr, &backRtv);

        const float vertices[] = {-1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f, 1.0f, -1.0f};
        ID3D11Buffer *vertexBuffer = createInitializedBuffer(vertices, sizeof(vertices), D3D11_BIND_VERTEX_BUFFER);
        const uint16_t indices[] = {0, 1, 2, 0, 2, 3};
        ID3D11Buffer *indexBuffer = createInitializedBuffer(indices, sizeof(indices), D3D11_BIND_INDEX_BUFFER);

        const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        m_context->ClearRenderTargetView(sceneRtv, black);
        m_context->OMSetRenderTargets(1, &sceneRtv, nullptr);
        const D3D11_VIEWPORT sceneViewport = {0.0f, 0.0f, 2800.0f, 1840.0f, 0.0f, 1.0f};
        m_context->RSSetViewports(1, &sceneViewport);
        setRasterizer(D3D11_CULL_NONE);
        setDepth(false, D3D11_COMPARISON_ALWAYS, false);
        const UINT stride = 2 * sizeof(float);
        const UINT offset = 0;
        m_context->IASetVertexBuffers(0, 1, &vertexBuffer, &stride, &offset);
        m_context->IASetIndexBuffer(indexBuffer, DXGI_FORMAT_R16_UINT, 0);
        m_context->IASetInputLayout(m_layout);
        m_context->VSSetShader(m_vsBuffer, nullptr, 0);
        setConstants(0.0f, 1.0f, 0.0f, 0.5f, false);
        m_context->DrawIndexed(6, 0, 0);
        check("indexed draw into a typeless BGRA target", texel(scene, DXGI_FORMAT_B8G8R8A8_UNORM, 1400, 920),
              Green);

        m_context->OMSetRenderTargets(1, &backRtv, nullptr);
        const D3D11_VIEWPORT backViewport = {0.0f, 0.0f, float(Size), float(Size), 0.0f, 1.0f};
        m_context->RSSetViewports(1, &backViewport);
        m_context->PSSetShader(m_psSample, nullptr, 0);
        m_context->PSSetShaderResources(0, 1, &sceneSrv);
        m_context->PSSetSamplers(0, 1, &m_sampler);
        m_context->DrawIndexed(6, 0, 0);
        check("the typeless target sampled into a BGRA target", texel(back, DXGI_FORMAT_B8G8R8A8_UNORM, 32, 32),
              Green);

        ID3D11ShaderResourceView *noView = nullptr;
        m_context->PSSetShaderResources(0, 1, &noView);
        m_context->PSSetShader(m_ps, nullptr, 0);
        m_context->VSSetShader(m_vs, nullptr, 0);
        m_context->IASetInputLayout(nullptr);
        m_context->IASetIndexBuffer(nullptr, DXGI_FORMAT_R16_UINT, 0);
        indexBuffer->Release();
        vertexBuffer->Release();
        backRtv->Release();
        sceneSrv->Release();
        sceneRtv->Release();
        back->Release();
        scene->Release();
    }

    // Each distinct sampler takes a slot in DXVK's sampler heap; games use many, with filtering.
    void samplerTest()
    {
        ID3D11Texture2D *source = createTexture(Size, Size, DXGI_FORMAT_R8G8B8A8_UNORM,
                                                D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
        ID3D11RenderTargetView *sourceRtv = nullptr;
        m_device->CreateRenderTargetView(source, nullptr, &sourceRtv);
        ID3D11ShaderResourceView *sourceSrv = nullptr;
        m_device->CreateShaderResourceView(source, nullptr, &sourceSrv);
        clear(sourceRtv, 0.0f, 1.0f, 0.0f);

        std::vector<ID3D11SamplerState *> samplers;
        for (UINT i = 0; i < 300; i++) {
            // The fourth kind is Hades' copy sampler: linear, mirrored, no anisotropy.
            D3D11_SAMPLER_DESC desc = {};
            desc.Filter = i % 4 == 0   ? D3D11_FILTER_MIN_MAG_MIP_POINT
                          : i % 4 == 2 ? D3D11_FILTER_ANISOTROPIC
                                       : D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            desc.MaxAnisotropy = i % 4 == 3 ? 0 : 16;
            desc.ComparisonFunc = i % 4 == 3 ? D3D11_COMPARISON_NEVER : D3D11_COMPARISON_FUNC(0);
            const auto address = i % 4 == 3 ? D3D11_TEXTURE_ADDRESS_MIRROR : D3D11_TEXTURE_ADDRESS_WRAP;
            desc.AddressU = address;
            desc.AddressV = address;
            desc.AddressW = address;
            desc.MipLODBias = float(i) / 1000.0f;
            desc.MaxLOD = D3D11_FLOAT32_MAX;
            ID3D11SamplerState *sampler = nullptr;
            m_device->CreateSamplerState(&desc, &sampler);
            samplers.push_back(sampler);
        }

        bind(m_rtv, nullptr);
        setRasterizer(D3D11_CULL_NONE);
        setDepth(false, D3D11_COMPARISON_ALWAYS, false);
        m_context->PSSetShader(m_psSample, nullptr, 0);
        m_context->PSSetShaderResources(0, 1, &sourceSrv);
        for (UINT i : {0u, 1u, 2u, 3u, 299u}) {
            clear(m_rtv, 0.0f, 0.0f, 0.0f);
            m_context->PSSetSamplers(0, 1, &samplers[i]);
            draw(0.0f, 0.0f, 0.0f, 0.5f, false);
            char what[64];
            std::snprintf(what, sizeof(what), "sampler %u of 300 samples the texture", i);
            check(what, pixel(m_target, 48, 48), Green);
        }

        ID3D11ShaderResourceView *noView = nullptr;
        m_context->PSSetShaderResources(0, 1, &noView);
        m_context->PSSetShader(m_ps, nullptr, 0);
        for (auto *sampler : samplers) {
            sampler->Release();
        }
        sourceSrv->Release();
        sourceRtv->Release();
        source->Release();
    }

    // The vertex shader writes COLOR before TEXCOORD; the pixel shader reads only TEXCOORD, as in
    // Hades' copy passes.
    void lateInputTest()
    {
        ID3D11Texture2D *source = createTexture(Size, Size, DXGI_FORMAT_R8G8B8A8_UNORM,
                                                D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
        ID3D11RenderTargetView *sourceRtv = nullptr;
        m_device->CreateRenderTargetView(source, nullptr, &sourceRtv);
        ID3D11ShaderResourceView *sourceSrv = nullptr;
        m_device->CreateShaderResourceView(source, nullptr, &sourceSrv);
        clear(sourceRtv, 0.0f, 1.0f, 0.0f);

        bind(m_rtv, nullptr);
        setRasterizer(D3D11_CULL_NONE);
        setDepth(false, D3D11_COMPARISON_ALWAYS, false);
        m_context->VSSetShader(m_vsColorTex, nullptr, 0);
        clear(m_rtv, 0.0f, 0.0f, 0.0f);
        m_context->PSSetShader(m_psLateTex, nullptr, 0);
        draw(0.0f, 0.0f, 0.0f, 0.5f, false);
        check("pixel shader reads the second of two vertex outputs", pixel(m_target, 48, 48), Green);

        clear(m_rtv, 0.0f, 0.0f, 0.0f);
        m_context->PSSetShader(m_psLateSample, nullptr, 0);
        m_context->PSSetShaderResources(0, 1, &sourceSrv);
        m_context->PSSetSamplers(0, 1, &m_sampler);
        draw(0.0f, 0.0f, 0.0f, 0.5f, false);
        check("pixel shader samples at the second of two vertex outputs", pixel(m_target, 48, 48), Green);

        ID3D11ShaderResourceView *noView = nullptr;
        m_context->PSSetShaderResources(0, 1, &noView);
        m_context->PSSetShader(m_ps, nullptr, 0);
        m_context->VSSetShader(m_vs, nullptr, 0);
        sourceSrv->Release();
        sourceRtv->Release();
        source->Release();
    }

    // Hades' sprite layout and vertex shader, whose COLOR and TEXCOORD inputs pass to outputs of
    // the same names.
    void spriteTest()
    {
        struct Vertex {
            float pos[4];
            unsigned color;
            float tex[2];
            float originParallax[3];
        };
        const float S = float(Size);
        const Vertex vertices[] = {{{0, 0, 0.5f, 0}, 0xff00ff00u, {0, 1}, {0, 0, -1}},
                                   {{S, 0, 0.5f, 0}, 0xff00ff00u, {0, 1}, {0, 0, -1}},
                                   {{0, S, 0.5f, 0}, 0xff00ff00u, {0, 1}, {0, 0, -1}},
                                   {{S, S, 0.5f, 0}, 0xff00ff00u, {0, 1}, {0, 0, -1}}};
        const uint16_t indices[] = {0, 1, 2, 1, 3, 2};
        const float projScaleShift[2][4] = {{}, {2.0f / S, -2.0f / S, -S / 2, -S / 2}};
        ID3D11Buffer *vertexBuffer = createInitializedBuffer(vertices, sizeof(vertices), D3D11_BIND_VERTEX_BUFFER);
        ID3D11Buffer *indexBuffer = createInitializedBuffer(indices, sizeof(indices), D3D11_BIND_INDEX_BUFFER);
        ID3D11Buffer *constants = createInitializedBuffer(projScaleShift, sizeof(projScaleShift),
                                                          D3D11_BIND_CONSTANT_BUFFER);
        const D3D11_INPUT_ELEMENT_DESC elements[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 4, DXGI_FORMAT_R32G32B32_FLOAT, 0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0},
        };
        ID3D11InputLayout *layout = nullptr;
        m_device->CreateInputLayout(elements, 4, vs_sprite, sizeof(vs_sprite), &layout);
        ID3D11VertexShader *vs = nullptr;
        m_device->CreateVertexShader(vs_sprite, sizeof(vs_sprite), nullptr, &vs);
        ID3D11PixelShader *ps = nullptr;
        m_device->CreatePixelShader(ps_color, sizeof(ps_color), nullptr, &ps);

        bind(m_rtv, nullptr);
        setRasterizer(D3D11_CULL_NONE);
        setDepth(false, D3D11_COMPARISON_ALWAYS, false);
        const UINT stride = sizeof(Vertex);
        const UINT offset = 0;
        m_context->IASetVertexBuffers(0, 1, &vertexBuffer, &stride, &offset);
        m_context->IASetIndexBuffer(indexBuffer, DXGI_FORMAT_R16_UINT, 0);
        m_context->IASetInputLayout(layout);
        m_context->VSSetShader(vs, nullptr, 0);
        m_context->VSSetConstantBuffers(9, 1, &constants);
        m_context->PSSetShader(ps, nullptr, 0);
        clear(m_rtv, 1.0f, 0.0f, 0.0f);
        m_context->DrawIndexed(6, 0, 0);
        check("vertex colour passes to the output of the same name", pixel(m_target, 48, 48), Green);

        m_context->PSSetShader(m_psLateTex, nullptr, 0);
        clear(m_rtv, 1.0f, 0.0f, 0.0f);
        m_context->DrawIndexed(6, 0, 0);
        check("texture coordinate passes to the output of the same name", pixel(m_target, 48, 48), Green);

        ID3D11Buffer *noBuffer = nullptr;
        m_context->VSSetConstantBuffers(9, 1, &noBuffer);
        m_context->IASetInputLayout(nullptr);
        m_context->IASetIndexBuffer(nullptr, DXGI_FORMAT_R16_UINT, 0);
        m_context->VSSetShader(m_vs, nullptr, 0);
        m_context->PSSetShader(m_ps, nullptr, 0);
        ps->Release();
        vs->Release();
        layout->Release();
        constants->Release();
        indexBuffer->Release();
        vertexBuffer->Release();
    }

    void resolveTest()
    {
        ID3D11Texture2D *msaa = createTarget(4);
        ID3D11RenderTargetView *rtv = nullptr;
        m_device->CreateRenderTargetView(msaa, nullptr, &rtv);
        bind(rtv, nullptr);
        clear(rtv, 0.0f, 0.0f, 1.0f);
        check("4x clear resolves", resolvedPixel(msaa), Blue);
        setRasterizer(D3D11_CULL_NONE);
        setDepth(false, D3D11_COMPARISON_ALWAYS, false);
        draw(0.0f, 1.0f, 0.0f, 0.5f, false);
        check("4x draw resolves", resolvedPixel(msaa), Green);
        rtv->Release();
        msaa->Release();
    }

    // D3D11 refuses a vertex shader that selects a viewport where the device
    // cannot (VPAndRTArrayIndexFromAnyShaderFeedingRasterizer).
    void viewportTest()
    {
        if (!m_vsViewport) {
            std::printf("SKIP viewport index from the vertex shader: not supported\n");
            return;
        }
        bind(m_rtv, nullptr);
        clear(m_rtv, 0.0f, 0.0f, 0.0f);
        setRasterizer(D3D11_CULL_NONE);
        setDepth(false, D3D11_COMPARISON_ALWAYS, false);
        const float half = float(Size) / 2.0f;
        const D3D11_VIEWPORT viewports[2] = {{0.0f, 0.0f, half, float(Size), 0.0f, 1.0f},
                                             {half, 0.0f, half, float(Size), 0.0f, 1.0f}};
        m_context->RSSetViewports(2, viewports);
        draw(0.0f, 1.0f, 0.0f, 0.5f, false);
        check("first of two viewports takes the draw", pixel(m_target, 8, 32), Green);
        check("second of two viewports stays clear", pixel(m_target, 48, 32), Black);

        clear(m_rtv, 0.0f, 0.0f, 0.0f);
        m_context->VSSetShader(m_vsViewport, nullptr, 0);
        draw(1.0f, 0.0f, 0.0f, 0.5f, false);
        check("viewport index 0 draws the first viewport", pixel(m_target, 8, 32), Red);
        check("viewport index 0 leaves the second", pixel(m_target, 48, 32), Black);

        m_context->VSSetShader(m_vs, nullptr, 0);
        const D3D11_VIEWPORT full = {0.0f, 0.0f, float(Size), float(Size), 0.0f, 1.0f};
        m_context->RSSetViewports(1, &full);
    }

    void interfaceTest()
    {
        bind(m_rtv, nullptr);
        clear(m_rtv, 0.0f, 0.0f, 0.0f);
        setRasterizer(D3D11_CULL_NONE);
        setDepth(false, D3D11_COMPARISON_ALWAYS, false);
        m_context->VSSetShader(m_vsWide, nullptr, 0);
        m_context->PSSetShader(m_psNarrow, nullptr, 0);
        draw(0.0f, 0.0f, 0.0f, 0.5f, false);
        check("pixel shader reads two of four vertex output components", pixel(m_target, 32, 32), Green);
        m_context->VSSetShader(m_vs, nullptr, 0);
        m_context->PSSetShader(m_ps, nullptr, 0);
    }

    void computeTest()
    {
        ID3D11Buffer *buffer = createBuffer(64, 4, D3D11_BIND_UNORDERED_ACCESS,
                                            D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0);
        ID3D11UnorderedAccessView *view = createRawUav(buffer, 0, 64);

        m_context->CSSetShader(m_cs, nullptr, 0);
        m_context->CSSetUnorderedAccessViews(0, 1, &view, nullptr);
        m_context->Dispatch(1, 1, 1);

        const std::vector<unsigned> values = readBack(buffer, 64);
        check("groupshared value reaches thread 0", values[0], 42u);
        check("groupshared value reaches thread 63", values[63], 42u + 63u);

        view->Release();
        buffer->Release();
    }

    void nullResourceTest()
    {
        ID3D11Buffer *buffer = createBuffer(16, 4, D3D11_BIND_UNORDERED_ACCESS,
                                            D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0xffffffffu);
        ID3D11UnorderedAccessView *view = createRawUav(buffer, 0, 16);

        ID3D11ShaderResourceView *noViews[3] = {};
        ID3D11UnorderedAccessView *noUav = nullptr;
        m_context->CSSetShader(m_csNull, nullptr, 0);
        m_context->CSSetShaderResources(0, 3, noViews);
        m_context->CSSetUnorderedAccessViews(0, 1, &view, nullptr);
        m_context->CSSetUnorderedAccessViews(2, 1, &noUav, nullptr);
        m_context->Dispatch(1, 1, 1);

        const std::vector<unsigned> values = readBack(buffer, 16);
        unsigned texture = values[0] | values[1] | values[2] | values[3];
        unsigned uintTexture = values[4] | values[5] | values[6] | values[7];
        check("unbound float texture reads zero", texture, 0u);
        check("unbound uint texture reads zero", uintTexture, 0u);
        check("unbound typed buffer reads zero", values[8], 0u);
        check("unbound storage image reads zero", values[9], 0u);

        view->Release();
        buffer->Release();
    }

    // Views cover a window inside a larger buffer, so an access past the view's end has real
    // data behind it that must not be read or written.
    void boundsTest()
    {
        ID3D11Buffer *result = createBuffer(16, 4, D3D11_BIND_UNORDERED_ACCESS,
                                            D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0xffffffffu);
        ID3D11Buffer *raw = createBuffer(64, 4, D3D11_BIND_SHADER_RESOURCE,
                                         D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0x100u);
        ID3D11Buffer *structured = createBuffer(16, 8, D3D11_BIND_SHADER_RESOURCE,
                                                D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 0x200u);
        ID3D11Buffer *window = createBuffer(64, 4, D3D11_BIND_UNORDERED_ACCESS, 0, 0x300u);

        D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
        srv.Format = DXGI_FORMAT_R32_TYPELESS;
        srv.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
        srv.BufferEx.FirstElement = 32;
        srv.BufferEx.NumElements = 8;
        srv.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
        ID3D11ShaderResourceView *views[2] = {};
        m_device->CreateShaderResourceView(raw, &srv, &views[0]);

        srv.Format = DXGI_FORMAT_UNKNOWN;
        srv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        srv.Buffer.FirstElement = 0;
        srv.Buffer.NumElements = 4;
        m_device->CreateShaderResourceView(structured, &srv, &views[1]);

        D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
        uav.Format = DXGI_FORMAT_R32_UINT;
        uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        uav.Buffer.FirstElement = 32;
        uav.Buffer.NumElements = 8;
        ID3D11UnorderedAccessView *uavs[2] = {createRawUav(result, 0, 16), nullptr};
        m_device->CreateUnorderedAccessView(window, &uav, &uavs[1]);

        m_context->CSSetShader(m_csBounds, nullptr, 0);
        m_context->CSSetShaderResources(3, 2, views);
        m_context->CSSetUnorderedAccessViews(0, 2, uavs, nullptr);
        m_context->Dispatch(1, 1, 1);

        const std::vector<unsigned> values = readBack(result, 16);
        const std::vector<unsigned> written = readBack(window, 64);
        check("raw load inside the view reads the buffer", values[0], 0x100u + 36u);
        check("raw load past the view reads zero", values[1], 0u);
        check("structured load inside the view reads the buffer", values[2], 0x200u + 3u);
        check("structured load past the view reads zero", values[3], 0u);
        check("atomic past the view returns zero", values[4], 0u);
        check("atomic inside the view returns the old value", values[5], 0x300u + 36u);
        check("store and atomic past the view leave the buffer", written[40], 0x300u + 40u);
        check("atomic inside the view adds", written[36], 0x300u + 36u + 1u);

        ID3D11UnorderedAccessView *noUavs[2] = {};
        ID3D11ShaderResourceView *noViews[2] = {};
        m_context->CSSetUnorderedAccessViews(0, 2, noUavs, nullptr);
        m_context->CSSetShaderResources(3, 2, noViews);
        for (auto *view : uavs) {
            view->Release();
        }
        for (auto *view : views) {
            view->Release();
        }
        window->Release();
        structured->Release();
        raw->Release();
        result->Release();
    }

    // One 4x4 block per format with endpoint and interpolated codes; decoders may round
    // interpolated values either way, so each byte may be one off.
    void blockCompressionTest()
    {
        // Red and blue endpoints, codes 0, 1, 2, 3 in the first row
        const unsigned bc1[2] = {0x001ff800u, 0xe4u};
        checkBlock("BC1 four-color block", DXGI_FORMAT_BC1_UNORM, bc1, 2,
                   {0xff0000ffu, 0xffff0000u, 0xff5500aau, 0xffaa0055u});

        // Endpoints in the other order select three colors and transparent black
        const unsigned bc1Transparent[2] = {0xf800001fu, 0xe4u};
        checkBlock("BC1 transparent block", DXGI_FORMAT_BC1_UNORM, bc1Transparent, 2,
                   {0xffff0000u, 0xff0000ffu, 0xff800080u, 0x00000000u});

        // Alpha 255 and 0 with codes 0, 1, 2 over a white color block
        const unsigned bc3[4] = {0x000000ffu | (0u << 8) | ((0u | (1u << 3) | (2u << 6)) << 16), 0u,
                                 0xffffffffu, 0u};
        checkBlock("BC3 alpha block", DXGI_FORMAT_BC3_UNORM, bc3, 4,
                   {0xffffffffu, 0x00ffffffu, 0xdbffffffu, 0xffffffffu});

        // Red 200 and 100 with codes 0, 1, 2
        const unsigned bc4[2] = {200u | (100u << 8) | ((0u | (1u << 3) | (2u << 6)) << 16), 0u};
        checkBlock("BC4 block", DXGI_FORMAT_BC4_UNORM, bc4, 2,
                   {0xff0000c8u, 0xff000064u, 0xff0000bau, 0xff0000c8u});

        // One block per BC7 mode with random contents, then one without a mode bit; all 16
        // texels as bcdec decodes them. Hide textureCompressionASTC_LDR where BC7 is not
        // sampled, since DXVK encodes it to ASTC otherwise (d3d11_bc7.cpp)
        const struct {
            unsigned block[4];
            unsigned texels[16];
        } bc7[] = {
        {{0x05391c39u, 0x043c7ad3u, 0x8b0c4216u, 0xa289127du}, {0xff14872fu, 0xff006384u, 0xff4c94a0u, 0xff034c85u, 0xff2599d0u, 0xff9cc6bdu, 0xff4c94a0u, 0xff034c85u, 0xff14872fu, 0xff19738du, 0xff338397u, 0xff076676u, 0xff1e9291u, 0xff338397u, 0xff69a5aau, 0xff076676u}},
        {{0xe8f7b1c6u, 0x1cca49b7u, 0x7ef29baau, 0x8c609701u}, {0xff70ddc5u, 0xffa19978u, 0xffe09b56u, 0xffa19978u, 0xffa19978u, 0xffd5a36fu, 0xffeb933eu, 0xffeb933eu, 0xffa19978u, 0xff7ecaafu, 0xffd5a36fu, 0xff70ddc5u, 0xff9aa383u, 0xff70ddc5u, 0xff85c0a5u, 0xff8cb698u}},
        {{0x989a0424u, 0xc89034dbu, 0x0a33e47eu, 0xbe69c1c5u}, {0xff184a10u, 0xff184a10u, 0xffce1842u, 0xff543a20u, 0xff184a10u, 0xff184a10u, 0xffce1842u, 0xff543a20u, 0xff39429cu, 0xff2e32aau, 0xffa5f7b5u, 0xff29cee7u, 0xff1810c6u, 0xff1810c6u, 0xff52dbd7u, 0xff52dbd7u}},
        {{0xf73f4888u, 0x12dbe03fu, 0xb3197092u, 0x75d5d6c9u}, {0xff4800a4u, 0xff553f83u, 0xff648060u, 0xff553f83u, 0xff71bf3fu, 0xff648060u, 0xff648060u, 0xff71bf3fu, 0xff648060u, 0xff648060u, 0xff648060u, 0xffcc84feu, 0xff648060u, 0xff648060u, 0xffcc84feu, 0xff335befu}},
        {{0x657ff130u, 0xf5a32fe3u, 0x67f7d3e6u, 0xf3e85a0du}, {0x8cb5ffe9u, 0x8cb5ffd2u, 0xb2a8c6cbu, 0xff8c52e9u, 0xd9998bd2u, 0xd9998bf0u, 0xff8c52e9u, 0xb2a8c6ffu, 0xff8c52f0u, 0x8cb5ffe9u, 0xff8c52f8u, 0xff8c52e1u, 0xb2a8c6d2u, 0xd9998bcbu, 0xd9998be1u, 0xff8c52cbu}},
        {{0xfe61b420u, 0xa9e847c7u, 0x6c42e27au, 0x7ffb0f91u}, {0x7af9f368u, 0x7a107e87u, 0x8a107e87u, 0x9af9f368u, 0xaaadcd72u, 0xaaf9f368u, 0x7a107e87u, 0x7aadcd72u, 0xaaadcd72u, 0x9af9f368u, 0xaa5ca47du, 0xaaf9f368u, 0xaa5ca47du, 0xaaadcd72u, 0xaa107e87u, 0x8a5ca47du}},
        {{0x498b83c0u, 0x6c5d8bebu, 0xace1b04eu, 0x27c1fb55u}, {0x96e18233u, 0x7dec8b23u, 0x5cfa980eu, 0xb7d27547u, 0x64f79513u, 0xd0c76b57u, 0xbfcf724cu, 0xafd67842u, 0x85e88828u, 0x85e88828u, 0xb7d27547u, 0xd8c4685cu, 0x64f79513u, 0xbfcf724cu, 0x96e18233u, 0x6df29119u}},
        {{0x16b99480u, 0xda49a04fu, 0x4fc29162u, 0x01cf6159u}, {0x244d9e34u, 0x28db00bau, 0xe714d7b6u, 0xae2b9bbau, 0x257c6a60u, 0x244d9e34u, 0x27ac348eu, 0xae2b9bbau, 0x28db00bau, 0x28db00bau, 0x244d9e34u, 0x28db00bau, 0x257c6a60u, 0x244d9e34u, 0x244d9e34u, 0x244d9e34u}},
        {{0x76715a00u, 0x4aab68f3u, 0x92af19b6u, 0xf657c59du}, {0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u}},
        };
        const char *bc7Names[] = {"BC7 mode 0 block", "BC7 mode 1 block", "BC7 mode 2 block",
                                  "BC7 mode 3 block", "BC7 mode 4 block", "BC7 mode 5 block",
                                  "BC7 mode 6 block", "BC7 mode 7 block", "BC7 block without a mode"};
        for (unsigned i = 0; i < 9; i++) {
            checkBlock(bc7Names[i], DXGI_FORMAT_BC7_UNORM, bc7[i].block, 4,
                       std::vector<unsigned>(bc7[i].texels, bc7[i].texels + 16));
        }

        // One block per BC6H mode with random contents, then a reserved mode, unsigned and
        // signed; the 16 RGB texels as bcdec decodes them to floats
        const struct {
            unsigned block[4];
            unsigned texels[48];
        } bc6Unsigned[] = {
        {{0x8985b0d4u, 0xc1616623u, 0xd67e1526u, 0x6df92a4du}, {0x3defa000u, 0x43de8000u, 0x3edca000u, 0x3df8a000u, 0x43f72000u, 0x3ee12000u, 0x3df22000u, 0x43e52000u, 0x3edde000u, 0x3df44000u, 0x43eb2000u, 0x3edf0000u, 0x3e036000u, 0x43ed6000u, 0x3ec20000u, 0x3df44000u, 0x43eb2000u, 0x3edf0000u, 0x3deb4000u, 0x43d28000u, 0x3eda8000u, 0x3deb4000u, 0x43d28000u, 0x3eda8000u, 0x3df6c000u, 0x43dfc000u, 0x3ec9a000u, 0x3dcfe000u, 0x43b56000u, 0x3ee16000u, 0x3dcfe000u, 0x43b56000u, 0x3ee16000u, 0x3df68000u, 0x43f12000u, 0x3ee00000u, 0x3e0fe000u, 0x43fb0000u, 0x3eba6000u, 0x3df6c000u, 0x43dfc000u, 0x3ec9a000u, 0x3df6c000u, 0x43dfc000u, 0x3ec9a000u, 0x3dc34000u, 0x43a7c000u, 0x3ee90000u}},
        {{0x3a75c749u, 0x97d8c207u, 0x426e97bau, 0x7daac3d1u}, {0x3f158000u, 0x4552e000u, 0x3ab42000u, 0x3f158000u, 0x45a44000u, 0x39cd8000u, 0x42988000u, 0x45238000u, 0x3a1e8000u, 0x41cfe000u, 0x4366c000u, 0x3a2fe000u, 0x3f158000u, 0x45700000u, 0x3a61c000u, 0x3f158000u, 0x4538c000u, 0x3afe4000u, 0x3f158000u, 0x45700000u, 0x3a61c000u, 0x3dcf0000u, 0x3a862000u, 0x3a890000u, 0x3f158000u, 0x4552e000u, 0x3ab42000u, 0x3f158000u, 0x45048000u, 0x3b928000u, 0x3f158000u, 0x4552e000u, 0x3ab42000u, 0x3f158000u, 0x458a2000u, 0x3a17a000u, 0x3f158000u, 0x4538c000u, 0x3afe4000u, 0x3f158000u, 0x4552e000u, 0x3ab42000u, 0x3f158000u, 0x45be8000u, 0x39838000u, 0x3f158000u, 0x4552e000u, 0x3ab42000u}},
        {{0xc7892ae2u, 0x38228a2bu, 0x5770198eu, 0xd62cd395u}, {0x3a998000u, 0x45b3c000u, 0x4368c000u, 0x3aa32000u, 0x45bb8000u, 0x4368c000u, 0x3a85c000u, 0x45bbe000u, 0x435f0000u, 0x3a8b2000u, 0x45bc2000u, 0x4360e000u, 0x3a9c4000u, 0x45b60000u, 0x4368c000u, 0x3aa06000u, 0x45b96000u, 0x4368c000u, 0x3a9c2000u, 0x45bce000u, 0x4366e000u, 0x3a85c000u, 0x45bbe000u, 0x435f0000u, 0x3a9ae000u, 0x45b4e000u, 0x4368c000u, 0x3aa06000u, 0x45b96000u, 0x4368c000u, 0x3aa1a000u, 0x45bd4000u, 0x4368c000u, 0x3a96a000u, 0x45bca000u, 0x43650000u, 0x3a9ae000u, 0x45b4e000u, 0x4368c000u, 0x3aa1e000u, 0x45ba8000u, 0x4368c000u, 0x3a9c2000u, 0x45bce000u, 0x4366e000u, 0x3a96a000u, 0x45bca000u, 0x43650000u}},
        {{0xa2900fe6u, 0x7289628fu, 0x6aa4eea2u, 0xabb59d99u}, {0x40b74000u, 0x3a31e000u, 0x3f674000u, 0x40b78000u, 0x3a34e000u, 0x3f68a000u, 0x40b86000u, 0x3a3e4000u, 0x3f6cc000u, 0x40b78000u, 0x3a34e000u, 0x3f68a000u, 0x40b7e000u, 0x3a37e000u, 0x3f6a0000u, 0x40b74000u, 0x3a31e000u, 0x3f674000u, 0x40b7e000u, 0x3a37e000u, 0x3f6a0000u, 0x40b24000u, 0x3a2c8000u, 0x3f6ba000u, 0x40b8a000u, 0x3a414000u, 0x3f6e4000u, 0x40b74000u, 0x3a31e000u, 0x3f674000u, 0x40b5a000u, 0x3a1ee000u, 0x3f6ba000u, 0x40b36000u, 0x3a282000u, 0x3f6ba000u, 0x40b86000u, 0x3a3e4000u, 0x3f6cc000u, 0x40b5a000u, 0x3a1ee000u, 0x3f6ba000u, 0x40b36000u, 0x3a282000u, 0x3f6ba000u, 0x40b6c000u, 0x3a1aa000u, 0x3f6ba000u}},
        {{0xb563ea2au, 0x1f502f33u, 0x624aaaf6u, 0xac5da5ddu}, {0x3e712000u, 0x3d630000u, 0x43564000u, 0x3e74a000u, 0x3d63a000u, 0x43550000u, 0x3e74a000u, 0x3d63a000u, 0x43550000u, 0x3e6de000u, 0x3d628000u, 0x43574000u, 0x3e6c6000u, 0x3d656000u, 0x433d2000u, 0x3e764000u, 0x3d63e000u, 0x43548000u, 0x3e72c000u, 0x3d636000u, 0x4355a000u, 0x3e798000u, 0x3d646000u, 0x43536000u, 0x3e69a000u, 0x3d690000u, 0x433b8000u, 0x3e6f6000u, 0x3d618000u, 0x433f0000u, 0x3e77e000u, 0x3d642000u, 0x43540000u, 0x3e77e000u, 0x3d642000u, 0x43540000u, 0x3e722000u, 0x3d5de000u, 0x4340a000u, 0x3e642000u, 0x3d700000u, 0x43384000u, 0x3e6c6000u, 0x3d656000u, 0x433d2000u, 0x3e764000u, 0x3d63e000u, 0x43548000u}},
        {{0x7fdb6d8eu, 0xdc161417u, 0x2bce228au, 0xf723b061u}, {0x430f6000u, 0x45120000u, 0x4571e000u, 0x432fa000u, 0x453ba000u, 0x45312000u, 0x432fa000u, 0x45320000u, 0x4534c000u, 0x432fa000u, 0x45446000u, 0x452de000u, 0x430d2000u, 0x45238000u, 0x457aa000u, 0x430d2000u, 0x45238000u, 0x457aa000u, 0x4308e000u, 0x45466000u, 0x458c2000u, 0x432fa000u, 0x45320000u, 0x4534c000u, 0x4308e000u, 0x45466000u, 0x458c2000u, 0x43162000u, 0x44dbc000u, 0x4556c000u, 0x43162000u, 0x44dbc000u, 0x4556c000u, 0x430b0000u, 0x4534e000u, 0x45836000u, 0x430d2000u, 0x45238000u, 0x457aa000u, 0x43162000u, 0x44dbc000u, 0x4556c000u, 0x43140000u, 0x44ed4000u, 0x455f8000u, 0x43186000u, 0x44ca6000u, 0x454e2000u}},
        {{0x3afe8e52u, 0x8d7a753bu, 0xa91f695eu, 0xa130c125u}, {0x3e4b4000u, 0x47042000u, 0x41620000u, 0x3eb84000u, 0x473ce000u, 0x417c2000u, 0x3e7fc000u, 0x388a0000u, 0x41ea2000u, 0x3f20e000u, 0x38a10000u, 0x420ee000u, 0x3e81c000u, 0x47208000u, 0x416f0000u, 0x3ecc0000u, 0x3894e000u, 0x41fb8000u, 0x3e338000u, 0x387e4000u, 0x41d8a000u, 0x3eb84000u, 0x473ce000u, 0x417c2000u, 0x3eb84000u, 0x473ce000u, 0x417c2000u, 0x3de74000u, 0x38688000u, 0x41c74000u, 0x3ecc0000u, 0x3894e000u, 0x41fb8000u, 0x3eeec000u, 0x47594000u, 0x41894000u, 0x3ecc0000u, 0x3894e000u, 0x41fb8000u, 0x3e7fc000u, 0x388a0000u, 0x41ea2000u, 0x3eeec000u, 0x47594000u, 0x41894000u, 0x3dd82000u, 0x46c86000u, 0x41466000u}},
        {{0xb57a8056u, 0xc900f69fu, 0xe945d372u, 0x8d5c1c29u}, {0x3a386000u, 0x46ec8000u, 0x451c2000u, 0x40a84000u, 0x471be000u, 0x44bd4000u, 0x3c4a0000u, 0x46fbc000u, 0x44fda000u, 0x3c4a0000u, 0x46fbc000u, 0x44fda000u, 0x3883c000u, 0x44ed4000u, 0x44fcc000u, 0x45288000u, 0x3aad2000u, 0x4581e000u, 0x3ca70000u, 0x41926000u, 0x45284000u, 0x473a4000u, 0x38ffc000u, 0x4597c000u, 0x3a956000u, 0x433fc000u, 0x45128000u, 0x45288000u, 0x3aad2000u, 0x4581e000u, 0x473a4000u, 0x38ffc000u, 0x4597c000u, 0x3883c000u, 0x44ed4000u, 0x44fcc000u, 0x4316e000u, 0x3c5a8000u, 0x456c2000u, 0x3ca70000u, 0x41926000u, 0x45284000u, 0x45288000u, 0x3aad2000u, 0x4581e000u, 0x4316e000u, 0x3c5a8000u, 0x456c2000u}},
        {{0xdd55b77au, 0x8b357c43u, 0xc033f4c6u, 0x99ef456du}, {0x435a4000u, 0x42624000u, 0x4670c000u, 0x438e8000u, 0x42aa2000u, 0x40768000u, 0x4388c000u, 0x42434000u, 0x46aec000u, 0x4388c000u, 0x42434000u, 0x46aec000u, 0x43be8000u, 0x428ae000u, 0x45f28000u, 0x438e8000u, 0x42aa2000u, 0x40768000u, 0x438e8000u, 0x42aa2000u, 0x40768000u, 0x43afe000u, 0x42778000u, 0x46256000u, 0x43cb8000u, 0x429c6000u, 0x45c4c000u, 0x435a4000u, 0x42624000u, 0x4670c000u, 0x43b36000u, 0x42dcc000u, 0x3c41c000u, 0x43e5c000u, 0x42bf4000u, 0x45694000u, 0x43d8a000u, 0x42adc000u, 0x45970000u, 0x43afe000u, 0x42778000u, 0x46256000u, 0x43c4c000u, 0x42f4c000u, 0x3a43c000u, 0x43a1e000u, 0x42c4c000u, 0x3e3fe000u}},
        {{0x2ae3e7feu, 0xde102a27u, 0x11dba15au, 0x68aa00f1u}, {0x43726000u, 0x39686000u, 0x3fdd0000u, 0x3d248000u, 0x38c5a000u, 0x43fee000u, 0x416ba000u, 0x39340000u, 0x41310000u, 0x3f2b4000u, 0x38f9e000u, 0x42aae000u, 0x43050000u, 0x41150000u, 0x45330000u, 0x418e0000u, 0x3fe3c000u, 0x4578c000u, 0x3a11e000u, 0x39cc2000u, 0x46dd4000u, 0x3ea04000u, 0x3d818000u, 0x46044000u, 0x43050000u, 0x41150000u, 0x45330000u, 0x43050000u, 0x41150000u, 0x45330000u, 0x43050000u, 0x41150000u, 0x45330000u, 0x3b88c000u, 0x3afd4000u, 0x46978000u, 0x43726000u, 0x39686000u, 0x3fdd0000u, 0x45792000u, 0x399ca000u, 0x3e890000u, 0x43726000u, 0x39686000u, 0x3fdd0000u, 0x416ba000u, 0x39340000u, 0x41310000u}},
        {{0x60fa0583u, 0x5399644bu, 0x6481ed2eu, 0x450652b5u}, {0x39554000u, 0x3d77e000u, 0x3caa8000u, 0x38df0000u, 0x3ef18000u, 0x3dfb8000u, 0x39e22000u, 0x3bb66000u, 0x3b196000u, 0x39fe4000u, 0x3b5c6000u, 0x3ac92000u, 0x38c2e000u, 0x3f4b8000u, 0x3e4bc000u, 0x396be000u, 0x3d300000u, 0x3c6a6000u, 0x390c2000u, 0x3e61a000u, 0x3d7b2000u, 0x393ec000u, 0x3dbfe000u, 0x3ceac000u, 0x3922a000u, 0x3e19c000u, 0x3d3ae000u, 0x39b50000u, 0x3c464000u, 0x3b99c000u, 0x38df0000u, 0x3ef18000u, 0x3dfb8000u, 0x3922a000u, 0x3e19c000u, 0x3d3ae000u, 0x393ec000u, 0x3dbfe000u, 0x3ceac000u, 0x38ac6000u, 0x3f936000u, 0x3e8be000u, 0x3922a000u, 0x3e19c000u, 0x3d3ae000u, 0x390c2000u, 0x3e61a000u, 0x3d7b2000u}},
        {{0x56624487u, 0x78cdceafu, 0x8e532c42u, 0xecbc7eb9u}, {0x3c218000u, 0x414a0000u, 0x3f396000u, 0x3c108000u, 0x41754000u, 0x3f984000u, 0x3be44000u, 0x41e68000u, 0x40906000u, 0x3c1b0000u, 0x415aa000u, 0x3f5de000u, 0x3c15c000u, 0x41680000u, 0x3f7b2000u, 0x3c0b6000u, 0x4182a000u, 0x3fb58000u, 0x3bd88000u, 0x42048000u, 0x40d20000u, 0x3bfa6000u, 0x41ade000u, 0x40144000u, 0x3bf54000u, 0x41bb4000u, 0x40318000u, 0x3be98000u, 0x41d92000u, 0x40732000u, 0x3bd88000u, 0x42048000u, 0x40d20000u, 0x3bffa000u, 0x41a08000u, 0x3ff72000u, 0x3be44000u, 0x41e68000u, 0x40906000u, 0x3be98000u, 0x41d92000u, 0x40732000u, 0x3be44000u, 0x41e68000u, 0x40906000u, 0x3bd88000u, 0x42048000u, 0x40d20000u}},
        {{0xbc9018cbu, 0xa4c24d53u, 0x9236f296u, 0x3e8708fdu}, {0x406f6000u, 0x3cfb0000u, 0x419de000u, 0x404ec000u, 0x3d01c000u, 0x41b98000u, 0x40748000u, 0x3cf9e000u, 0x41996000u, 0x402ce000u, 0x3d08e000u, 0x41d64000u, 0x405e6000u, 0x3cfe8000u, 0x41ac4000u, 0x406f6000u, 0x3cfb0000u, 0x419de000u, 0x40748000u, 0x3cf9e000u, 0x41996000u, 0x404ec000u, 0x3d01c000u, 0x41b98000u, 0x4038a000u, 0x3d068000u, 0x41cc4000u, 0x402ce000u, 0x3d08e000u, 0x41d64000u, 0x40540000u, 0x3d00a000u, 0x41b52000u, 0x40804000u, 0x3cf76000u, 0x418f8000u, 0x40592000u, 0x3cffa000u, 0x41b0a000u, 0x40540000u, 0x3d00a000u, 0x41b52000u, 0x40322000u, 0x3d07c000u, 0x41d1c000u, 0x406f6000u, 0x3cfb0000u, 0x419de000u}},
        {{0x1794362fu, 0xc8080437u, 0xffe4142au, 0x1326b581u}, {0x39124000u, 0x3a20e000u, 0x416ae000u, 0x39124000u, 0x3a20e000u, 0x416ae000u, 0x39124000u, 0x3a20e000u, 0x416ae000u, 0x39122000u, 0x3a20e000u, 0x416ae000u, 0x39124000u, 0x3a20e000u, 0x416ae000u, 0x39128000u, 0x3a20e000u, 0x416ae000u, 0x39128000u, 0x3a20e000u, 0x416ae000u, 0x39128000u, 0x3a20e000u, 0x416ae000u, 0x39122000u, 0x3a20e000u, 0x416ae000u, 0x39126000u, 0x3a20e000u, 0x416ae000u, 0x39124000u, 0x3a20e000u, 0x416ae000u, 0x39126000u, 0x3a20e000u, 0x416ae000u, 0x39124000u, 0x3a20e000u, 0x416ae000u, 0x39124000u, 0x3a20e000u, 0x416ae000u, 0x39124000u, 0x3a20e000u, 0x416ae000u, 0x39122000u, 0x3a20e000u, 0x416ae000u}},
        {{0x5b5090f3u, 0x2050575bu, 0x6b34a4feu, 0xc4a68845u}, {0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u}},
        }, bc6Signed[] = {
        {{0x8985b0d4u, 0xc1616623u, 0xd67e1526u, 0x6df92a4du}, {0x43df6000u, 0xbf4aa000u, 0x45b96000u, 0x43f16000u, 0xbf196000u, 0x45c26000u, 0x43e44000u, 0xbf3d4000u, 0x45bbc000u, 0x43e8a000u, 0xbf314000u, 0x45be0000u, 0x4406c000u, 0xbf2cc000u, 0x45842000u, 0x43e8a000u, 0xbf314000u, 0x45be0000u, 0x43d6a000u, 0xbf62a000u, 0x45b50000u, 0x43d6a000u, 0xbf62a000u, 0x45b50000u, 0x43eda000u, 0xbf480000u, 0x45936000u, 0x439fc000u, 0xbf9ce000u, 0x45c2c000u, 0x439fc000u, 0xbf9ce000u, 0x45c2c000u, 0x43ed0000u, 0xbf254000u, 0x45c02000u, 0x441fe000u, 0xbf11a000u, 0x4574e000u, 0x43eda000u, 0xbf480000u, 0x45936000u, 0x43eda000u, 0xbf480000u, 0x45936000u, 0x4386a000u, 0xbfb82000u, 0x45d20000u}},
        {{0x3a75c749u, 0x97d8c207u, 0x426e97bau, 0x7daac3d1u}, {0x462b0000u, 0xbc980000u, 0x3d684000u, 0x462b0000u, 0xbbf54000u, 0x3b9b2000u, 0xc20d0000u, 0xbcf70000u, 0x3c3d0000u, 0xbf394000u, 0xbc0b8000u, 0x3c5fe000u, 0x462b0000u, 0xbc5de000u, 0x3cc3a000u, 0x462b0000u, 0xbccc6000u, 0x3dfc8000u, 0x462b0000u, 0xbc5de000u, 0x3cc3a000u, 0x3f394000u, 0x38a78000u, 0x3d122000u, 0x462b0000u, 0xbc980000u, 0x3d684000u, 0x462b0000u, 0xbd350000u, 0x3f250000u, 0x462b0000u, 0xbc980000u, 0x3d684000u, 0x462b0000u, 0xbc29a000u, 0x3c2f6000u, 0x462b0000u, 0xbccc6000u, 0x3dfc8000u, 0x462b0000u, 0xbc980000u, 0x3d684000u, 0x462b0000u, 0xbbc10000u, 0x3b070000u, 0x462b0000u, 0xbc980000u, 0x3d684000u}},
        {{0xc7892ae2u, 0x38228a2bu, 0x5770198eu, 0xd62cd395u}, {0x3d330000u, 0xbb9c2000u, 0xc0324000u, 0x3d466000u, 0xbb8ca000u, 0xc0324000u, 0x3d0b8000u, 0xbb8c0000u, 0xc045a000u, 0x3d166000u, 0xbb8b8000u, 0xc041e000u, 0x3d388000u, 0xbb97c000u, 0xc0324000u, 0x3d40e000u, 0xbb910000u, 0xc0324000u, 0x3d386000u, 0xbb89e000u, 0xc0360000u, 0x3d0b8000u, 0xbb8c0000u, 0xc045a000u, 0x3d35c000u, 0xbb9a0000u, 0xc0324000u, 0x3d40e000u, 0xbb910000u, 0xc0324000u, 0x3d434000u, 0xbb894000u, 0xc0322000u, 0x3d2d6000u, 0xbb8a6000u, 0xc039c000u, 0x3d35c000u, 0xbb9a0000u, 0xc0324000u, 0x3d43c000u, 0xbb8ec000u, 0xc0324000u, 0x3d386000u, 0xbb89e000u, 0xc0360000u, 0x3d2d6000u, 0xbb8a6000u, 0xc039c000u}},
        {{0xa2900fe6u, 0x7289628fu, 0x6aa4eea2u, 0xabb59d99u}, {0xc5952000u, 0x3c63e000u, 0x46ce8000u, 0xc594a000u, 0x3c69e000u, 0x46d14000u, 0xc5930000u, 0x3c7c8000u, 0x46d9a000u, 0xc594a000u, 0x3c69e000u, 0x46d14000u, 0xc5940000u, 0x3c6fe000u, 0x46d40000u, 0xc5952000u, 0x3c63e000u, 0x46ce8000u, 0xc5940000u, 0x3c6fe000u, 0x46d40000u, 0xc59f4000u, 0x3c590000u, 0x46d76000u, 0xc5926000u, 0x3c82a000u, 0x46dc8000u, 0xc5952000u, 0x3c63e000u, 0x46ce8000u, 0xc5986000u, 0x3c3de000u, 0x46d76000u, 0xc59d0000u, 0x3c506000u, 0x46d76000u, 0xc5930000u, 0x3c7c8000u, 0x46d9a000u, 0xc5986000u, 0x3c3de000u, 0x46d76000u, 0xc59d0000u, 0x3c506000u, 0x46d76000u, 0xc5964000u, 0x3c354000u, 0x46d76000u}},
        {{0xb563ea2au, 0x1f502f33u, 0x624aaaf6u, 0xac5da5ddu}, {0x44e24000u, 0x42c62000u, 0xc0574000u, 0x44e94000u, 0x42c74000u, 0xc059a000u, 0x44e94000u, 0x42c74000u, 0xc059a000u, 0x44dbc000u, 0x42c50000u, 0xc0552000u, 0x44d8c000u, 0x42cae000u, 0xc0896000u, 0x44ec8000u, 0x42c7c000u, 0xc05ac000u, 0x44e58000u, 0x42c6c000u, 0xc0586000u, 0x44f30000u, 0x42c8e000u, 0xc05ce000u, 0x44d34000u, 0x42d20000u, 0xc08ca000u, 0x44dec000u, 0x42c32000u, 0xc085a000u, 0x44efc000u, 0x42c86000u, 0xc05bc000u, 0x44efc000u, 0x42c86000u, 0xc05bc000u, 0x44e44000u, 0x42bbe000u, 0xc0826000u, 0x44c86000u, 0x42e02000u, 0xc0932000u, 0x44d8c000u, 0x42cae000u, 0xc0896000u, 0x44ec8000u, 0x42c7c000u, 0xc05ac000u}},
        {{0x7fdb6d8eu, 0xdc161417u, 0x2bce228au, 0xf723b061u}, {0xc0f0a000u, 0xbceb6000u, 0xbc2b8000u, 0xc0b04000u, 0xbc980000u, 0xbcad2000u, 0xc0b04000u, 0xbcab6000u, 0xbca5c000u, 0xc0b04000u, 0xbc86a000u, 0xbcb3a000u, 0xc0f50000u, 0xbcc88000u, 0xbc1a2000u, 0xc0f50000u, 0xbcc88000u, 0xbc1a2000u, 0xc0fdc000u, 0xbc82c000u, 0xbbf74000u, 0xc0b04000u, 0xbcab6000u, 0xbca5c000u, 0xc0fdc000u, 0xbc82c000u, 0xbbf74000u, 0xc0e30000u, 0xbd57e000u, 0xbc61c000u, 0xc0e30000u, 0xbd57e000u, 0xbc61c000u, 0xc0f96000u, 0xbca5a000u, 0xbc08a000u, 0xc0f50000u, 0xbcc88000u, 0xbc1a2000u, 0xc0e30000u, 0xbd57e000u, 0xbc61c000u, 0xc0e76000u, 0xbd350000u, 0xbc506000u, 0xc0dec000u, 0xbd7ac000u, 0xbc734000u}},
        {{0x3afe8e52u, 0x8d7a753bu, 0xa91f695eu, 0xa130c125u}, {0x44968000u, 0xb9168000u, 0xc45ae000u, 0x45708000u, 0xb8a52000u, 0xc426a000u, 0x3c3ee000u, 0x39140000u, 0xc34ac000u, 0xbbbc2000u, 0x39420000u, 0xc3012000u, 0x45038000u, 0xb8ddc000u, 0xc440c000u, 0x386e4000u, 0x3929e000u, 0xc327e000u, 0x4006a000u, 0x38fe4000u, 0xc36da000u, 0x45708000u, 0xb8a52000u, 0xc426a000u, 0x45708000u, 0xb8a52000u, 0xc426a000u, 0x43ce8000u, 0x38e88000u, 0xc3908000u, 0x386e4000u, 0x3929e000u, 0xc327e000u, 0x45dd8000u, 0xb8590000u, 0xc40c8000u, 0x386e4000u, 0x3929e000u, 0xc327e000u, 0x3c3ee000u, 0x39140000u, 0xc34ac000u, 0x45dd8000u, 0xb8590000u, 0xc40c8000u, 0x43b06000u, 0xb98e2000u, 0xc4922000u}},
        {{0xb57a8056u, 0xc900f69fu, 0xe945d372u, 0x8d5c1c29u}, {0x37030000u, 0xb945e000u, 0xbce68000u, 0xb8ad6000u, 0xb8e70000u, 0xbda46000u, 0xb7b20000u, 0xb9276000u, 0xbd238000u, 0xb7b20000u, 0xb9276000u, 0xbd238000u, 0x39078000u, 0xbd448000u, 0xbd258000u, 0xb85ac000u, 0x38f9e000u, 0xbc1b0000u, 0x388d6000u, 0xbb396000u, 0xbcce4000u, 0xb8aa8000u, 0x39ff8000u, 0xbbef8000u, 0x38ca6000u, 0xbc3ee000u, 0xbcf9e000u, 0xb85ac000u, 0x38f9e000u, 0xbc1b0000u, 0xb8aa8000u, 0x39ff8000u, 0xbbef8000u, 0x39078000u, 0xbd448000u, 0xbd258000u, 0xb7c18000u, 0xb6ba0000u, 0xbc46a000u, 0x388d6000u, 0xbb396000u, 0xbcce4000u, 0xb85ac000u, 0x38f9e000u, 0xbc1b0000u, 0xb7c18000u, 0xb6ba0000u, 0xbc46a000u}},
        {{0xdd55b77au, 0x8b357c43u, 0xc033f4c6u, 0x99ef456du}, {0xc06a8000u, 0xc25a8000u, 0xba3d8000u, 0xc001e000u, 0xc1caa000u, 0xb910a000u, 0xc00d8000u, 0xc2988000u, 0xb9c18000u, 0xc00d8000u, 0xc2988000u, 0xb9c18000u, 0xbfa1e000u, 0xc2092000u, 0xbb39c000u, 0xc001e000u, 0xc1caa000u, 0xb910a000u, 0xc001e000u, 0xc1caa000u, 0xb910a000u, 0xbfbf0000u, 0xc22fe000u, 0xbad42000u, 0xbf87c000u, 0xc1e64000u, 0xbb956000u, 0xc06a8000u, 0xc25a8000u, 0xba3d8000u, 0xbfb84000u, 0xc1656000u, 0xb7f40000u, 0xbf538000u, 0xc1a08000u, 0xbc4c8000u, 0xbf6da000u, 0xc1c36000u, 0xbbf0e000u, 0xbfbf0000u, 0xc22fe000u, 0xbad42000u, 0xbf956000u, 0xc1356000u, 0x379c8000u, 0xbfdb2000u, 0xc1954000u, 0xb8a14000u}},
        {{0x2ae3e7feu, 0xde102a27u, 0x11dba15au, 0x68aa00f1u}, {0x373a0000u, 0x3ad0c000u, 0x3edf4000u, 0x395cc000u, 0x398b4000u, 0x395cc000u, 0x387fc000u, 0x3a682000u, 0x3d19e000u, 0x38f42000u, 0x39f3e000u, 0x3b222000u, 0xc1720000u, 0xc5520000u, 0xbd160000u, 0xbff26000u, 0xc346e000u, 0xbc8a8000u, 0xb8134000u, 0xb8d52000u, 0xb9c18000u, 0xbcf32000u, 0xbf30a000u, 0xbb738000u, 0xc1720000u, 0xc5520000u, 0xbd160000u, 0xc1720000u, 0xc5520000u, 0xbd160000u, 0xc1720000u, 0xc5520000u, 0xbd160000u, 0xb9c94000u, 0xbae04000u, 0xba4d0000u, 0x373a0000u, 0x3ad0c000u, 0x3edf4000u, 0xb822c000u, 0x3b396000u, 0x40a4a000u, 0x373a0000u, 0x3ad0c000u, 0x3edf4000u, 0x387fc000u, 0x3a682000u, 0x3d19e000u}},
        {{0x60fa0583u, 0x5399644bu, 0x6481ed2eu, 0x450652b5u}, {0x3aaaa000u, 0x42efe000u, 0x41552000u, 0x39be2000u, 0x45e32000u, 0x43f70000u, 0x3bc44000u, 0x3f6cc000u, 0x3e32e000u, 0x3bfc8000u, 0x3eb8e000u, 0x3d926000u, 0x3985e000u, 0x46970000u, 0x44978000u, 0x3ad7c000u, 0x42600000u, 0x40d4c000u, 0x3a184000u, 0x44c36000u, 0x42f64000u, 0x3a7da000u, 0x437fc000u, 0x41d58000u, 0x3a454000u, 0x44338000u, 0x4275e000u, 0x3b6a2000u, 0x408c8000u, 0x3f33a000u, 0x39be2000u, 0x45e32000u, 0x43f70000u, 0x3a454000u, 0x44338000u, 0x4275e000u, 0x3a7da000u, 0x437fc000u, 0x41d58000u, 0x3958e000u, 0x4726e000u, 0x4517e000u, 0x3a454000u, 0x44338000u, 0x4275e000u, 0x3a184000u, 0x44c36000u, 0x42f64000u}},
        {{0x56624487u, 0x78cdceafu, 0x8e532c42u, 0xecbc7eb9u}, {0x40430000u, 0xc46fc000u, 0x4482a000u, 0x40212000u, 0xc4192000u, 0x3ef38000u, 0x3fc8a000u, 0xc336c000u, 0xbf964000u, 0x40360000u, 0xc44e6000u, 0x425f4000u, 0x402ba000u, 0xc433c000u, 0x40a96000u, 0x4016c000u, 0xc3fe8000u, 0x3d3da000u, 0x3fb12000u, 0xc2fac000u, 0xc36f8000u, 0x3ff4e000u, 0xc3a7e000u, 0xb822c000u, 0x3fea8000u, 0xc38d4000u, 0xba074000u, 0x3fd32000u, 0xc3516000u, 0xbde06000u, 0x3fb12000u, 0xc2fac000u, 0xc36f8000u, 0x3fff4000u, 0xc3c2a000u, 0x39648000u, 0x3fc8a000u, 0xc336c000u, 0xbf964000u, 0x3fd32000u, 0xc3516000u, 0xbde06000u, 0x3fc8a000u, 0xc336c000u, 0xbf964000u, 0x3fb12000u, 0xc2fac000u, 0xc36f8000u}},
        {{0xbc9018cbu, 0xa4c24d53u, 0x9236f296u, 0x3e8708fdu}, {0xc6232000u, 0x41f60000u, 0xc3c62000u, 0xc6644000u, 0x4203a000u, 0xc38ec000u, 0xc618a000u, 0x41f3e000u, 0xc3cee000u, 0xc6a7e000u, 0x4211c000u, 0xc3556000u, 0xc6450000u, 0x41fd2000u, 0xc3a94000u, 0xc6232000u, 0x41f60000u, 0xc3c62000u, 0xc618a000u, 0x41f3e000u, 0xc3cee000u, 0xc6644000u, 0x4203a000u, 0xc38ec000u, 0xc6906000u, 0x420d0000u, 0xc3694000u, 0xc6a7e000u, 0x4211c000u, 0xc3556000u, 0xc659c000u, 0x42016000u, 0xc397a000u, 0xc6014000u, 0x41eee000u, 0xc3e2c000u, 0xc64f6000u, 0x41ff4000u, 0xc3a06000u, 0xc659c000u, 0x42016000u, 0xc397a000u, 0xc69d8000u, 0x420fa000u, 0xc35e2000u, 0xc6232000u, 0x41f60000u, 0xc3c62000u}},
        {{0x1794362fu, 0xc8080437u, 0xffe4142au, 0x1326b581u}, {0x3a24a000u, 0x3c41c000u, 0xc42a2000u, 0x3a248000u, 0x3c41c000u, 0xc42a2000u, 0x3a24a000u, 0x3c41c000u, 0xc42a2000u, 0x3a246000u, 0x3c41c000u, 0xc42a2000u, 0x3a24a000u, 0x3c41c000u, 0xc42a2000u, 0x3a252000u, 0x3c41c000u, 0xc42a2000u, 0x3a252000u, 0x3c41c000u, 0xc42a2000u, 0x3a252000u, 0x3c41c000u, 0xc42a2000u, 0x3a246000u, 0x3c41c000u, 0xc42a2000u, 0x3a24c000u, 0x3c41c000u, 0xc42a2000u, 0x3a24a000u, 0x3c41c000u, 0xc42a2000u, 0x3a24e000u, 0x3c41c000u, 0xc42a2000u, 0x3a24a000u, 0x3c41c000u, 0xc42a2000u, 0x3a248000u, 0x3c41c000u, 0xc42a2000u, 0x3a248000u, 0x3c41c000u, 0xc42a2000u, 0x3a246000u, 0x3c41c000u, 0xc42a2000u}},
        {{0x5b5090f3u, 0x2050575bu, 0x6b34a4feu, 0xc4a68845u}, {0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u}},
        };
        const char *bc6Names[] = {"mode 1", "mode 2", "mode 3", "mode 4", "mode 5", "mode 6", "mode 7", "mode 8", "mode 9", "mode 10", "mode 11", "mode 12", "mode 13", "mode 14", "reserved mode"};
        for (unsigned i = 0; i < 15; i++) {
            checkFloatBlock((std::string("BC6H unsigned ") + bc6Names[i]).c_str(),
                            DXGI_FORMAT_BC6H_UF16, bc6Unsigned[i].block, bc6Unsigned[i].texels);
            checkFloatBlock((std::string("BC6H signed ") + bc6Names[i]).c_str(),
                            DXGI_FORMAT_BC6H_SF16, bc6Signed[i].block, bc6Signed[i].texels);
        }
    }

    // RGBA8 resources written through shader stores, a clear and mip generation, which the
    // shaders behind them declare without a format.
    void storageWriteTest()
    {
        ID3D11Texture2D *image = createTexture(4, 1, D3D11_BIND_UNORDERED_ACCESS, 0, nullptr);
        ID3D11Buffer *buffer = createBuffer(16, 4, D3D11_BIND_UNORDERED_ACCESS, 0, 0u);
        D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {};
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        desc.Buffer.NumElements = 16;
        ID3D11UnorderedAccessView *uavs[2] = {};
        m_device->CreateUnorderedAccessView(image, nullptr, &uavs[0]);
        m_device->CreateUnorderedAccessView(buffer, &desc, &uavs[1]);

        m_context->CSSetShader(m_csStore, nullptr, 0);
        m_context->CSSetUnorderedAccessViews(3, 2, uavs, nullptr);
        m_context->Dispatch(1, 1, 1);
        ID3D11UnorderedAccessView *noUavs[2] = {};
        m_context->CSSetUnorderedAccessViews(3, 2, noUavs, nullptr);

        checkNear("image store writes the texel", readTexel(image, 0, 1, 2), 0xff808040u);
        checkNear("typed buffer store writes the element", readBack(buffer, 16)[2], 0xffff0080u);

        const float green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
        m_context->ClearUnorderedAccessViewFloat(uavs[0], green);
        check("UAV clear writes the texel", readTexel(image, 0, 3, 3), Green);

        const unsigned texels[4] = {Red, Red, Blue, Blue};
        ID3D11Texture2D *mips = createTexture(2, 2,
            D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, D3D11_RESOURCE_MISC_GENERATE_MIPS,
            texels);
        ID3D11ShaderResourceView *view = nullptr;
        m_device->CreateShaderResourceView(mips, nullptr, &view);
        m_context->GenerateMips(view);
        checkNear("GenerateMips averages the texels", readTexel(mips, 1, 0, 0), 0xff800080u);

        view->Release();
        mips->Release();
        for (auto *uav : uavs) {
            uav->Release();
        }
        buffer->Release();
        image->Release();
    }

    int failures() const
    {
        return m_failures;
    }

private:
    // Dword i of the buffer holds first + i.
    ID3D11Buffer *createBuffer(UINT dwords, UINT stride, UINT bind, UINT misc, unsigned first)
    {
        D3D11_BUFFER_DESC desc = {};
        desc.ByteWidth = dwords * 4;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = bind;
        desc.MiscFlags = misc;
        desc.StructureByteStride = (misc & D3D11_RESOURCE_MISC_BUFFER_STRUCTURED) ? stride : 0;
        std::vector<unsigned> fill(dwords);
        for (UINT i = 0; i < dwords; i++) {
            fill[i] = first == 0xffffffffu ? first : first + i;
        }
        D3D11_SUBRESOURCE_DATA data = {fill.data(), 0, 0};
        ID3D11Buffer *buffer = nullptr;
        m_device->CreateBuffer(&desc, &data, &buffer);
        return buffer;
    }

    ID3D11Buffer *createInitializedBuffer(const void *data, UINT size, UINT bind)
    {
        D3D11_BUFFER_DESC desc = {};
        desc.ByteWidth = size;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = bind;
        const D3D11_SUBRESOURCE_DATA init = {data, 0, 0};
        ID3D11Buffer *buffer = nullptr;
        m_device->CreateBuffer(&desc, &init, &buffer);
        return buffer;
    }

    ID3D11UnorderedAccessView *createRawUav(ID3D11Buffer *buffer, UINT first, UINT count)
    {
        D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {};
        uav.Format = DXGI_FORMAT_R32_TYPELESS;
        uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        uav.Buffer.FirstElement = first;
        uav.Buffer.NumElements = count;
        uav.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
        ID3D11UnorderedAccessView *view = nullptr;
        m_device->CreateUnorderedAccessView(buffer, &uav, &view);
        return view;
    }

    // A square RGBA8 texture; with initial data, mip 0 holds the texels and the rest is zero.
    ID3D11Texture2D *createTexture(UINT size, UINT mips, UINT bind, UINT misc, const unsigned *texels)
    {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = size;
        desc.Height = size;
        desc.MipLevels = mips;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = bind;
        desc.MiscFlags = misc;
        const std::vector<unsigned> zero(size * size);
        std::vector<D3D11_SUBRESOURCE_DATA> data(mips);
        for (UINT i = 0; i < mips; i++) {
            data[i] = {i == 0 && texels ? texels : zero.data(), (size >> i) * 4, 0};
        }
        ID3D11Texture2D *texture = nullptr;
        m_device->CreateTexture2D(&desc, data.data(), &texture);
        return texture;
    }

    unsigned readTexel(ID3D11Texture2D *texture, UINT mip, UINT x, UINT y)
    {
        D3D11_TEXTURE2D_DESC desc = {};
        texture->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.MiscFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ID3D11Texture2D *staging = nullptr;
        m_device->CreateTexture2D(&desc, nullptr, &staging);
        m_context->CopyResource(staging, texture);

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        m_context->Map(staging, mip, D3D11_MAP_READ, 0, &mapped);
        const auto *row = static_cast<const unsigned char *>(mapped.pData) + y * mapped.RowPitch;
        unsigned texel = 0;
        std::memcpy(&texel, row + x * 4, 4);
        m_context->Unmap(staging, mip);
        staging->Release();
        return texel;
    }

    std::vector<unsigned> readBack(ID3D11Buffer *buffer, UINT dwords)
    {
        D3D11_BUFFER_DESC desc = {};
        desc.ByteWidth = dwords * 4;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ID3D11Buffer *staging = nullptr;
        m_device->CreateBuffer(&desc, nullptr, &staging);
        m_context->CopyResource(staging, buffer);

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        m_context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped);
        const auto *values = static_cast<const unsigned *>(mapped.pData);
        std::vector<unsigned> result(values, values + dwords);
        m_context->Unmap(staging, 0);
        staging->Release();
        return result;
    }

    ID3D11Texture2D *createBlockTexture(DXGI_FORMAT format, const unsigned *block, UINT words)
    {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = 4;
        desc.Height = 4;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data = {block, words * 4, words * 4};
        ID3D11Texture2D *texture = nullptr;
        if (FAILED(m_device->CreateTexture2D(&desc, &data, &texture))) {
            return nullptr;
        }
        return texture;
    }

    std::vector<unsigned> readBlock(ID3D11ComputeShader *shader, ID3D11Texture2D *texture,
                                    UINT dwords)
    {
        ID3D11ShaderResourceView *view = nullptr;
        m_device->CreateShaderResourceView(texture, nullptr, &view);
        ID3D11Buffer *result = createBuffer(dwords, 4, D3D11_BIND_UNORDERED_ACCESS,
                                            D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0u);
        ID3D11UnorderedAccessView *uav = createRawUav(result, 0, dwords);
        m_context->CSSetShader(shader, nullptr, 0);
        m_context->CSSetShaderResources(5, 1, &view);
        m_context->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
        m_context->Dispatch(1, 1, 1);
        std::vector<unsigned> values = readBack(result, dwords);

        ID3D11ShaderResourceView *noView = nullptr;
        m_context->CSSetShaderResources(5, 1, &noView);
        uav->Release();
        result->Release();
        view->Release();
        return values;
    }

    void checkBlock(const char *what, DXGI_FORMAT format, const unsigned *block, UINT words,
                    const std::vector<unsigned> &expected)
    {
        ID3D11Texture2D *texture = createBlockTexture(format, block, words);
        if (!texture) {
            check(what, 0u, 1u);
            return;
        }
        const std::vector<unsigned> values = readBlock(m_csBlock, texture, 16);
        for (unsigned i = 0; i < expected.size(); i++) {
            std::printf("  %s texel %u: 0x%08x\n", what, i, values[i]);
            checkNear(what, values[i], expected[i]);
        }
        texture->Release();
    }

    // Hardware decoders may round the half result either way, so each channel may be one
    // half-float step off.
    void checkFloatBlock(const char *what, DXGI_FORMAT format, const unsigned *block,
                         const unsigned *expected)
    {
        ID3D11Texture2D *texture = createBlockTexture(format, block, 4);
        if (!texture) {
            check(what, 0u, 1u);
            return;
        }
        const std::vector<unsigned> values = readBlock(m_csBlockFloat, texture, 48);
        unsigned failures = 0;
        for (unsigned i = 0; i < 48; i++) {
            float got = 0.0f;
            float want = 0.0f;
            std::memcpy(&got, &values[i], 4);
            std::memcpy(&want, &expected[i], 4);
            const float step = std::max(std::fabs(want) / 1024.0f, 1.0f / 16777216.0f);
            if (std::fabs(got - want) > step) {
                std::printf("  %s channel %u: %g, expected %g\n", what, i, got, want);
                failures++;
            }
        }
        check(what, failures, 0u);
        texture->Release();
    }

    void checkNear(const char *what, unsigned got, unsigned expected)
    {
        bool withinOne = true;
        for (unsigned shift = 0; shift < 32; shift += 8) {
            const int a = int((got >> shift) & 0xffu);
            const int b = int((expected >> shift) & 0xffu);
            withinOne = withinOne && a - b <= 1 && b - a <= 1;
        }
        check(what, withinOne ? expected : got, expected);
    }

    ID3D11Texture2D *createTarget(UINT samples)
    {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = Size;
        desc.Height = Size;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = samples;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET;
        ID3D11Texture2D *texture = nullptr;
        m_device->CreateTexture2D(&desc, nullptr, &texture);
        return texture;
    }

    void bind(ID3D11RenderTargetView *rtv, ID3D11DepthStencilView *dsv)
    {
        m_context->OMSetRenderTargets(1, &rtv, dsv);
    }

    void clear(ID3D11RenderTargetView *rtv, float r, float g, float b)
    {
        const float color[4] = {r, g, b, 1.0f};
        m_context->ClearRenderTargetView(rtv, color);
    }

    void setBlend(D3D11_BLEND src, D3D11_BLEND dst, D3D11_BLEND srcAlpha, D3D11_BLEND dstAlpha)
    {
        D3D11_BLEND_DESC desc = {};
        desc.RenderTarget[0].BlendEnable = TRUE;
        desc.RenderTarget[0].SrcBlend = src;
        desc.RenderTarget[0].DestBlend = dst;
        desc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        desc.RenderTarget[0].SrcBlendAlpha = srcAlpha;
        desc.RenderTarget[0].DestBlendAlpha = dstAlpha;
        desc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        ID3D11BlendState *state = nullptr;
        m_device->CreateBlendState(&desc, &state);
        m_context->OMSetBlendState(state, nullptr, 0xffffffffu);
        state->Release();
    }

    void setRasterizer(D3D11_CULL_MODE cull, INT depthBias = 0)
    {
        D3D11_RASTERIZER_DESC desc = {};
        desc.FillMode = D3D11_FILL_SOLID;
        desc.CullMode = cull;
        desc.DepthBias = depthBias;
        desc.DepthClipEnable = TRUE;
        ID3D11RasterizerState *state = nullptr;
        m_device->CreateRasterizerState(&desc, &state);
        m_context->RSSetState(state);
        state->Release();
    }

    void setDepth(bool enable, D3D11_COMPARISON_FUNC func, bool write)
    {
        D3D11_DEPTH_STENCIL_DESC desc = {};
        desc.DepthEnable = enable;
        desc.DepthFunc = func;
        desc.DepthWriteMask = write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        ID3D11DepthStencilState *state = nullptr;
        m_device->CreateDepthStencilState(&desc, &state);
        m_context->OMSetDepthStencilState(state, 0);
        state->Release();
    }

    void setStencil(D3D11_COMPARISON_FUNC func, D3D11_STENCIL_OP passOp, UINT ref)
    {
        D3D11_DEPTH_STENCIL_DESC desc = {};
        desc.StencilEnable = TRUE;
        desc.StencilReadMask = 0xff;
        desc.StencilWriteMask = 0xff;
        desc.FrontFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, passOp, func};
        desc.BackFace = desc.FrontFace;
        ID3D11DepthStencilState *state = nullptr;
        m_device->CreateDepthStencilState(&desc, &state);
        m_context->OMSetDepthStencilState(state, ref);
        state->Release();
    }

    void setConstants(float r, float g, float b, float depth, bool discardLeft)
    {
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        m_context->Map(m_constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
        DrawConstants constants = {{r, g, b, 1.0f}, depth, discardLeft ? 1.0f : 0.0f, {}};
        std::memcpy(mapped.pData, &constants, sizeof(constants));
        m_context->Unmap(m_constants, 0);
    }

    void draw(float r, float g, float b, float depth, bool discardLeft)
    {
        setConstants(r, g, b, depth, discardLeft);
        m_context->Draw(3, 0);
    }

    ID3D11Texture2D *createTexture(UINT width, UINT height, DXGI_FORMAT format, UINT bind)
    {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = bind;
        ID3D11Texture2D *texture = nullptr;
        m_device->CreateTexture2D(&desc, nullptr, &texture);
        return texture;
    }

    // One texel of any 32-bit texture, read through a 1x1 staging copy in the given format.
    unsigned texel(ID3D11Texture2D *texture, DXGI_FORMAT format, UINT x, UINT y)
    {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = 1;
        desc.Height = 1;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ID3D11Texture2D *staging = nullptr;
        m_device->CreateTexture2D(&desc, nullptr, &staging);
        const D3D11_BOX box = {x, y, 0, x + 1, y + 1, 1};
        m_context->CopySubresourceRegion(staging, 0, 0, 0, 0, texture, 0, &box);
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        m_context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped);
        unsigned value = 0;
        std::memcpy(&value, mapped.pData, sizeof(value));
        m_context->Unmap(staging, 0);
        staging->Release();
        return value;
    }

    unsigned pixel(ID3D11Texture2D *texture, UINT x, UINT y)
    {
        m_context->CopyResource(m_staging, texture);
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        m_context->Map(m_staging, 0, D3D11_MAP_READ, 0, &mapped);
        const auto *row = static_cast<const unsigned char *>(mapped.pData) + y * mapped.RowPitch;
        unsigned value = 0;
        std::memcpy(&value, row + x * 4, sizeof(value));
        m_context->Unmap(m_staging, 0);
        return value;
    }

    unsigned resolvedPixel(ID3D11Texture2D *msaa)
    {
        ID3D11Texture2D *resolved = createTarget(1);
        m_context->ResolveSubresource(resolved, 0, msaa, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
        unsigned value = pixel(resolved, 32, 32);
        resolved->Release();
        return value;
    }

    void check(const char *what, unsigned got, unsigned expected)
    {
        const bool pass = got == expected;
        std::printf("%s %s: 0x%08x (expected 0x%08x)\n", pass ? "PASS" : "FAIL", what, got,
                    expected);
        m_failures += pass ? 0 : 1;
    }

    ID3D11Device *m_device = nullptr;
    ID3D11DeviceContext *m_context = nullptr;
    ID3D11Texture2D *m_target = nullptr;
    ID3D11RenderTargetView *m_rtv = nullptr;
    ID3D11Texture2D *m_depth = nullptr;
    ID3D11DepthStencilView *m_dsv = nullptr;
    ID3D11Texture2D *m_staging = nullptr;
    ID3D11Buffer *m_constants = nullptr;
    ID3D11VertexShader *m_vs = nullptr;
    ID3D11VertexShader *m_vsViewport = nullptr;
    ID3D11VertexShader *m_vsBuffer = nullptr;
    ID3D11InputLayout *m_layout = nullptr;
    ID3D11PixelShader *m_ps = nullptr;
    ID3D11PixelShader *m_psDual = nullptr;
    ID3D11VertexShader *m_vsWide = nullptr;
    ID3D11PixelShader *m_psNarrow = nullptr;
    ID3D11PixelShader *m_psSample = nullptr;
    ID3D11VertexShader *m_vsColorTex = nullptr;
    ID3D11PixelShader *m_psLateTex = nullptr;
    ID3D11PixelShader *m_psLateSample = nullptr;
    ID3D11SamplerState *m_sampler = nullptr;
    ID3D11ComputeShader *m_cs = nullptr;
    ID3D11ComputeShader *m_csNull = nullptr;
    ID3D11ComputeShader *m_csBounds = nullptr;
    ID3D11ComputeShader *m_csBlock = nullptr;
    ID3D11ComputeShader *m_csStore = nullptr;
    ID3D11ComputeShader *m_csBlockFloat = nullptr;
    int m_failures = 0;
};

} // namespace

int main()
{
    Harness harness;
    if (!harness.init()) {
        return 1;
    }
    harness.depthTest();
    harness.cullTest();
    harness.depthBiasTest();
    harness.stencilTest();
    harness.discardTest();
    harness.dualSourceBlendTest();
    harness.vertexBufferTest();
    harness.typelessFrameTest();
    harness.samplerTest();
    harness.lateInputTest();
    harness.spriteTest();
    harness.resolveTest();
    harness.viewportTest();
    harness.interfaceTest();
    harness.computeTest();
    harness.nullResourceTest();
    harness.boundsTest();
    harness.blockCompressionTest();
    harness.storageWriteTest();
    std::printf("%d failures\n", harness.failures());
    return harness.failures() == 0 ? 0 : 1;
}
