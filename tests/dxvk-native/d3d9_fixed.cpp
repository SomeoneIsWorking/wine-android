// Draws with Direct3D 9's fixed-function pipeline through DXVK native, as 2D games of its time do:
// transformed vertices with diffuse and specular colours and one texture, alpha blended.
// Prints one PASS or FAIL line per check; exits nonzero on any failure.
#include <algorithm>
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

// One texture stage's operation: what it makes of texture, vertex colour and vertex alpha, each 0 to 1.
struct Operation {
    D3DTEXTUREOP op;
    const char* name;
    float (*result)(float texture, float colour, float alpha);
};

constexpr Operation kOperations[] = {
    {D3DTOP_SELECTARG1, "select the texture", [](float t, float, float) { return t; }},
    {D3DTOP_SELECTARG2, "select the colour", [](float, float c, float) { return c; }},
    {D3DTOP_MODULATE, "modulate", [](float t, float c, float) { return t * c; }},
    {D3DTOP_MODULATE2X, "modulate 2x", [](float t, float c, float) { return t * c * 2; }},
    {D3DTOP_MODULATE4X, "modulate 4x", [](float t, float c, float) { return t * c * 4; }},
    {D3DTOP_ADD, "add", [](float t, float c, float) { return t + c; }},
    {D3DTOP_ADDSIGNED, "add signed", [](float t, float c, float) { return t + c - 0.5f; }},
    {D3DTOP_ADDSIGNED2X, "add signed 2x", [](float t, float c, float) { return (t + c - 0.5f) * 2; }},
    {D3DTOP_SUBTRACT, "subtract", [](float t, float c, float) { return t - c; }},
    {D3DTOP_ADDSMOOTH, "add smooth", [](float t, float c, float) { return t + c - t * c; }},
    {D3DTOP_BLENDDIFFUSEALPHA, "blend by the vertex alpha",
     [](float t, float c, float a) { return t * a + c * (1 - a); }},
};

uint32_t expected(const Operation& operation, uint32_t texel, D3DCOLOR diffuse) {
    const float alpha = float(diffuse >> 24) / 255;
    uint32_t colour = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        const float value = operation.result(float((texel >> shift) & 0xff) / 255,
                                             float((diffuse >> shift) & 0xff) / 255, alpha);
        colour |= uint32_t(std::min(std::max(value, 0.0f), 1.0f) * 255 + 0.5f) << shift;
    }
    return colour;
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

    device->SetRenderState(D3DRS_SPECULARENABLE, FALSE);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    constexpr uint32_t kTexel = 0xff604020;
    constexpr D3DCOLOR kDiffuse = 0xc0808c50;
    texture->LockRect(0, &locked, nullptr, 0);
    *static_cast<uint32_t*>(locked.pBits) = kTexel;
    texture->UnlockRect(0);
    device->SetTexture(0, texture);
    for (const Operation& operation : kOperations) {
        device->SetTextureStageState(0, D3DTSS_COLOROP, operation.op);
        const uint32_t got = drawn(device, target, read, kDiffuse) & 0xffffff;
        const uint32_t wanted = expected(operation, kTexel, kDiffuse);
        if (!near(got, wanted)) {
            std::printf("got %06x, wanted %06x\n", got, wanted);
        }
        check(near(got, wanted), operation.name);
    }

    // Some devices have no Vulkan format with the channels of A4R4G4B4 in order
    IDirect3DTexture9* packed = nullptr;
    device->CreateTexture(1, 1, 1, 0, D3DFMT_A4R4G4B4, D3DPOOL_MANAGED, &packed, nullptr);
    check(packed != nullptr, "a 16-bit texture with alpha is made");
    if (packed != nullptr) {
        packed->LockRect(0, &locked, nullptr, 0);
        *static_cast<uint16_t*>(locked.pBits) = 0x369c;
        packed->UnlockRect(0);
        device->SetTexture(0, packed);
        device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        check(near(drawn(device, target, read, 0xffffffff), 0x6699cc), "its colour");
        device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE | D3DTA_ALPHAREPLICATE);
        check(near(drawn(device, target, read, 0xffffffff), 0x333333), "its alpha");
    }
    return failures == 0 ? 0 : 1;
}
