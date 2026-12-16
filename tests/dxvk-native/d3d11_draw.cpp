// Draws known scenes through DXVK native on the device's Vulkan driver and checks pixels read back:
// depth test and write, depth bias, stencil test and write, cull mode, discard, dual-source
// blending, vertices from a strided vertex buffer, an MSAA resolve, two viewports with a shader
// that selects one, a vertex output wider than the pixel shader reads, groupshared memory in
// compute, zeroes read from unbound resources, buffer accesses through views at an offset below the
// device's alignment and past a view's end (loads read zero, stores and atomics are dropped),
// stores to images and typed buffers whose shaders declare no format, a UAV clear and GenerateMips, BC blocks read back as texels, and a frame shaped like Hades':
// an indexed draw into a screen-sized typeless BGRA target, sampled into a BGRA target, and
// Hades' sprite vertex shader, whose inputs and outputs share their names.
// Prints one PASS or FAIL line per check; exits nonzero on any failure.
#include <array>
#include <cstdio>
#include <cstring>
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
               m_csBounds && m_csBlock && m_csStore;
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

    void checkBlock(const char *what, DXGI_FORMAT format, const unsigned *block, UINT words,
                    std::array<unsigned, 4> expected)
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
            check(what, 0u, 1u);
            return;
        }
        ID3D11ShaderResourceView *view = nullptr;
        m_device->CreateShaderResourceView(texture, nullptr, &view);

        ID3D11Buffer *result = createBuffer(16, 4, D3D11_BIND_UNORDERED_ACCESS,
                                            D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0u);
        ID3D11UnorderedAccessView *uav = createRawUav(result, 0, 16);
        m_context->CSSetShader(m_csBlock, nullptr, 0);
        m_context->CSSetShaderResources(5, 1, &view);
        m_context->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
        m_context->Dispatch(1, 1, 1);

        const std::vector<unsigned> values = readBack(result, 16);
        for (unsigned i = 0; i < expected.size(); i++) {
            std::printf("  %s texel %u: 0x%08x\n", what, i, values[i]);
            checkNear(what, values[i], expected[i]);
        }

        ID3D11ShaderResourceView *noView = nullptr;
        m_context->CSSetShaderResources(5, 1, &noView);
        uav->Release();
        result->Release();
        view->Release();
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
