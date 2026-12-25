// Decodes a movie with a game's own binkw32.dll and prints each frame's sum and darkest, mean and
// lightest pixel, so that one machine's decoder can be held against another's: bink_frames.exe DLL
// MOVIE OUT [FRAMES]. 32-bit x86: $LLVM_MINGW/i686-w64-mingw32-clang -std=c17 -O2 -s. The DLL and
// the movie are the player's own.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

struct bink {
    uint32_t width, height, frames, frame;
};

typedef struct bink*(WINAPI* bink_open)(const char*, uint32_t);
typedef int32_t(WINAPI* bink_step)(struct bink*);
typedef int32_t(WINAPI* bink_copy)(struct bink*, void*, int32_t, uint32_t, uint32_t, uint32_t,
                                   uint32_t);
typedef void(WINAPI* bink_sound)(uint32_t, const uint32_t*);

int main(int argc, char** argv) {
    FILE* out = argc > 3 ? fopen(argv[3], "w") : NULL;
    if (!out) {
        return 2;
    }
    const uint32_t count = argc > 4 ? (uint32_t)atoi(argv[4]) : 40;
    HMODULE dll = LoadLibraryA(argv[1]);
    if (!dll) {
        fprintf(out, "cannot load %s: %lu\n", argv[1], GetLastError());
        return 1;
    }
    bink_open open = (bink_open)(void*)GetProcAddress(dll, "_BinkOpen@8");
    bink_step decode = (bink_step)(void*)GetProcAddress(dll, "_BinkDoFrame@4");
    bink_step next = (bink_step)(void*)GetProcAddress(dll, "_BinkNextFrame@4");
    bink_copy copy = (bink_copy)(void*)GetProcAddress(dll, "_BinkCopyToBuffer@28");
    bink_sound sound = (bink_sound)(void*)GetProcAddress(dll, "_BinkSetSoundTrack@8");
    sound(0, NULL);
    struct bink* movie = open(argv[2], 0x4000 /* the sound tracks just set: none */);
    if (!movie) {
        fprintf(out, "cannot open %s\n", argv[2]);
        return 1;
    }
    fprintf(out, "%ux%u, %u frames\n", movie->width, movie->height, movie->frames);
    const uint32_t size = movie->width * movie->height;
    uint8_t* pixels = malloc((size_t)size * 4);
    for (uint32_t i = 0; i < count && i < movie->frames; ++i) {
        decode(movie);
        copy(movie, pixels, (int32_t)movie->width * 4, movie->height, 0, 0,
             0x80000003 /* all of it, 32-bit */);
        uint32_t hash = 2166136261u, low = 255, high = 0;
        uint64_t sum = 0;
        for (uint32_t p = 0; p < size * 4; ++p) {
            if ((p & 3) == 3) {
                continue;
            }
            const uint8_t value = pixels[p];
            hash = (hash ^ value) * 16777619u;
            sum += value;
            low = min(low, value);
            high = max(high, value);
        }
        fprintf(out, "frame %3u hash %08x low %3u mean %6.2f high %3u\n", i, hash, low,
                (double)sum / size / 3, high);
        next(movie);
    }
    fclose(out);
    return 0;
}
