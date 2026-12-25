// A full-screen Direct3D 9 window that shows colour 0x604020 for 12 seconds. Windows never shows a window's
// alpha, so the screen has to have that colour whatever alpha the frame ends with.
// screen_alpha.exe RESULT CASE: clear (cleared with alpha 0), draw (a texture drawn with alpha writes off, as
// Bink movies are), or opaque (cleared with alpha 1).
#include <cstdio>
#include <string>

#include <d3d9.h>
#include <windows.h>

namespace {

struct Vertex {
    float x, y, z, rhw;
    D3DCOLOR diffuse;
    float u, v;
};
constexpr DWORD kFormat = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1;
constexpr DWORD kShownMs = 12000;

IDirect3DTexture9* movieTexture(IDirect3DDevice9* device)
{
    IDirect3DTexture9* texture = nullptr;
    D3DLOCKED_RECT locked = {};
    if (FAILED(device->CreateTexture(4, 4, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &texture, nullptr)) ||
        FAILED(texture->LockRect(0, &locked, nullptr, D3DLOCK_DISCARD))) {
        return nullptr;
    }
    for (int y = 0; y < 4; y++) {
        auto* row = reinterpret_cast<DWORD*>(static_cast<BYTE*>(locked.pBits) + y * locked.Pitch);
        for (int x = 0; x < 4; x++) {
            row[x] = 0xff604020;
        }
    }
    texture->UnlockRect(0);
    return texture;
}

int show(const std::string& what)
{
    const int width = GetSystemMetrics(SM_CXSCREEN);
    const int height = GetSystemMetrics(SM_CYSCREEN);
    WNDCLASSA windowClass = {};
    windowClass.lpfnWndProc = DefWindowProcA;
    windowClass.hInstance = GetModuleHandleA(nullptr);
    windowClass.lpszClassName = "screen_alpha";
    RegisterClassA(&windowClass);
    HWND window = CreateWindowA("screen_alpha", "screen_alpha", WS_POPUP | WS_VISIBLE, 0, 0, width, height, nullptr,
                                nullptr, windowClass.hInstance, nullptr);
    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    D3DPRESENT_PARAMETERS present = {};
    present.BackBufferWidth = UINT(width);
    present.BackBufferHeight = UINT(height);
    present.BackBufferFormat = D3DFMT_A8R8G8B8;
    present.BackBufferCount = 2;
    present.SwapEffect = D3DSWAPEFFECT_DISCARD;
    present.hDeviceWindow = window;
    present.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
    IDirect3DDevice9* device = nullptr;
    if (!d3d || FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING, &present,
                                         &device))) {
        return 1;
    }
    IDirect3DTexture9* texture = movieTexture(device);
    if (!texture) {
        return 1;
    }
    const float w = float(width);
    const float h = float(height);
    const Vertex quad[4] = {{0, 0, 0, 1, 0xffffffff, 0, 0},
                            {w, 0, 0, 1, 0xffffffff, 1, 0},
                            {0, h, 0, 1, 0xffffffff, 0, 1},
                            {w, h, 0, 1, 0xffffffff, 1, 1}};
    device->SetFVF(kFormat);
    device->SetTexture(0, texture);
    device->SetRenderState(D3DRS_ZENABLE, FALSE);
    device->SetRenderState(D3DRS_LIGHTING, FALSE);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, 7);
    const D3DCOLOR clear = what == "clear" ? 0x00604020 : what == "opaque" ? 0xff604020 : 0;
    const DWORD end = GetTickCount() + kShownMs;
    while (int(end - GetTickCount()) > 0) {
        MSG message;
        while (PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageA(&message);
        }
        device->Clear(0, nullptr, D3DCLEAR_TARGET, clear, 1.0f, 0);
        device->BeginScene();
        if (what == "draw") {
            device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Vertex));
        }
        device->EndScene();
        device->Present(nullptr, nullptr, nullptr, nullptr);
    }
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    const int result = show(argc > 2 ? argv[2] : "draw");
    if (FILE* file = std::fopen(argc > 1 ? argv[1] : "C:\\logs\\screen-alpha.txt", "w")) {
        std::fputs(result ? "FAIL: no device\n" : "shown\n", file);
        std::fclose(file);
    }
    return result;
}
