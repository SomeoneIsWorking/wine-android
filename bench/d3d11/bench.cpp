// A fixed D3D11 scene drawn for a fixed number of frames with no input: thousands of textured
// sprites a frame, each with its own constant buffer update, texture and blend switches, one
// texture upload a frame, and a filter pass from an offscreen target into the back buffer.
// Writes frame-time percentiles to the result file (first argument, default C:\logs\d3d11_bench.txt),
// and creates <result>.measuring when the measured frames start. --hidden keeps the window unmapped.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include "bench_shaders.h"

namespace bench {

using Microsoft::WRL::ComPtr;

inline constexpr UINT Width = 1280;
inline constexpr UINT Height = 720;
inline constexpr UINT TextureSize = 256;
inline constexpr UINT TextureCount = 64;
inline constexpr UINT DrawsPerFrame = 2000;
inline constexpr UINT DrawsPerBlendSwitch = 250;
inline constexpr UINT WarmupFrames = 60;
inline constexpr UINT MeasuredFrames = 1800;

struct SpriteConstants {
    float rect[4];
    float tint[4];
};

class Scene {
public:
    bool create(HWND window)
    {
        DXGI_SWAP_CHAIN_DESC desc = {};
        desc.BufferDesc.Width = Width;
        desc.BufferDesc.Height = Height;
        desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.OutputWindow = window;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                                   D3D11_SDK_VERSION, &desc, &m_swapChain, &m_device, nullptr,
                                                   &m_context);
        if (FAILED(hr)) {
            std::fprintf(stderr, "D3D11CreateDeviceAndSwapChain failed: 0x%08lx\n", hr);
            return false;
        }

        ComPtr<ID3D11Texture2D> backBuffer;
        m_swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
        m_device->CreateRenderTargetView(backBuffer.Get(), nullptr, &m_backBufferRtv);

        D3D11_TEXTURE2D_DESC target = {};
        target.Width = Width;
        target.Height = Height;
        target.MipLevels = 1;
        target.ArraySize = 1;
        target.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        target.SampleDesc.Count = 1;
        target.Usage = D3D11_USAGE_DEFAULT;
        target.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        m_device->CreateTexture2D(&target, nullptr, &m_scene);
        m_device->CreateRenderTargetView(m_scene.Get(), nullptr, &m_sceneRtv);
        m_device->CreateShaderResourceView(m_scene.Get(), nullptr, &m_sceneSrv);

        m_pixels.resize(TextureSize * TextureSize);
        for (UINT i = 0; i < TextureCount; i++) {
            fillPattern(i);
            D3D11_TEXTURE2D_DESC texture = target;
            texture.Width = TextureSize;
            texture.Height = TextureSize;
            texture.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            const D3D11_SUBRESOURCE_DATA data = {m_pixels.data(), TextureSize * 4, 0};
            m_device->CreateTexture2D(&texture, &data, &m_textures[i]);
            m_device->CreateShaderResourceView(m_textures[i].Get(), nullptr, &m_textureSrvs[i]);
        }

        D3D11_BUFFER_DESC constants = {};
        constants.ByteWidth = sizeof(SpriteConstants);
        constants.Usage = D3D11_USAGE_DYNAMIC;
        constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        constants.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        m_device->CreateBuffer(&constants, nullptr, &m_constants);

        m_device->CreateVertexShader(vs_sprite, sizeof(vs_sprite), nullptr, &m_vsSprite);
        m_device->CreatePixelShader(ps_sprite, sizeof(ps_sprite), nullptr, &m_psSprite);
        m_device->CreateVertexShader(vs_screen, sizeof(vs_screen), nullptr, &m_vsScreen);
        m_device->CreatePixelShader(ps_screen, sizeof(ps_screen), nullptr, &m_psScreen);

        D3D11_SAMPLER_DESC sampler = {};
        sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.MaxLOD = D3D11_FLOAT32_MAX;
        m_device->CreateSamplerState(&sampler, &m_sampler);

        D3D11_BLEND_DESC blend = {};
        blend.RenderTarget[0].BlendEnable = TRUE;
        blend.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
        blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        m_device->CreateBlendState(&blend, &m_alphaBlend);
        blend.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
        m_device->CreateBlendState(&blend, &m_additiveBlend);

        return m_backBufferRtv && m_sceneSrv && m_constants && m_vsSprite && m_psSprite && m_vsScreen &&
               m_psScreen && m_sampler && m_alphaBlend && m_additiveBlend;
    }

