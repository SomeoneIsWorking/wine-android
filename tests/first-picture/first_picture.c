/* A window of one colour for 4 s, then text in it for 4 s; no window for 3 s; a dialog that waits. A host that shows
 * a loading page until a program has drawn keeps it for the first 4 s and brings it back for the 3 s between. */
#include <windows.h>

static BOOL drawn;

static LRESULT CALLBACK window_proc( HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam )
{
    if (message == WM_PAINT)
    {
        PAINTSTRUCT paint;
        HDC hdc = BeginPaint( hwnd, &paint );
        if (drawn) TextOutA( hdc, 300, 300, "The first picture", 17 );
        EndPaint( hwnd, &paint );
        return 0;
    }
    return DefWindowProcA( hwnd, message, wparam, lparam );
}

static void run_for( DWORD milliseconds )
{
    DWORD end = GetTickCount() + milliseconds;
    MSG msg;
    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageA( &msg, 0, 0, 0, PM_REMOVE )) DispatchMessageA( &msg );
        Sleep( 10 );
    }
}

int WINAPI WinMain( HINSTANCE instance, HINSTANCE previous, char *command, int show )
{
    WNDCLASSA class = { .lpfnWndProc = window_proc, .hInstance = instance, .lpszClassName = "first picture",
                        .hbrBackground = GetStockObject( WHITE_BRUSH ), .hCursor = LoadCursorA( 0, (char *)IDC_ARROW ) };
    HWND hwnd;

    RegisterClassA( &class );
    hwnd = CreateWindowA( "first picture", "First picture", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 1000, 800, 0, 0, instance, 0 );
    run_for( 4000 );
    drawn = TRUE;
    InvalidateRect( hwnd, NULL, TRUE );
    run_for( 4000 );
    DestroyWindow( hwnd );
    run_for( 3000 );
    MessageBoxA( 0, "This waits for the player.", "First picture", MB_OK );
    return 0;
}
