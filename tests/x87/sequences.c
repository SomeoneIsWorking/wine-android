// Random sequences of x87 instructions, to compare an emulator with real hardware, or two builds of
// one, bit for bit. sequences OUT [PROGRAMS [FIRST]] writes one line per program: a hash of its
// results and one of the exception flags it read, or with FIRST and one program every result. A
// program is machine code made here: loads, stores, arithmetic, compares, fcmov, fxch, sign
// changes, rounding, fldcw and ldmxcsr in the middle, and jumps that end a translated block with
// values on the stack. Built with i686-w64-mingw32-clang -std=c17 -O2 -msse3 -s -o
// build/x87/sequences.exe tests/x87/sequences.c
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

enum { INPUTS = 16, OUTPUTS = 96, PASSES = 12, CODE_BYTES = 2048 };

// One slot of memory a program reads, in every format
typedef struct {
    float f32;
    int32_t i32;
    double f64;
    int64_t i64;
    uint8_t f80[10];
    int16_t i16;
    uint32_t pad;
} __attribute__((packed)) Input;

typedef struct {
    Input in[INPUTS];
    uint8_t out[OUTPUTS][10];
    uint16_t words[8];
    uint32_t mxcsr[4];
    uint8_t environment[108];
    uint8_t _Alignas(16) extended[512];
} Memory;

static uint64_t gState;