    void drawFrame(UINT frame)
    {
        // One texture upload a frame
        fillPattern(frame);
        m_context->UpdateSubresource(m_textures[frame % TextureCount].Get(), 0, nullptr, m_pixels.data(),
                                     TextureSize * 4, 0);

        const float clear[4] = {0.05f, 0.05f, 0.1f, 1.0f};
        m_context->ClearRenderTargetView(m_sceneRtv.Get(), clear);
        m_context->OMSetRenderTargets(1, m_sceneRtv.GetAddressOf(), nullptr);
        const D3D11_VIEWPORT viewport = {0.0f, 0.0f, float(Width), float(Height), 0.0f, 1.0f};
        m_context->RSSetViewports(1, &viewport);
        m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        m_context->VSSetShader(m_vsSprite.Get(), nullptr, 0);
        m_context->PSSetShader(m_psSprite.Get(), nullptr, 0);
        m_context->VSSetConstantBuffers(0, 1, m_constants.GetAddressOf());
        m_context->PSSetConstantBuffers(0, 1, m_constants.GetAddressOf());
        m_context->PSSetSamplers(0, 1, m_sampler.GetAddressOf());

        for (UINT i = 0; i < DrawsPerFrame; i++) {
            if (i % DrawsPerBlendSwitch == 0) {
                auto *state = (i / DrawsPerBlendSwitch) % 2 ? m_additiveBlend.Get() : m_alphaBlend.Get();
                m_context->OMSetBlendState(state, nullptr, 0xffffffffu);
            }
            m_context->PSSetShaderResources(0, 1, m_textureSrvs[(i * 7 + frame) % TextureCount].GetAddressOf());
            writeSprite(i, frame);
            m_context->Draw(4, 0);
        }

        m_context->OMSetBlendState(nullptr, nullptr, 0xffffffffu);
        m_context->OMSetRenderTargets(1, m_backBufferRtv.GetAddressOf(), nullptr);
        m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_context->VSSetShader(m_vsScreen.Get(), nullptr, 0);
        m_context->PSSetShader(m_psScreen.Get(), nullptr, 0);
        m_context->PSSetShaderResources(0, 1, m_sceneSrv.GetAddressOf());
        m_context->Draw(3, 0);
        ID3D11ShaderResourceView *noView = nullptr;
        m_context->PSSetShaderResources(0, 1, &noView);

        m_swapChain->Present(0, 0);
    }

private:
    void fillPattern(UINT seed)
    {
        for (UINT y = 0; y < TextureSize; y++) {
            for (UINT x = 0; x < TextureSize; x++) {
                const uint32_t r = (x + seed * 13) & 0xff;
                const uint32_t g = (y + seed * 29) & 0xff;
                const uint32_t b = ((x ^ y) + seed * 7) & 0xff;
                const uint32_t a = 128 + ((x * y + seed) & 0x7f);
                m_pixels[y * TextureSize + x] = r | (g << 8) | (b << 16) | (a << 24);
            }
        }
    }

    void writeSprite(UINT i, UINT frame)
    {
        // Positions move with the frame index only, so every run draws the same frames
        const float column = float((i * 37 + frame * 3) % 100) / 50.0f - 1.0f;
        const float row = float((i * 53 + frame) % 100) / 50.0f - 1.0f;
        const float size = 0.05f + float(i % 8) * 0.02f;
        SpriteConstants constants = {{column, row, size, size},
                                     {float(i % 3) * 0.5f, float(i % 5) * 0.25f, 1.0f, 0.6f}};
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        m_context->Map(m_constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
        std::memcpy(mapped.pData, &constants, sizeof(constants));
        m_context->Unmap(m_constants.Get(), 0);
    }

    ComPtr<ID3D11Device> m_device;
    ComPtr<ID3D11DeviceContext> m_context;
    ComPtr<IDXGISwapChain> m_swapChain;
    ComPtr<ID3D11RenderTargetView> m_backBufferRtv;
    ComPtr<ID3D11Texture2D> m_scene;
    ComPtr<ID3D11RenderTargetView> m_sceneRtv;
    ComPtr<ID3D11ShaderResourceView> m_sceneSrv;
    ComPtr<ID3D11Texture2D> m_textures[TextureCount];
    ComPtr<ID3D11ShaderResourceView> m_textureSrvs[TextureCount];
    ComPtr<ID3D11Buffer> m_constants;
    ComPtr<ID3D11VertexShader> m_vsSprite;
    ComPtr<ID3D11PixelShader> m_psSprite;
    ComPtr<ID3D11VertexShader> m_vsScreen;
    ComPtr<ID3D11PixelShader> m_psScreen;
    ComPtr<ID3D11SamplerState> m_sampler;
    ComPtr<ID3D11BlendState> m_alphaBlend;
    ComPtr<ID3D11BlendState> m_additiveBlend;
    std::vector<uint32_t> m_pixels;
};

class Timer {
public:
    Timer()
    {
        QueryPerformanceFrequency(&m_frequency);
        QueryPerformanceCounter(&m_last);
    }

