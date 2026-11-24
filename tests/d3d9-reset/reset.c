// Clears red, then at frame 120 Reset()s the device as Unity does at start, clearing green after.
// -DNO_RESIZE keeps the window, -DNO_RESET skips the reset, -DRESET_SMALL resets to 320x200,
// -DRESET_TO_CLIENT to the client area, -DDEPTH adds a D24S8 auto depth/stencil and clears it too,
// -DCHILD renders into a child window filling the top-level one, -DMSAA resets to a 4x multisampled
// back buffer and depth/stencil as Snakebird does.
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>

static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.lpszClassName = L"d3d9clear";
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowW(L"d3d9clear", L"d3d9clear", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                              100, 100, 640, 480, NULL, NULL, inst, NULL);

#ifdef CHILD
    HWND top = hwnd;
    RECT area;
    GetClientRect(top, &area);
    hwnd = CreateWindowW(L"d3d9clear", L"child", WS_CHILD | WS_VISIBLE, 0, 0, area.right, area.bottom, top, NULL,
                         inst, NULL);
#endif
    IDirect3D9 *d3d = Direct3DCreate9(D3D_SDK_VERSION);
    D3DPRESENT_PARAMETERS pp = {0};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_UNKNOWN;
    pp.hDeviceWindow = hwnd;
#ifdef DEPTH
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
#endif
    IDirect3DDevice9 *dev = NULL;
    HRESULT hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd,
                                         D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev);
    printf("CreateDevice %#lx\n", hr);
    fflush(stdout);
    if (FAILED(hr)) return 1;

    MSG msg;
    for (int frame = 0; frame < 3000; frame++) {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) return 0;
            DispatchMessageW(&msg);
        }
        if (frame == 120) {
#ifndef NO_RESIZE
#ifdef CHILD
            SetWindowPos(top, NULL, 0, 0, 1280, 800, SWP_NOMOVE | SWP_NOZORDER);
#endif
            SetWindowPos(hwnd, NULL, 0, 0, 1280, 800, SWP_NOMOVE | SWP_NOZORDER);
            printf("resized\n");
            fflush(stdout);
#endif
#ifndef NO_RESET
#if defined(RESET_TO_CLIENT)
            RECT client;
            GetClientRect(hwnd, &client);
            pp.BackBufferWidth = client.right;
            pp.BackBufferHeight = client.bottom;
#elif defined(RESET_SMALL)
            pp.BackBufferWidth = 320;
            pp.BackBufferHeight = 200;
#else
            pp.BackBufferWidth = 1280;
            pp.BackBufferHeight = 800;
#endif
            printf("reset to %ux%u\n", pp.BackBufferWidth, pp.BackBufferHeight);
            pp.BackBufferFormat = D3DFMT_X8R8G8B8;
#ifdef MSAA
            pp.MultiSampleType = D3DMULTISAMPLE_4_SAMPLES;
#endif
            hr = IDirect3DDevice9_Reset(dev, &pp);
            printf("Reset %#lx\n", hr);
            fflush(stdout);
#endif
        }
#ifdef DEPTH
        DWORD clear = D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
#else
        DWORD clear = D3DCLEAR_TARGET;
#endif
        IDirect3DDevice9_Clear(dev, 0, NULL, clear,
                               frame < 120 ? D3DCOLOR_XRGB(255, 0, 0) : D3DCOLOR_XRGB(0, 255, 0), 1.0f, 0);
        IDirect3DDevice9_BeginScene(dev);
        IDirect3DDevice9_EndScene(dev);
        hr = IDirect3DDevice9_Present(dev, NULL, NULL, NULL, NULL);
        if (frame % 60 == 0) { printf("frame %d present %#lx\n", frame, hr); fflush(stdout); }
        Sleep(16);
    }
    return 0;
}