static uint64_t next(void) {
    gState += 0x9E3779B97F4A7C15ull;
    uint64_t z = gState;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static unsigned below(unsigned count) {
    return (unsigned)(next() % count);
}

static uint8_t* gCode;
static Memory gMemory;
static int gDepth;
static uint8_t gIsStatus[OUTPUTS];
static int gOutput;

static void emit(unsigned value) {
    *gCode++ = (uint8_t)value;
}

static void address(const void* target) {
    const uint32_t value = (uint32_t)(uintptr_t)target;
    memcpy(gCode, &value, 4);
    gCode += 4;
}

// An x87 instruction with an absolute memory operand
static void memory(unsigned opcode, unsigned extension, const void* target) {
    emit(opcode);
    emit((extension << 3U) | 5U);
    address(target);
}

static void registers(unsigned opcode, unsigned second) {
    emit(opcode);
    emit(second);
}

static const Input* input(void) {
    return &gMemory.in[below(INPUTS)];
}

static void* output(void) {
    return gMemory.out[gOutput++ % OUTPUTS];
}

static void load(void) {
    static const unsigned kConstants[] = {0xE8, 0xEB, 0xEE, 0xEA, 0xED, 0xE9, 0xEC};
    const Input* in = input();
    switch (below(12)) {
    case 0:
    case 1:
    case 2:
    case 3:
        memory(0xD9, 0, &in->f32);
        break;
    case 4:
    case 5:
    case 6:
        memory(0xDD, 0, &in->f64);
        break;
    case 7:
        memory(0xDB, 5, in->f80);
        break;
    case 8:
        memory(0xDB, 0, &in->i32);
        break;
    case 9:
        memory(0xDF, 5, &in->i64);
        break;
    case 10:
        memory(0xDF, 0, &in->i16);
        break;
    default:
        registers(0xD9, kConstants[below(7)]);
        break;
    }
    gDepth++;
}

static void store(int pop) {
    switch (below(pop ? 11 : 8)) {
    case 0:
    case 1:
    case 2:
        memory(0xD9, pop ? 3 : 2, output());
        break;
    case 3:
    case 4:
        memory(0xDD, pop ? 3 : 2, output());
        break;
    case 5:
        memory(0xDB, pop ? 3 : 2, output());
        break;
    case 6:
        memory(0xDF, pop ? 3 : 2, output());
        break;
    case 7:
        registers(0xDD, (pop ? 0xD8U : 0xD0U) + below((unsigned)gDepth));
        break;
    case 8:
        memory(0xDF, 7, output());
        break;
    case 9:
        memory(0xDB, 7, output());
        break;
    default:
        memory(0xDD, 1, output());
        break; // fisttp
    }
    gDepth -= pop;
}

static void arithmetic(void) {
    static const unsigned kOperations[] = {0, 1, 4, 5, 6, 7}; // add, mul, sub, subr, div, divr
    const unsigned operation = kOperations[below(6)];
    const Input* in = input();
    const unsigned other = below((unsigned)gDepth);
    switch (below(gDepth > 1 ? 10 : 6)) {
    case 0:
    case 1:
        memory(0xD8, operation, &in->f32);
        break;
    case 2:
    case 3:
        memory(0xDC, operation, &in->f64);
        break;
    case 4:
        below(2) ? memory(0xDA, operation, &in->i32) : memory(0xDE, operation, &in->i16);
        break;
    case 5:
    case 6:
        registers(0xD8, 0xC0U | (operation << 3U) | other);
        break;
    case 7:
        registers(0xDC, 0xC0U | (operation << 3U) | other);
        break;
    default: // with a pop
        registers(0xDE, 0xC0U | (operation << 3U) | (1 + below((unsigned)gDepth - 1)));
        gDepth--;
        break;
    }
}

static void status(void) {
    registers(0xDF, 0xE0); // fnstsw ax
    emit(0x66);            // mov [output], ax
    emit(0xA3);
    gIsStatus[gOutput % OUTPUTS] = 1;
    address(output());
}

// Leaves a result in the status word or the flags and records it
static void compare(void) {
    const Input* in = input();
    const unsigned other = below((unsigned)gDepth);
    switch (below(6)) {
    case 0:
        memory(0xD8, 2, &in->f32);
        break;
    case 1:
        memory(0xDC, 2, &in->f64);
        break;
    case 2:
        registers(0xD8, 0xD0U + other);
        break;
    case 3:
        registers(0xD9, 0xE4);
        break; // ftst
    case 4:
        memory(0xDA, 2, &in->i32);
        break;
    default: // fucomi, then the flags
        registers(0xDB, 0xE8U + other);
        emit(0x9C); // pushf
        emit(0x8F); // pop [output]
        emit(0x05);
        address(output());
        return;
    }
    status();
}

static void conditionalMove(void) {
    static const unsigned kOpcodes[] = {0xDA, 0xDB};
    const unsigned other = below((unsigned)gDepth);
    registers(0xDB, 0xE8U + below((unsigned)gDepth)); // fucomi sets the condition
    registers(kOpcodes[below(2)], 0xC0U + (below(4) << 3U) + other);
}

static void instruction(void) {
    if (gDepth < 2 || (gDepth < 7 && below(4) == 0)) {
        load();
        return;
    }
    switch (below(40)) {
    case 0:
    case 1:
    case 2:
        registers(0xD9, 0xC8U + below((unsigned)gDepth));
        break; // fxch
    case 3:
        registers(0xD9, 0xE0);
        break; // fchs
    case 4:
        registers(0xD9, 0xE1);
        break; // fabs
    case 5:
        registers(0xD9, 0xFA);
        break; // fsqrt
    case 6:
        registers(0xD9, 0xFC);
        break; // frndint
    case 7:
    case 8:
        compare();
        break;
    case 9:
    case 10:
    case 11:
        conditionalMove();
        break;
    case 12: // a copy of a register
        if (gDepth < 7) {
            registers(0xD9, 0xC0U + below((unsigned)gDepth));
            gDepth++;
        }
        break;
    case 13:
        memory(0xD9, 5, &gMemory.words[below(8)]);
        break; // fldcw
    case 14:   // ldmxcsr
        if (below(3) == 0) {
            emit(0x0F);
            emit(0xAE);
            emit(0x15);
            address(&gMemory.mxcsr[below(4)]);
        }
        break;
    case 15:
    case 16: // jmp to the next instruction, or a branch that is not known ahead
        if (below(2)) {
            registers(0xEB, 0);
        } else {
            registers(0x31, 0xC0); // xor eax, eax
            registers(0x75, 2);    // jnz over a fxch, which runs
            registers(0xD9, 0xC9);
        }
        break;
    case 17:
        if (below(4) == 0) { // fnsave and frstor
            memory(0xDD, 6, gMemory.environment);
            memory(0xDD, 4, gMemory.environment);
        } else if (below(3) == 0) { // fxsave
            emit(0x0F);
            emit(0xAE);
            emit(0x05);
            address(gMemory.extended);
        }
        break;
    case 18:
        status();
        break;
    case 19:
        registers(0xD9, 0xF7);
        registers(0xD9, 0xF6);
        break; // fincstp, fdecstp
    case 20:
    case 21:
    case 22:
    case 23:
    case 24:
        store(1);
        break;
    case 25:
    case 26:
    case 27:
        store(0);
        break;
    default:
        arithmetic();
        break;
    }
}

static uint8_t* program(uint8_t* at) {
    gCode = at;
    gDepth = 0;
    gOutput = 0;
    memset(gIsStatus, 0, sizeof(gIsStatus));
    const unsigned length = 4 + below(below(4) ? 24 : 90);
    for (unsigned i = 0; i < length; i++) {
        instruction();
    }
    status();
    while (gDepth) {
        memory(0xDB, 7, output()); // fstp in 80 bits
        gDepth--;
    }
    status();
    emit(0xC3);
    return at;
}

static uint64_t mantissa(void) {
    switch (below(4)) {
    case 0:
        return next();
    case 1:
        return next() & (~0ull << below(64)); // few bits: ties, exact results
    case 2:
        return (~0ull << below(64)) ^ (~0ull << below(64));
    default:
        return 0;
    }
}

// Mostly ordinary values; one in `rare` is special
static void fillInputs(unsigned rare) {
    for (int i = 0; i < INPUTS; i++) {
        Input* in = &gMemory.in[i];
        const uint64_t sign = next() & 1U;
        const unsigned kind = below(rare);
        const uint64_t bits = mantissa();
        unsigned exponent = 1023 - 20 + below(40);
        unsigned floatExponent = exponent - 1023 + 127;
        unsigned longExponent = exponent - 1023 + 16383;
        uint64_t fraction = bits >> 12U;
        uint32_t floatFraction = (uint32_t)(bits >> 41U);
        uint64_t whole = bits | (1ull << 63U);
        switch (kind) {
        case 0: // zero
            exponent = floatExponent = longExponent = 0;
            fraction = whole = floatFraction = 0;
            break;
        case 1: // denormal, or zero
            exponent = floatExponent = longExponent = 0;
            whole = bits >> 1U;
            break;
        case 2: // infinity
            exponent = 2047;
            floatExponent = 255;
            longExponent = 32767;
            fraction = floatFraction = 0;
            whole = 1ull << 63U;
            break;
        case 3: // NaN, signalling or quiet
            exponent = 2047;
            floatExponent = 255;
            longExponent = 32767;
            fraction |= 1;
            floatFraction |= 1;
            break;
        case 4: // the ends of the exponents
            exponent = below(2) ? 1 + below(70) : 2046 - below(70);
            floatExponent = below(2) ? 1 + below(40) : 254 - below(40);
            longExponent = below(2) ? 1 + below(70) : 32766 - below(70);
            break;
        case 5: // an 80-bit value about where a float or a double ends
            longExponent = 16383 + (below(2) ? 1022 : 126) * (below(2) ? 1 : -1) + below(8) - 4;
            break;
        default:
            break;
        }
        const uint64_t f64 = (sign << 63U) | ((uint64_t)exponent << 52U) | fraction;
        const uint32_t f32 = ((uint32_t)sign << 31U) | (floatExponent << 23U) | floatFraction;
        const uint16_t top = (uint16_t)((sign << 15U) | longExponent);
        memcpy(&in->f64, &f64, 8);
        memcpy(&in->f32, &f32, 4);
        memcpy(in->f80, &whole, 8);
        memcpy(in->f80 + 8, &top, 2);
        in->i64 = (int64_t)(next() >> below(64)) * (sign ? -1 : 1);
        in->i32 = (int32_t)(next() >> (32 + below(32))) * (sign ? -1 : 1);
        in->i16 = (int16_t)(next() >> (48 + below(16)));
    }
    if (below(3) == 0) { // pairs that cancel
        gMemory.in[1].f32 = -gMemory.in[0].f32;
        gMemory.in[2].f64 = (double)gMemory.in[0].f32;
        gMemory.in[3].f64 = gMemory.in[2].f64;
    }
}

static void hash(uint64_t* h, const void* data, size_t size) {
    const unsigned char* bytes = data;
    for (size_t i = 0; i < size; i++) {
        *h = (*h ^ bytes[i]) * 0x100000001B3ull;
    }
}

// An empty register keeps whatever was there last, which no program can rely on
static void clearEmpty(void) {
    const unsigned top = (gMemory.environment[5] >> 3U) & 7U;
    const unsigned extendedTop = (gMemory.extended[3] >> 3U) & 7U;
    for (unsigned i = 0; i < 8; i++) {
        const unsigned at = (top + i) & 7U;
        if (((gMemory.environment[8 + at / 4] >> (at % 4 * 2)) & 3U) == 3U) {
            memset(&gMemory.environment[28 + i * 10], 0, 10);
        }
        if (!((gMemory.extended[4] >> ((extendedTop + i) & 7U)) & 1U)) {
            memset(&gMemory.extended[32 + i * 16], 0, 10);
        }
    }
}

int main(int argc, char** argv) {
    if (argc < 2 || argc > 4) {
        fputs("sequences OUT [PROGRAMS [FIRST]]\n", stderr);
        return 2;
    }
    FILE* out = fopen(argv[1], "w");
    const unsigned count = argc > 2 ? (unsigned)strtoul(argv[2], NULL, 10) : 20000;
    const unsigned first = argc > 3 ? (unsigned)strtoul(argv[3], NULL, 10) : 0;
    const int all = argc > 3 && count == 1;
    // Each program has code of its own, so an emulator translates it with the first pass's control
    // word in effect
#ifdef _WIN32
    uint8_t* code = VirtualAlloc(NULL, (size_t)count * CODE_BYTES, MEM_COMMIT | MEM_RESERVE,
                                 PAGE_EXECUTE_READWRITE);
#else
    uint8_t* code = mmap(NULL, (size_t)count * CODE_BYTES, PROT_READ | PROT_WRITE | PROT_EXEC,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#endif
    if (!out || !code || code == (void*)-1) {
        return 3;
    }

    static const uint16_t kPrecision[] = {0x000, 0x200, 0x300};
    for (unsigned p = 0; p < count; p++) {
        gState = (first + p) * 0x10001ull;
        for (int i = 0; i < 8;
             i++) { // for fldcw: mostly what the program runs with, as compilers do around a cast
            gMemory.words[i] =
                (uint16_t)(0x7FU | kPrecision[below(3)] | (below(2) ? 0U : below(4) << 10U));
        }
        gMemory.mxcsr[0] = 0x1F80;
        gMemory.mxcsr[1] = 0x9FC0; // denormals flushed
        gMemory.mxcsr[2] = below(2) ? 0x3F80 : 0x1F80;
        gMemory.mxcsr[3] = below(2) ? 0x9F80 : 0x1FC0;
        const uint8_t* start = program(code + (size_t)p * CODE_BYTES);
        const size_t size = (size_t)(gCode - start);
        if (size > CODE_BYTES) {
            fprintf(out, "program %u is too long\n", first + p);
            return 4;
        }

        uint64_t values = 0xCBF29CE484222325ull;
        uint64_t flags = values;
        const unsigned firstPrecision = (first + p) % 3;
        for (unsigned pass = 0; pass < PASSES; pass++) {
            // Eight passes in the precision the code was translated for, then the other two
            const unsigned precision = (firstPrecision + (pass < 8 ? 0 : 1 + pass % 2)) % 3;
            const uint16_t word =
                (uint16_t)(0x7FU | kPrecision[precision] | (pass % 4 == 3 ? below(4) << 10U : 0U));
            const uint32_t sse = pass % 6 == 5 ? gMemory.mxcsr[below(4)] : gMemory.mxcsr[0];
            fillInputs(pass % 4 == 0 ? 1000 : pass % 4 == 1 ? 60 : 12);
            memset(gMemory.out, 0, sizeof(gMemory.out));
            memset(gMemory.environment, 0, sizeof(gMemory.environment));
            memset(gMemory.extended, 0, sizeof(gMemory.extended));
            const uint32_t plain = 0x1F80;
            __asm__ volatile("fninit\n fldcw %0\n ldmxcsr %1\n call *%2\n fninit\n ldmxcsr %3"
                             :
                             : "m"(word), "m"(sse), "r"(start), "m"(plain)
                             : "eax", "memory", "cc", "st", "st(1)", "st(2)", "st(3)", "st(4)",
                               "st(5)", "st(6)", "st(7)");
            clearEmpty();
            if (!all) {
                for (int i = 0; i < OUTPUTS; i++) {
                    if (gIsStatus[i]) {
                        hash(&flags, gMemory.out[i], 1);
                        gMemory.out[i][0] = 0;
                    }
                }
                hash(&values, gMemory.out, sizeof(gMemory.out));
                // Status words apart from their flags, tags and registers
                hash(&flags, &gMemory.environment[4], 1);
                hash(&values, &gMemory.environment[5], 1);
                hash(&values, &gMemory.environment[8], 2);
                hash(&values, &gMemory.environment[28], 80);
                hash(&flags, &gMemory.extended[2], 1);
                hash(&values, &gMemory.extended[3], 2);
                for (int i = 0; i < 8; i++) {
                    hash(&values, &gMemory.extended[32 + i * 16], 10);
                }
            } else {
                fprintf(out, "pass %u cw %04x mxcsr %04x\n", pass, word, (unsigned)sse);
                for (int i = 0; i < gOutput && i < OUTPUTS; i++) {
                    uint64_t low = 0;
                    uint16_t high = 0;
                    memcpy(&low, gMemory.out[i], 8);
                    memcpy(&high, gMemory.out[i] + 8, 2);
                    fprintf(out, "  out %d %04x:%016llx\n", i, high, (unsigned long long)low);
                }
                for (int i = 0; i < 8; i++) {
                    uint64_t saved[2] = {0, 0};
                    uint16_t tops[2] = {0, 0};
                    memcpy(&saved[0], &gMemory.environment[28 + i * 10], 8);
                    memcpy(&tops[0], &gMemory.environment[36 + i * 10], 2);
                    memcpy(&saved[1], &gMemory.extended[32 + i * 16], 8);
                    memcpy(&tops[1], &gMemory.extended[40 + i * 16], 2);
                    fprintf(out, "  saved %d %04x:%016llx\n  extended %d %04x:%016llx\n", i,
                            tops[0], (unsigned long long)saved[0], i, tops[1],
                            (unsigned long long)saved[1]);
                }
            }
        }
        if (all) {
            for (size_t i = 0; i < size; i++) {
                fprintf(out, "%02x%s", start[i], i + 1 == size ? "\n" : " ");
            }
        } else {
            fprintf(out, "%u %016llx %016llx\n", first + p, (unsigned long long)values,
                    (unsigned long long)flags);
        }
    }
    fclose(out);
    return 0;
}
