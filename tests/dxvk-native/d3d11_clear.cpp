// Creates a D3D11 device through DXVK native on the device's Vulkan driver, clears a render
// target and reads one pixel back. Prints the result; DXVK logs why a device is refused.
#include <cstdio>

#include <d3d11.h>

int main()
{
    ID3D11Device *device = nullptr;
    ID3D11DeviceContext *context = nullptr;
    D3D_FEATURE_LEVEL level = {};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                   D3D11_SDK_VERSION, &device, &level, &context);
    std::printf("D3D11CreateDevice hr=0x%08x level=0x%x\n", unsigned(hr), unsigned(level));
    if (FAILED(hr)) {
        return 1;
    }

    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = 64;
    desc.Height = 64;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ID3D11Texture2D *target = nullptr;
    device->CreateTexture2D(&desc, nullptr, &target);

    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D *staging = nullptr;
    device->CreateTexture2D(&desc, nullptr, &staging);

    ID3D11RenderTargetView *rtv = nullptr;
    device->CreateRenderTargetView(target, nullptr, &rtv);
    const float color[4] = {1.0f, 0.5f, 0.25f, 1.0f};
    context->ClearRenderTargetView(rtv, color);
    context->CopyResource(staging, target);

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    hr = context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        std::printf("Map hr=0x%08x\n", unsigned(hr));
        return 1;
    }
    const unsigned pixel = *static_cast<const unsigned *>(mapped.pData);
    context->Unmap(staging, 0);
    std::printf("pixel 0x%08x (expected 0xff4080ff)\n", pixel);

    rtv->Release();
    staging->Release();
    target->Release();
    context->Release();
    device->Release();
    return pixel == 0xff4080ffu ? 0 : 1;
}
