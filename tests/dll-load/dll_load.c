// Loads a DLL and looks up one export: proves a packed DLL's own loader stub runs under Wine + FEX.
#include <stdio.h>
#include <windows.h>

int main(int argc, char **argv) {
    if (argc != 4) {
        return 2;
    }
    FILE *out = fopen(argv[3], "w");
    if (!out) {
        return 3;
    }
    HMODULE module = LoadLibraryA(argv[1]);
    if (!module) {
        fprintf(out, "LoadLibrary %s failed: %lu\n", argv[1], GetLastError());
        fclose(out);
        return 1;
    }
    FARPROC proc = GetProcAddress(module, argv[2]);
    fprintf(out, "loaded %s at %p, %s at %p\n", argv[1], (void *)module, argv[2], (void *)proc);
    fclose(out);
    return proc ? 0 : 1;
}