    double lapMs()
    {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        const double ms = double(now.QuadPart - m_last.QuadPart) * 1000.0 / double(m_frequency.QuadPart);
        m_last = now;
        return ms;
    }

private:
    LARGE_INTEGER m_frequency;
    LARGE_INTEGER m_last;
};

class Report {
public:
    explicit Report(std::vector<double> frameMs) : m_frameMs(std::move(frameMs))
    {
        std::sort(m_frameMs.begin(), m_frameMs.end());
    }

    bool write(const char *path) const
    {
        FILE *file = std::fopen(path, "w");
        if (!file) {
            std::fprintf(stderr, "cannot write %s\n", path);
            return false;
        }
        double total = 0.0;
        for (double ms : m_frameMs) {
            total += ms;
        }
        std::fprintf(file, "frames %zu\ndraws_per_frame %u\n", m_frameMs.size(), DrawsPerFrame);
        std::fprintf(file, "p50_ms %.3f\np95_ms %.3f\np99_ms %.3f\nworst_ms %.3f\n", percentile(0.50),
                     percentile(0.95), percentile(0.99), m_frameMs.back());
        std::fprintf(file, "mean_fps %.2f\n", double(m_frameMs.size()) * 1000.0 / total);
        std::fclose(file);
        return true;
    }

private:
    double percentile(double fraction) const
    {
        const size_t index = size_t(fraction * double(m_frameMs.size() - 1) + 0.5);
        return m_frameMs[index];
    }

    std::vector<double> m_frameMs;
};

class Window {
public:
    explicit Window(bool visible)
    {
        WNDCLASSA windowClass = {};
        windowClass.lpfnWndProc = DefWindowProcA;
        windowClass.hInstance = GetModuleHandleA(nullptr);
        windowClass.lpszClassName = "d3d11_bench";
        RegisterClassA(&windowClass);
        RECT rect = {0, 0, LONG(Width), LONG(Height)};
        AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
        m_window = CreateWindowA("d3d11_bench", "d3d11_bench", WS_OVERLAPPEDWINDOW | (visible ? WS_VISIBLE : 0), 0, 0,
                                 rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr,
                                 windowClass.hInstance, nullptr);
    }

    ~Window()
    {
        DestroyWindow(m_window);
    }

    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;

    HWND handle() const
    {
        return m_window;
    }

    void pump() const
    {
        MSG message;
        while (PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageA(&message);
        }
    }

private:
    HWND m_window = nullptr;
};

} // namespace bench

int main(int argc, char **argv)
{
    const char *resultPath = "C:\\logs\\d3d11_bench.txt";
    bool visible = true;
    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "--hidden") == 0) {
            visible = false;
        } else {
            resultPath = argv[i];
        }
    }
    bench::Window window(visible);
    bench::Scene scene;
    if (!window.handle() || !scene.create(window.handle())) {
        return 1;
    }
    for (UINT frame = 0; frame < bench::WarmupFrames; frame++) {
        window.pump();
        scene.drawFrame(frame);
    }
    const std::string marker = std::string(resultPath) + ".measuring";
    if (FILE *file = std::fopen(marker.c_str(), "w")) {
        std::fclose(file);
    }
    std::vector<double> frameMs;
    frameMs.reserve(bench::MeasuredFrames);
    bench::Timer timer;
    for (UINT frame = 0; frame < bench::MeasuredFrames; frame++) {
        window.pump();
        scene.drawFrame(bench::WarmupFrames + frame);
        frameMs.push_back(timer.lapMs());
    }
    return bench::Report(std::move(frameMs)).write(resultPath) ? 0 : 1;
}
