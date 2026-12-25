// Time of the calls a game's loop makes every frame, in microseconds: user_calls.exe OUT. "burst"
// repeats a call back to back, "paced" sleeps 4 ms before each, as a loop that waits for its next
// frame does. Built with i686-w64-mingw32-clang -std=c17 -O2 -s -o build/user-calls/user_calls.exe
// bench/user-calls/user_calls.c -lgdi32
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

#define BURST 4000
#define PACED 400

static HWND gWindow;
static HCURSOR gArrow;
static HCURSOR gHand;
static HANDLE gEvent;
static int gTurn;

static void empty(void) {
}
static void peekNothing(void) {
    MSG msg;
    PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE);
}
static void postAndPeek(void) {
    MSG msg;
    PostMessageA(gWindow, WM_USER, 0, 0);
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        DispatchMessageA(&msg);
    }
}
static void windowFromPoint(void) {
    POINT at = {200, 200};
    WindowFromPoint(at);
}
static void windowFromMovingPoint(void) {
    POINT at = {200 + (++gTurn & 63), 200};
    WindowFromPoint(at);
}
static void setSameCursor(void) {
    SetCursor(gArrow);
}
static void setOtherCursor(void) {
    SetCursor(++gTurn & 1 ? gHand : gArrow);
}
static void getCursorPos(void) {
    POINT at;
    GetCursorPos(&at);
}
static void getAsyncKeyState(void) {
    GetAsyncKeyState(VK_LEFT);
}
static void getForegroundWindow(void) {
    GetForegroundWindow();
}
static void getFocus(void) {
    GetFocus();
}
static void getClientRect(void) {
    RECT r;
    GetClientRect(gWindow, &r);
}
static void isIconic(void) {
    IsIconic(gWindow);
}
static void setEvent(void) {
    SetEvent(gEvent);
}
static void waitNow(void) {
    WaitForSingleObject(gEvent, 0);
}
static void sleepZero(void) {
    Sleep(0);
}
static void queryCounter(void) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
}

static const struct {
    const char* name;
    void (*call)(void);
} kCalls[] = {
    {"empty", empty},
    {"PeekMessage, nothing there", peekNothing},
    {"PostMessage, PeekMessage x2, DispatchMessage", postAndPeek},
    {"WindowFromPoint, same point", windowFromPoint},
    {"WindowFromPoint, moving point", windowFromMovingPoint},
    {"SetCursor, same cursor", setSameCursor},
    {"SetCursor, other cursor", setOtherCursor},
    {"GetCursorPos", getCursorPos},
    {"GetAsyncKeyState", getAsyncKeyState},
    {"GetForegroundWindow", getForegroundWindow},
    {"GetFocus", getFocus},
    {"GetClientRect", getClientRect},
    {"IsIconic", isIconic},
    {"SetEvent", setEvent},
    {"WaitForSingleObject, signalled", waitNow},
    {"Sleep(0)", sleepZero},
    {"QueryPerformanceCounter", queryCounter},
};

static double nowUs(void) {
    static LARGE_INTEGER frequency;
    LARGE_INTEGER t;
    if (!frequency.QuadPart) {
        QueryPerformanceFrequency(&frequency);
    }
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1e6 / (double)frequency.QuadPart;
}

static int ascending(const void* a, const void* b) {
    double x = *(const double*)a;
    double y = *(const double*)b;
    return (x > y) - (x < y);
}

int main(int argc, char** argv) {
    static double paced[PACED];
    FILE* out = argc > 1 ? fopen(argv[1], "w") : stdout;
    if (!out) {
        return 1;
    }
    WNDCLASSA class = {.lpfnWndProc = DefWindowProcA, .lpszClassName = "user-calls"};
    RegisterClassA(&class);
    gWindow = CreateWindowA("user-calls", "", WS_POPUP | WS_VISIBLE, 0, 0, 800, 600, NULL, NULL,
                            NULL, NULL);
    gArrow = LoadCursorA(NULL, IDC_ARROW);
    gHand = LoadCursorA(NULL, IDC_HAND);
    gEvent = CreateEventA(NULL, TRUE, TRUE, NULL);
    for (int i = 0; i < 50; ++i) { // what the window's creation leaves behind
        peekNothing();
        Sleep(10);
    }
    fprintf(out, "%-46s %10s %10s %10s\n", "us", "burst", "paced p50", "paced p90");
    for (unsigned c = 0; c < sizeof kCalls / sizeof *kCalls; ++c) {
        double start = nowUs();
        for (int i = 0; i < BURST; ++i) {
            kCalls[c].call();
        }
        double burst = (nowUs() - start) / BURST;
        for (int i = 0; i < PACED; ++i) {
            Sleep(4);
            start = nowUs();
            kCalls[c].call();
            paced[i] = nowUs() - start;
        }
        qsort(paced, PACED, sizeof *paced, ascending);
        fprintf(out, "%-46s %10.2f %10.2f %10.2f\n", kCalls[c].name, burst, paced[PACED / 2],
                paced[PACED * 9 / 10]);
        fflush(out);
    }
    fprintf(out, "done\n");
    return 0;
}
