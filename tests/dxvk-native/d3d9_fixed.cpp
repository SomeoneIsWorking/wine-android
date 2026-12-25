// Draws with Direct3D 9's fixed-function pipeline through DXVK native, as 2D games of its time do:
// transformed vertices with diffuse and specular colours and one texture, alpha blended.
// Prints one PASS or FAIL line per check; exits nonzero on any failure.
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include <d3d9.h>

namespace {

constexpr UINT kSize = 64;

struct Vertex {
    float x, y, z, rhw;
    D3DCOLOR diffuse, specular;
    float u, v;
};
constexpr DWORD kFormat = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    failures += ok ? 0 : 1;
}

bool near(uint32_t got, uint32_t wanted) {
    for (int shift = 0; shift < 24; shift += 8) {
        if (std::abs(int((got >> shift) & 0xff) - int((wanted >> shift) & 0xff)) > 2) {
            return false;
        }
    }
    return true;
}

uint32_t drawn(IDirect3DDevice9* device, IDirect3DSurface9* target, IDirect3DSurface9* read,
               D3DCOLOR diffuse) {
    const float s = float(kSize);
    const Vertex quad[4] = {{0, 0, 0, 1, diffuse, 0, 0, 0},
                            {s, 0, 0, 1, diffuse, 0, 1, 0},
                            {0, s, 0, 1, diffuse, 0, 0, 1},
                            {s, s, 0, 1, diffuse, 0, 1, 1}};
    device->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff0000ff, 1.0f, 0);
    device->BeginScene();
    device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Vertex));
    device->EndScene();
    D3DLOCKED_RECT locked = {};
    if (FAILED(device->GetRenderTargetData(target, read)) ||
        FAILED(read->LockRect(&locked, nullptr, D3DLOCK_READONLY))) {
        return 0;
    }
    const auto* row = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(locked.pBits) +
                                                       (kSize / 2) * locked.Pitch);
    const uint32_t texel = row[kSize / 2];
    read->UnlockRect();
    return texel;
}

} // namespace

int main() {
    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (d3d == nullptr) {
        std::puts("FAIL: no Direct3D 9");
        return 1;
    }
    int window = 0;
    D3DPRESENT_PARAMETERS present = {};
    present.BackBufferWidth = kSize;
    present.BackBufferHeight = kSize;
    present.BackBufferFormat = D3DFMT_X8R8G8B8;
    present.SwapEffect = D3DSWAPEFFECT_DISCARD;
    present.hDeviceWindow = reinterpret_cast<HWND>(&window);
    present.Windowed = TRUE;
    IDirect3DDevice9* device = nullptr;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, present.hDeviceWindow,
                                 D3DCREATE_HARDWARE_VERTEXPROCESSING, &present, &device))) {
        std::puts("FAIL: no device");
        return 1;
    }
    IDirect3DSurface9* target = nullptr;
    IDirect3DSurface9* read = nullptr;
    IDirect3DTexture9* texture = nullptr;
    device->CreateRenderTarget(kSize, kSize, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, nullptr);
    device->CreateOffscreenPlainSurface(kSize, kSize, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &read, nullptr);
    device->CreateTexture(1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr);
    D3DLOCKED_RECT locked = {};
    texture->LockRect(0, &locked, nullptr, 0);
    *static_cast<uint32_t*>(locked.pBits) = 0xffff8000;
    texture->UnlockRect(0);
    device->SetRenderTarget(0, target);
    device->SetFVF(kFormat);
    device->SetTexture(0, texture);
    device->SetRenderState(D3DRS_ZENABLE, FALSE);
    device->SetRenderState(D3DRS_LIGHTING, FALSE);
    device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);

    check(near(drawn(device, target, read, 0xffffffff), 0xffff8000), "a texture");
    check(near(drawn(device, target, read, 0xff80ff80), 0xff808000 & 0xffffff00), "a texture times the vertex colour");
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    check(near(drawn(device, target, read, 0x80ffffff), 0xff80407f), "a texture blended by half");
    device->SetRenderState(D3DRS_SPECULARENABLE, TRUE);
    check(near(drawn(device, target, read, 0xffffffff), 0xffff8000), "specular colour added");
    device->SetTexture(0, nullptr);
    check(near(drawn(device, target, read, 0xff204060), 0xff204060), "no texture");
    return failures == 0 ? 0 : 1;
}
