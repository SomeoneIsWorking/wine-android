// Time of one x87 instruction in ns, at 24 and 53 bits of precision: x87_bench.exe OUT. Built with
// i686-w64-mingw32-clang -std=c17 -O2 -s -o build/x87/x87_bench.exe bench/x87/x87_bench.c
#include <stdint.h>
#include <stdio.h>
#include <windows.h>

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
        __asm__ volatile("flds 12+%c1\n flds 8+%c1\n flds 4+%c1\n flds %c1\n"                      \
                         "1:\n" body "\n decl %0\n jnz 1b\n"                                       \
                         "fstp %%st(0)\n fstp %%st(0)\n fstp %%st(0)\n fstp %%st(0)\n"             \
                         : "+r"(n)                                                                 \
                         : "i"(gIn), "i"(gOut), "i"(gInDouble), "i"(gOutDouble)                    \
                         : "memory", "cc", "st", "st(1)", "st(2)", "st(3)", "st(4)", "st(5)");     \
    }

#define TWICE(a) a "\n" a
#define FOUR(a) TWICE(a) "\n" TWICE(a)

BENCH(empty, "")
BENCH(addSubtract, FOUR("fadd %%st(1), %%st\n fsub %%st(1), %%st"))
BENCH(multiply, FOUR("fmul %%st(2), %%st\n fmul %%st(3), %%st"))
BENCH(divide, FOUR("fdiv %%st(2), %%st\n fdiv %%st(3), %%st"))
BENCH(compare, FOUR("fcom %%st(1)\n fcom %%st(2)"))
BENCH(storeFloat, FOUR("fsts %c2\n fsts 4+%c2"))
BENCH(storeDouble, FOUR("fstl %c4\n fstl 8+%c4"))
BENCH(loadStoreFloat, FOUR("flds %c1\n fstps %c2\n flds 4+%c1\n fstps 4+%c2"))
BENCH(loadStoreDouble, FOUR("fldl %c3\n fstpl %c4\n fldl 8+%c3\n fstpl 8+%c4"))
BENCH(storeInteger, FOUR("fistl %c2\n fistl 4+%c2"))
BENCH(blendFloat, FOUR("flds %c1\n fmuls 8+%c1\n fadds 4+%c1\n fstps %c2\n"
                       "flds 4+%c1\n fmuls 12+%c1\n fadds %c1\n fstps 4+%c2"))

static double now(void) {
    LARGE_INTEGER count;
    LARGE_INTEGER frequency;
    QueryPerformanceCounter(&count);
    QueryPerformanceFrequency(&frequency);
    return (double)count.QuadPart * 1e9 / (double)frequency.QuadPart;
}

static double best(void (*kernel)(void)) {
    double lowest = 1e18;
    for (int run = 0; run < RUNS; run++) {
        const double start = now();
        kernel();
        const double time = now() - start;
        lowest = time < lowest ? time : lowest;
    }
    return lowest;
}

int main(int argc, char **argv) {
    static const struct {
        const char *name;
        void (*run)(void);
    } kKernels[] = {
        {"add/sub", addSubtract},
        {"mul", multiply},
        {"div", divide},
        {"compare", compare},
        {"store f32", storeFloat},
        {"store f64", storeDouble},
        {"store i32", storeInteger},
        {"load+store f32", loadStoreFloat},
        {"load+store f64", loadStoreDouble},
        {"load, mul, add, store f32", blendFloat},
    };
    static const struct {
        const char *name;
        uint16_t word;
    } kWords[] = {{"24", 0x07F}, {"53", 0x27F}, {"64", 0x37F}};

    FILE *out = argc == 2 ? fopen(argv[1], "w") : NULL;
    if (!out) {
        fputs("x87_bench.exe OUT\n", stderr);
        return 2;
    }
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    for (int w = 0; w < 3; w++) {
        for (size_t k = 0; k < sizeof(kKernels) / sizeof(kKernels[0]); k++) {
            __asm__ volatile("fninit\n fldcw %0" : : "m"(kWords[w].word));
            const double loop = best(empty);
            __asm__ volatile("fninit\n fldcw %0" : : "m"(kWords[w].word));
            const double time = best(kKernels[k].run);
            fprintf(out, "%s bits  %-26s %7.2f ns\n", kWords[w].name, kKernels[k].name,
                    (time - loop) / ((double)LOOPS * PER_LOOP));
        }
    }
    fputs("done\n", out);
    fclose(out);
    return 0;
}
