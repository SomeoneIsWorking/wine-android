// The screen a program sees against the display mode it is in, for each DPI awareness, on the
// desktop as it starts and in a mode the program sets. Writes the results to argv[1]; exit code 1 if any differ.
#define _WIN32_WINNT 0x0A00
#include <stdio.h>
#include <windows.h>

static int differing;

static void compare(FILE *out, const char *when) {
    static const struct {
        const char *name;
        DPI_AWARENESS_CONTEXT context;
    } kinds[] = {
        {"unaware", DPI_AWARENESS_CONTEXT_UNAWARE},
        {"system aware", DPI_AWARENESS_CONTEXT_SYSTEM_AWARE},
        {"monitor aware", DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE},
    };
    DEVMODEA mode = {.dmSize = sizeof(mode)};
    EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &mode);
    for (size_t i = 0; i < ARRAYSIZE(kinds); i++) {
        SetThreadDpiAwarenessContext(kinds[i].context);
        const int width = GetSystemMetrics(SM_CXSCREEN);
        const int height = GetSystemMetrics(SM_CYSCREEN);
        const BOOL same = width == (int)mode.dmPelsWidth && height == (int)mode.dmPelsHeight;
        differing += !same;
        fprintf(out, "%s, %s: screen %dx%d, mode %lux%lu, dpi %u: %s\n", when, kinds[i].name, width, height,
                mode.dmPelsWidth, mode.dmPelsHeight, GetDpiForSystem(), same ? "same" : "DIFFERENT");
    }
}

int main(int argc, char **argv) {
    if (argc != 2) {
        return 2;
    }
    FILE *out = fopen(argv[1], "w");
    if (!out) {
        return 3;
    }
    compare(out, "at start");
    DEVMODEA mode = {.dmSize = sizeof(mode), .dmFields = DM_PELSWIDTH | DM_PELSHEIGHT,
                     .dmPelsWidth = 800, .dmPelsHeight = 600};
    const LONG changed = ChangeDisplaySettingsA(&mode, CDS_FULLSCREEN);
    fprintf(out, "ChangeDisplaySettings 800x600: %ld\n", changed);
    compare(out, "in 800x600");
    ChangeDisplaySettingsA(NULL, 0);
    fprintf(out, "%s\n", differing ? "FAILED" : "all the same");
    fclose(out);
    return differing != 0;
}
