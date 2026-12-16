// Two writes into an RWX page the program runs code from, as packer stubs do, checked under the
// emulator's write tracking: VirtualProtect storing its old protection there, and a backwards
// rep stosb (std) that writes into its own page. Writes the results to argv[1].
#include <stdio.h>
#include <string.h>
#include <windows.h>

// push edi; std; mov al, 0xAA; mov ecx, 4; mov edi, [esp+8]; rep stosb; cld; pop edi; ret
static const unsigned char kFillBackwards[] = {0x57, 0xFD, 0xB0, 0xAA, 0xB9, 0x04, 0x00, 0x00, 0x00,
                                               0x8B, 0x7C, 0x24, 0x08, 0xF3, 0xAA, 0xFC, 0x5F, 0xC3};

int main(int argc, char **argv) {
    if (argc != 2) {
        return 2;
    }
    FILE *out = fopen(argv[1], "w");
    if (!out) {
        return 3;
    }
    unsigned char *page = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    unsigned char *data = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!page || !data) {
        fprintf(out, "VirtualAlloc failed: %lu\n", GetLastError());
        fclose(out);
        return 1;
    }

    memcpy(page, kFillBackwards, sizeof(kFillBackwards));
    unsigned char *target = page + 0x800;
    ((void(__cdecl *)(unsigned char *))page)(target + 3);
    DWORD *old = (DWORD *)(page + 0x100);
    BOOL protect = VirtualProtect(data, 1, PAGE_READONLY, old);
    fprintf(out, "VirtualProtect %s: error %lu, old 0x%lx\n", protect ? "succeeded" : "failed",
            protect ? 0 : GetLastError(), *old);

    // Runs again with the page holding compiled code, so the fill faults on the tracked page.
    memset(target - 4, 0, 12);
    ((void(__cdecl *)(unsigned char *))page)(target + 3);
    const BOOL backwards = target[0] == 0xAA && target[3] == 0xAA && target[4] == 0 && target[-1] == 0;
    fprintf(out, "rep stosb with DF set %s: %02x %02x %02x %02x | %02x %02x %02x %02x\n",
            backwards ? "filled backwards" : "filled the wrong bytes", target[0], target[1], target[2],
            target[3], target[4], target[5], target[6], target[7]);
    fclose(out);
    return protect && backwards ? 0 : 1;
}
