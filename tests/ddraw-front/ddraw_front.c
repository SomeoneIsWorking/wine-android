// Windowed DirectDraw drawing to the primary surface, as PopCap games do: an image with a red left
// half from a colour fill and a blue right half written through a lock, blitted to the primary
// every 50 ms. The window shows them only when the
// renderer displays front-buffer writes. The primary is read back after the blits to tell the
// front buffer's contents apart from what the window shows; the last line is PASS or FAIL.
#define COBJMACROS
#include <ddraw.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

enum { kWidth = 320, kHeight = 240, kFrames = 200 };

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    return DefWindowProcA(window, message, wparam, lparam);
}

static DWORD read_pixel(IDirectDrawSurface7 *surface, LONG x, LONG y) {
    DDSURFACEDESC2 locked = {.dwSize = sizeof(locked)};
    if (FAILED(IDirectDrawSurface7_Lock(surface, NULL, &locked, DDLOCK_READONLY | DDLOCK_WAIT, NULL))) {
        return 0xdeadbeef;
    }
    DWORD bytes = locked.ddpfPixelFormat.dwRGBBitCount / 8;
    const BYTE *row = (const BYTE *)locked.lpSurface + y * locked.lPitch + x * bytes;
    DWORD pixel = 0;
    memcpy(&pixel, row, bytes);
    IDirectDrawSurface7_Unlock(surface, NULL);
    return pixel;
}

static HRESULT write_rect(IDirectDrawSurface7 *surface, RECT *rect, DWORD colour) {
    DDSURFACEDESC2 locked = {.dwSize = sizeof(locked)};
    HRESULT hr = IDirectDrawSurface7_Lock(surface, rect, &locked, DDLOCK_WRITEONLY | DDLOCK_WAIT, NULL);
    if (FAILED(hr)) {
        return hr;
    }
    DWORD bytes = locked.ddpfPixelFormat.dwRGBBitCount / 8;
    for (LONG y = 0; y < rect->bottom - rect->top; ++y) {
        BYTE *row = (BYTE *)locked.lpSurface + y * locked.lPitch;
        for (LONG x = 0; x < rect->right - rect->left; ++x) {
            memcpy(row + x * bytes, &colour, bytes);
        }
    }
    return IDirectDrawSurface7_Unlock(surface, rect);
}

static HRESULT fill(IDirectDrawSurface7 *surface, RECT *rect, DWORD colour) {
    DDBLTFX fx = {.dwSize = sizeof(fx), .dwFillColor = colour};
    return IDirectDrawSurface7_Blt(surface, rect, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
}

int main(int argc, char **argv) {
    FILE *out = argc > 1 ? fopen(argv[1], "w") : stdout;
    if (!out) {
        return 3;
    }
    WNDCLASSA window_class = {.lpfnWndProc = window_proc, .lpszClassName = "ddraw_front"};
    RegisterClassA(&window_class);
    RECT frame = {0, 0, kWidth, kHeight};
    AdjustWindowRect(&frame, WS_OVERLAPPEDWINDOW, FALSE);
    HWND window = CreateWindowA("ddraw_front", "ddraw_front", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0,
                                frame.right - frame.left, frame.bottom - frame.top, NULL, NULL, NULL, NULL);

    IDirectDraw7 *ddraw;
    HRESULT hr = DirectDrawCreateEx(NULL, (void **)&ddraw, &IID_IDirectDraw7, NULL);
    if (FAILED(hr)) {
        fprintf(out, "DirectDrawCreateEx failed: %#lx\n", hr);
        return 1;
    }
    hr = IDirectDraw7_SetCooperativeLevel(ddraw, window, DDSCL_NORMAL);
    fprintf(out, "SetCooperativeLevel: %#lx\n", hr);

    DDSURFACEDESC2 desc = {.dwSize = sizeof(desc), .dwFlags = DDSD_CAPS};
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    IDirectDrawSurface7 *primary;
    hr = IDirectDraw7_CreateSurface(ddraw, &desc, &primary, NULL);
    if (FAILED(hr)) {
        fprintf(out, "primary surface failed: %#lx\n", hr);
        return 1;
    }
    IDirectDrawClipper *clipper;
    IDirectDraw7_CreateClipper(ddraw, 0, &clipper, NULL);
    IDirectDrawClipper_SetHWnd(clipper, 0, window);
    IDirectDrawSurface7_SetClipper(primary, clipper);

    DDSURFACEDESC2 primary_desc = {.dwSize = sizeof(primary_desc)};
    IDirectDrawSurface7_GetSurfaceDesc(primary, &primary_desc);
    DWORD red = primary_desc.ddpfPixelFormat.dwRBitMask;
    DWORD blue = primary_desc.ddpfPixelFormat.dwBBitMask;
    DWORD rgb = red | primary_desc.ddpfPixelFormat.dwGBitMask | blue;

    desc = (DDSURFACEDESC2){.dwSize = sizeof(desc), .dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT};
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN;
    desc.dwWidth = kWidth;
    desc.dwHeight = kHeight;
    IDirectDrawSurface7 *image;
    hr = IDirectDraw7_CreateSurface(ddraw, &desc, &image, NULL);
    if (FAILED(hr)) {
        fprintf(out, "offscreen surface failed: %#lx\n", hr);
        return 1;
    }
    RECT left = {0, 0, kWidth / 2, kHeight};
    RECT right = {kWidth / 2, 0, kWidth, kHeight};
    fprintf(out, "fill %#lx, write %#lx\n", fill(image, &left, red), write_rect(image, &right, blue));
    DWORD image_left = read_pixel(image, kWidth / 4, kHeight / 2);
    DWORD image_right = read_pixel(image, kWidth - kWidth / 4, kHeight / 2);
    fprintf(out, "image reads %#lx at the left half, %#lx at the right half\n", image_left, image_right);

    HRESULT first_error = DD_OK;
    for (int i = 0; i < kFrames; ++i) {
        MSG message;
        while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE)) {
            DispatchMessageA(&message);
        }
        RECT client;
        GetClientRect(window, &client);
        MapWindowPoints(window, NULL, (POINT *)&client, 2);
        hr = IDirectDrawSurface7_Blt(primary, &client, image, NULL, DDBLT_WAIT, NULL);
        if (FAILED(hr) && first_error == DD_OK) {
            first_error = hr;
        }
        Sleep(50);
    }
    fprintf(out, "%d blits to the primary, first error %#lx\n", kFrames, first_error);
    RECT client;
    GetClientRect(window, &client);
    MapWindowPoints(window, NULL, (POINT *)&client, 2);
    LONG middle = (client.top + client.bottom) / 2;
    DWORD primary_left = read_pixel(primary, client.left + kWidth / 4, middle);
    DWORD primary_right = read_pixel(primary, client.right - kWidth / 4, middle);
    fprintf(out, "primary reads %#lx at the left half (red %#lx), %#lx at the right half (blue %#lx)\n",
            primary_left, red, primary_right, blue);
    int pass = first_error == DD_OK && (image_left & rgb) == red && (image_right & rgb) == blue &&
               (primary_left & rgb) == red && (primary_right & rgb) == blue;
    fprintf(out, "%s\n", pass ? "PASS" : "FAIL");
    fclose(out);
    return pass ? 0 : 1;
}
