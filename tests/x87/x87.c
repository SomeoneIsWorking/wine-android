// x87 results as hashes, to compare an emulator with real hardware bit for bit.
// x87.exe OUT [OP CLASS CW MXCSR] writes one line per operation, operand class, control word and
// MXCSR, or every operand and result of the one named. x87.exe OUT FIRST runs each operation once
// with the control word FIRST before the rest, for an emulator whose code depends on that. A line's
// hashes: values, invalid flag, status word. Built with i686-w64-mingw32-clang -std=c17 -O2 -msse3
// -s -o build/x87/x87.exe tests/x87/x87.c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CASES 12000

typedef struct {
    uint64_t sig;
    uint16_t top;
} __attribute__((packed)) F80;

typedef struct {
    F80 value;
    uint16_t status;
} __attribute__((packed)) Result;

static uint64_t gState;

static uint64_t next(void) {
    gState += 0x9E3779B97F4A7C15ull;
    uint64_t z = gState;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static F80 make(unsigned sign, int exponent, uint64_t sig) {
    const F80 f = {sig, (uint16_t)((sign << 15U) | ((unsigned)exponent & 0x7FFFU))};
    return f;
}

static const uint64_t kKeep24 = 0xFFFFFF0000000000ull;
static const uint64_t kKeep53 = 0xFFFFFFFFFFFFF800ull;
static const uint64_t kOne = 0x8000000000000000ull;

// A significand made of a few runs of equal bits, which land on rounding ties and carries.
static uint64_t runs(void) {
    const uint64_t a = ~0ull << (next() & 63U);
    const uint64_t b = ~0ull << (next() & 63U);
    return a ^ b ^ (next() & 1U ? 0x400ull << (next() % 31) : 0);
}

enum Class {
    FLOATS,
    DOUBLES,
    NEAR,
    TIES,
    FULL,
    INTEGERS,
    DOUBLE_EDGE,
    FLOAT_EDGE,
    RANGE_EDGE,
    WIDE,
    ZEROS,
    DENORMALS,
    INFINITIES,
    NANS,
    INVALID,
    SPECIAL,
    CLASSES
};
static const char* const kClasses[CLASSES] = {"floats",     "doubles",  "near",        "ties",
                                              "full",       "integers", "double-edge", "float-edge",
                                              "range-edge", "wide",     "zeros",       "denormals",
                                              "infinities", "nans",     "invalid",     "special"};

static F80 special(void) {
    static const F80 kValues[] = {
        {0, 0}, // zero
        {1, 0}, // denormals
        {0x7FFFFFFFFFFFFFFFull, 0},
        {kKeep53 >> 1, 0},
        {0x8000000000000000ull, 0},      // pseudo-denormal
        {0x8000000000000000ull, 1},      // smallest normal
        {0x8000000000000000ull, 0x3FFF}, // one
        {0xFFFFFFFFFFFFFFFFull, 0x7FFE}, // largest
        {0x8000000000000000ull, 0x7FFF}, // infinity
        {0xC000000000000000ull, 0x7FFF}, // quiet NaNs
        {0xC000000000000800ull, 0x7FFF},
        {0xFFFFFFFFFFFFFFFFull, 0x7FFF},
        {0x8000000000000001ull, 0x7FFF}, // signalling NaNs
        {0xA000000000000000ull, 0x7FFF},
        {0, 0x7FFF},                     // pseudo-infinity
        {0x4000000000000000ull, 0x7FFF}, // pseudo-NaN
        {0x4000000000000000ull, 0x3FFF}, // unnormal
        {0, 0x3FFF},
        {0x8000000000000000ull, 0x401E}, // 2^31, 2^63 and 2^15
        {0x8000000000000000ull, 0x403E},
        {0x8000000000000000ull, 0x400E},
    };
    F80 f = kValues[next() % (sizeof(kValues) / sizeof(kValues[0]))];
    f.top |= (uint16_t)((next() & 1U) << 15U);
    return f;
}

// Three in four of kind `c`, the others doubles, so that each kind also meets ordinary values.
static F80 unusual(enum Class c) {
    const unsigned sign = (unsigned)(next() & 1U);
    const uint64_t bits = next() & (next() & 1U ? kKeep53 : ~0ULL);
    if (next() % 4 == 0) {
        return make(sign, 0x3FFF + (int)(next() % 40) - 20, bits | kOne);
    }
    switch (c) {
    case ZEROS:
        return make(sign, 0, 0);
    case DENORMALS: // one in four a pseudo-denormal
        return make(sign, 0, next() % 4 ? (bits & ~kOne) >> (next() % 63) : bits | kOne);
    case INFINITIES:
        return make(sign, 0x7FFF, kOne);
    case NANS: // quiet and signalling, any payload
        return make(sign, 0x7FFF, bits | kOne | (next() & 1U));
    default: // a leading bit that is missing: unnormals, pseudo-infinities and pseudo-NaNs
        return make(sign, next() % 2 ? 0x7FFF : 1 + (int)(next() % 0x7FFE), bits & ~kOne);
    }
}

static F80 operand(enum Class c, F80 other) {
    const unsigned sign = (unsigned)(next() & 1U);
    const uint64_t sig = next() | kOne;
    const int spread = (int)(next() % 40) - 20;
    switch (c) {
    case FLOATS:
        return make(sign, 0x3FFF + spread, sig & kKeep24);
    case DOUBLES:
        return make(sign, 0x3FFF + spread, sig & kKeep53);
    case NEAR: // the other operand or its neighbour, for cancellation and compares
        return make(sign, other.top & 0x7FFF, (other.sig + ((next() % 3) << 11)) | kOne);
    case TIES:
        return make(sign, 0x3FFF + spread * 3, (runs() & (next() & 1U ? kKeep53 : kKeep24)) | kOne);
    case FULL:
        return make(sign, 0x3FFF + spread, sig);
    case INTEGERS: {
        uint64_t v = next() >> (next() & 63U);
        v = v ? v : 1;
        const unsigned shift = (unsigned)__builtin_clzll(v);
        return make(sign, 0x403E - (int)shift, v << shift);
    }
    case DOUBLE_EDGE: // either end of a double's exponents, so products and quotients cross it
        return make(sign,
                    0x3FFF + (next() & 1U ? 1 : -1) *
                                 (int)(next() & 1U ? 1015 + next() % 70 : 500 + next() % 24),
                    (next() & 1U ? sig : runs() | kOne) & (next() & 3U ? kKeep53 : ~0ull));
    case FLOAT_EDGE:
        return make(sign,
                    0x3FFF + (next() & 1U ? 1 : -1) *
                                 (int)(next() & 1U ? 120 + next() % 40 : 60 + next() % 8),
                    (next() & 1U ? sig : runs() | kOne) & (next() & 1U ? kKeep53 : kKeep24));
    case RANGE_EDGE: { // either end of an 80-bit value's exponents, and halves of them for products
        const int distance = (int)(next() % 70);
        const int middle = 0x3FFF + (next() & 1U ? 1 : -1) * (0x2000 - 35 + distance);
        const int end = next() & 1U ? 1 + distance : 0x7FFE - distance;
        return make(sign, next() & 1U ? middle : end, sig & (next() & 1U ? kKeep53 : kKeep24));
    }
    case ZEROS:
    case DENORMALS:
    case INFINITIES:
    case NANS:
    case INVALID:
        return unusual(c);
    case WIDE:
        return make(sign, 1 + (int)(next() % 0x7FFE), sig);
    default:
        return next() & 3U ? special() : make(sign, 0x3FFF + spread, sig & kKeep53);
    }
}

#define BINARY(name, insn)                                                                         \
    static void name(const F80* a, const F80* b, Result* r) {                                      \
        __asm__ volatile("fnclex\n fldt %2\n fldt %3\n " insn "\n fstpt %0\n fnstsw %1"            \
                         : "=m"(r->value), "=m"(r->status)                                         \
                         : "m"(*a), "m"(*b)                                                        \
                         : "st", "st(1)");                                                         \
    }
#define UNARY(name, insn)                                                                          \
    static void name(const F80* a, const F80* b, Result* r) {                                      \
        (void)b;                                                                                   \
        __asm__ volatile("fnclex\n fldt %2\n " insn "\n fstpt %0\n fnstsw %1"                      \
                         : "=m"(r->value), "=m"(r->status)                                         \
                         : "m"(*a)                                                                 \
                         : "st", "st(1)");                                                         \
    }
#define STORE(name, insn)                                                                          \
    static void name(const F80* a, const F80* b, Result* r) {                                      \
        (void)b;                                                                                   \
        __asm__ volatile("fnclex\n fldt %2\n " insn " %0\n fnstsw %1"                              \
                         : "=m"(r->value), "=m"(r->status)                                         \
                         : "m"(*a)                                                                 \
                         : "st");                                                                  \
    }
#define LOAD(name, insn)                                                                           \
    static void name(const F80* a, const F80* b, Result* r) {                                      \
        const uint64_t bits = a->sig ^ ((uint64_t)a->top << 48) ^ (b->sig << 7);                   \
        __asm__ volatile("fnclex\n " insn " %2\n fstpt %0\n fnstsw %1"                             \
                         : "=m"(r->value), "=m"(r->status)                                         \
                         : "m"(bits)                                                               \
                         : "st");                                                                  \
    }
// an operand narrowed to memory first, as compilers write a[i] * b[i]
#define MEMORY(name, store, insn)                                                                  \
    static void name(const F80* a, const F80* b, Result* r) {                                      \
        uint64_t narrow = 0;                                                                       \
        __asm__ volatile("fldt %3\n " store " %2\n fnclex\n fldt %4\n " insn " %2\n " store        \
                         " %0\n fnstsw %1"                                                         \
                         : "=m"(r->value), "=m"(r->status), "+m"(narrow)                           \
                         : "m"(*b), "m"(*a)                                                        \
                         : "st", "st(1)");                                                         \
    }

BINARY(add, "faddp")
BINARY(subtract, "fsubp")
BINARY(subtractReversed, "fsubrp")
BINARY(multiply, "fmulp")
BINARY(divide, "fdivp")
BINARY(divideReversed, "fdivrp")
UNARY(squareRoot, "fsqrt")
UNARY(roundToInteger, "frndint")
UNARY(copy, "")
STORE(storeFloat, "fstps")
STORE(storeDouble, "fstpl")
STORE(storeInt16, "fistps")
STORE(storeInt32, "fistpl")
STORE(storeInt64, "fistpll")
STORE(truncateInt16, "fisttps")
STORE(truncateInt32, "fisttpl")
STORE(truncateInt64, "fisttpll")
LOAD(loadFloat, "flds")
LOAD(loadDouble, "fldl")
LOAD(loadInt16, "filds")
LOAD(loadInt32, "fildl")
LOAD(loadInt64, "fildll")
MEMORY(addFloat, "fstps", "fadds")
MEMORY(multiplyDouble, "fstpl", "fmull")
MEMORY(divideFloat, "fstps", "fdivs")

static void compare(const F80* a, const F80* b, Result* r) {
    __asm__ volatile("fnclex\n fldt %1\n fldt %2\n fucompp\n fnstsw %0"
                     : "=m"(r->status)
                     : "m"(*b), "m"(*a)
                     : "st", "st(1)");
    r->value.top = r->status & 0x4500; // C0, C2 and C3
}

typedef struct {
    const char* name;
    void (*run)(const F80*, const F80*, Result*);
} Op;

static const Op kOps[] = {
    {"add", add},
    {"sub", subtract},
    {"subr", subtractReversed},
    {"mul", multiply},
    {"div", divide},
    {"divr", divideReversed},
    {"sqrt", squareRoot},
    {"rndint", roundToInteger},
    {"copy", copy},
    {"compare", compare},
    {"st-f32", storeFloat},
    {"st-f64", storeDouble},
    {"st-i16", storeInt16},
    {"st-i32", storeInt32},
    {"st-i64", storeInt64},
    {"tr-i16", truncateInt16},
    {"tr-i32", truncateInt32},
    {"tr-i64", truncateInt64},
    {"ld-f32", loadFloat},
    {"ld-f64", loadDouble},
    {"ld-i16", loadInt16},
    {"ld-i32", loadInt32},
    {"ld-i64", loadInt64},
    {"add-m32", addFloat},
    {"mul-m64", multiplyDouble},
    {"div-m32", divideFloat},
};

static void hash(uint64_t* h, const void* data, size_t size) {
    const unsigned char* bytes = data;
    for (size_t i = 0; i < size; i++) {
        *h = (*h ^ bytes[i]) * 0x100000001B3ull;
    }
}

int main(int argc, char** argv) {
    if (argc != 2 && argc != 3 && argc != 6) {
        fputs("x87.exe OUT [FIRST | OP CLASS CW MXCSR]\n", stderr);
        return 2;
    }
    FILE* out = fopen(argv[1], "w");
    if (!out) {
        return 3;
    }
    static const uint16_t kPrecision[] = {0x000, 0x200, 0x300};
    // SSE's nearest, down, up and toward zero, then nearest with denormals flushed: none may reach
    // x87
    static const uint32_t kSse[] = {0x1F80, 0x3F80, 0x5F80, 0x7F80, 0x9FC0};
    const uint32_t plain = kSse[0];
    if (argc == 3) {
        const uint16_t first = (uint16_t)strtoul(argv[2], NULL, 16);
        for (size_t op = 0; op < sizeof(kOps) / sizeof(kOps[0]); op++) {
            const F80 one = {1ull << 63, 0x3FFF};
            Result r;
            __asm__ volatile("fninit\n fldcw %0" : : "m"(first));
            kOps[op].run(&one, &one, &r);
        }
        __asm__ volatile("fninit");
    }
    for (size_t op = 0; op < sizeof(kOps) / sizeof(kOps[0]); op++) {
        for (int c = 0; c < CLASSES; c++) {
            for (unsigned mode = 0; mode < 60; mode++) {
                const uint16_t cw =
                    (uint16_t)(0x7FU | kPrecision[mode % 12 / 4] | ((mode & 3U) << 10U));
                const uint32_t sse = kSse[mode / 12];
                const int one = argc == 6;
                if (one &&
                    (strcmp(argv[2], kOps[op].name) != 0 || strcmp(argv[3], kClasses[c]) != 0 ||
                     strtoul(argv[4], NULL, 16) != cw || strtoul(argv[5], NULL, 16) != sse)) {
                    continue;
                }
                gState = op * 1000 + (unsigned)c; // the same operands for every control word
                uint64_t values = 0xCBF29CE484222325ull;
                uint64_t invalid = values;
                uint64_t status = values;
                __asm__ volatile("fninit\n fldcw %0\n ldmxcsr %1" : : "m"(cw), "m"(sse));
                for (int i = 0; i < CASES; i++) {
                    const F80 zero = {0, 0};
                    const F80 a = operand(c == NEAR ? FULL : (enum Class)c, zero);
                    const F80 b = operand((enum Class)c, a);
                    Result r;
                    memset(&r, 0, sizeof(r));
                    kOps[op].run(&a, &b, &r);
                    hash(&values, &r.value, sizeof(r.value));
                    const unsigned char flag = r.status & 1;
                    hash(&invalid, &flag, 1);
                    hash(&status, &r.status, sizeof(r.status));
                    if (one) {
                        fprintf(out, "%04x:%016llx %04x:%016llx = %04x:%016llx status %04x\n",
                                a.top, (unsigned long long)a.sig, b.top, (unsigned long long)b.sig,
                                r.value.top, (unsigned long long)r.value.sig, r.status);
                    }
                }
                __asm__ volatile("fninit\n ldmxcsr %0" : : "m"(plain));
                if (!one) {
                    fprintf(out, "%s %s %04x %04x %016llx %016llx %016llx\n", kOps[op].name,
                            kClasses[c], cw, sse, (unsigned long long)values,
                            (unsigned long long)invalid, (unsigned long long)status);
                }
            }
        }
    }
    fclose(out);
    return 0;
}
