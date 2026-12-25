// Time of one x87 instruction in ns, at each precision: x87_bench.exe OUT. Each kernel exists once
// per precision, since an emulator can translate code for the precision it first runs at; the last
// two tables run at another than that. Built with i686-w64-mingw32-clang -std=c17 -O2 -s -o
// build/x87/x87_bench.exe bench/x87/x87_bench.c
#include <stdint.h>
#include <stdio.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#define LOOPS 200000
#define RUNS 7
#define PER_LOOP 8

static float gIn[4] = {1.1F, 0.37F, 1.25F, 0.8F};
static double gInDouble[4] = {1.1, 0.37, 1.25, 0.8};
static float gOut[4];
static double gOutDouble[4];

// st holds 1.1, st(1) 0.37, st(2) 1.25 and st(3) 0.8
#define BENCH(name, body)                                                                          \
    static void name(void) {                                                                       \
        int n = LOOPS;                                                                             \
        __asm__ volatile("# " #name "\n" /* keeps the copies apart */                              \
                         "flds 12+%c1\n flds 8+%c1\n flds 4+%c1\n flds %c1\n"                      \
                         "1:\n" body "\n decl %0\n jnz 1b\n"                                       \
                         "fstp %%st(0)\n fstp %%st(0)\n fstp %%st(0)\n fstp %%st(0)\n"             \
                         : "+r"(n)                                                                 \
                         : "i"(gIn), "i"(gOut), "i"(gInDouble), "i"(gOutDouble)                    \
                         : "memory", "cc", "st", "st(1)", "st(2)", "st(3)", "st(4)", "st(5)");     \
    }

#define TWICE(a) a "\n" a
#define FOUR(a) TWICE(a) "\n" TWICE(a)

#define KERNELS(p)                                                                                 \
    BENCH(empty##p, "")                                                                            \
    BENCH(addSubtract##p, FOUR("fadd %%st(1), %%st\n fsub %%st(1), %%st"))                         \
    BENCH(multiply##p, FOUR("fmul %%st(2), %%st\n fmul %%st(3), %%st"))                            \
    BENCH(divide##p, FOUR("fdiv %%st(2), %%st\n fdiv %%st(3), %%st"))                              \
    BENCH(compare##p, FOUR("fcom %%st(1)\n fcom %%st(2)"))                                         \
    BENCH(storeFloat##p, FOUR("fsts %c2\n fsts 4+%c2"))                                            \
    BENCH(storeDouble##p, FOUR("fstl %c4\n fstl 8+%c4"))                                           \
    BENCH(loadStoreFloat##p, FOUR("flds %c1\n fstps %c2\n flds 4+%c1\n fstps 4+%c2"))              \
    BENCH(loadStoreDouble##p, FOUR("fldl %c3\n fstpl %c4\n fldl 8+%c3\n fstpl 8+%c4"))             \
    BENCH(storeInteger##p, FOUR("fistl %c2\n fistl 4+%c2"))                                        \
    BENCH(blendFloat##p, FOUR("flds %c1\n fmuls 8+%c1\n fadds 4+%c1\n fstps %c2\n"                 \
                              "flds 4+%c1\n fmuls 12+%c1\n fadds %c1\n fstps 4+%c2"))

KERNELS(24)
KERNELS(53)
KERNELS(64)

static double now(void) {
#ifdef _WIN32
    LARGE_INTEGER count;
    LARGE_INTEGER frequency;
    QueryPerformanceCounter(&count);
    QueryPerformanceFrequency(&frequency);
    return (double)count.QuadPart * 1e9 / (double)frequency.QuadPart;
#else
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return (double)time.tv_sec * 1e9 + (double)time.tv_nsec;
#endif
}

// The times themselves need more than 24 bits
static double best(void (*kernel)(void), uint16_t word) {
    double lowest = 1e18;
    for (int run = 0; run < RUNS; run++) {
        const double start = now();
        __asm__ volatile("fldcw %0" : : "m"(word));
        kernel();
        __asm__ volatile("fninit");
        const double time = now() - start;
        lowest = time < lowest ? time : lowest;
    }
    return lowest;
}

typedef struct {
    const char* name;
    void (*run)(void);
} Kernel;

#define TABLE(p)                                                                                   \
    {                                                                                              \
        {"", empty##p},                                                                            \
        {"add/sub", addSubtract##p},                                                               \
        {"mul", multiply##p},                                                                      \
        {"div", divide##p},                                                                        \
        {"compare", compare##p},                                                                   \
        {"store f32", storeFloat##p},                                                              \
        {"store f64", storeDouble##p},                                                             \
        {"store i32", storeInteger##p},                                                            \
        {"load+store f32", loadStoreFloat##p},                                                     \
        {"load+store f64", loadStoreDouble##p},                                                    \
        {"load, mul, add, store f32", blendFloat##p},                                              \
    }

int main(int argc, char** argv) {
    static const Kernel kKernels[3][11] = {TABLE(24), TABLE(53), TABLE(64)};
    static const struct {
        const char* name;
        uint16_t word;
        int kernels;
    } kRuns[] = {{"24", 0x07F, 0},
                 {"53", 0x27F, 1},
                 {"64", 0x37F, 2},
                 {"24 in code of 53", 0x07F, 1},
                 {"53 in code of 24", 0x27F, 0}};

    FILE* out = argc == 2 ? fopen(argv[1], "w") : NULL;
    if (!out) {
        fputs("x87_bench.exe OUT\n", stderr);
        return 2;
    }
#ifdef _WIN32
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
#endif
    for (size_t w = 0; w < sizeof(kRuns) / sizeof(kRuns[0]); w++) {
        const Kernel* kernels = kKernels[kRuns[w].kernels];
        double loop = 0;
        for (int k = 0; k < 11; k++) {
            const double time = best(kernels[k].run, kRuns[w].word);
            if (k == 0) {
                loop = time;
                continue;
            }
            fprintf(out, "%s bits  %-26s %7.2f ns\n", kRuns[w].name, kernels[k].name,
                    (time - loop) / ((double)LOOPS * PER_LOOP));
        }
    }
    fputs("done\n", out);
    fclose(out);
    return 0;
}
