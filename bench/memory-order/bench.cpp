// Cost of the instruction sequences FEX can emit for an x86 load or store, on each core.
// usage: memory_order_bench CPU...   prints ns per guest access for every sequence on each CPU

#include <sched.h>
#include <time.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <string_view>
#include <system_error>

namespace {

constexpr int kAccesses = 8;
constexpr int kLoops = 2'000'000;
constexpr int kRuns = 5;

alignas(64) std::array<std::uint32_t, 1024> buffer;

double nowNs() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<double>(t.tv_sec) * 1e9 + static_cast<double>(t.tv_nsec);
}

// One guest access at byte offset `o`, with the arithmetic a decoder's inner loop does around it.
// x9 is the base, w10 the running value, x11 an address register for the sequences without offsets.
#define LDR(o) "ldr w12, [x9, #" #o "]\n nop\n add w10, w10, w12\n"
#define LDAPR(o) "add x11, x9, #" #o "\n ldapr w12, [x11]\n nop\n add w10, w10, w12\n"
#define LDAPUR(o) "ldapur w12, [x9, #" #o "]\n nop\n add w10, w10, w12\n"
#define LDAR(o) "add x11, x9, #" #o "\n ldar w12, [x11]\n nop\n add w10, w10, w12\n"
#define LDR_DMB(o) "ldr w12, [x9, #" #o "]\n dmb ishld\n add w10, w10, w12\n"
#define STR(o) "eor w10, w10, w10, lsl #1\n nop\n str w10, [x9, #" #o "]\n"
#define STLR(o) "eor w10, w10, w10, lsl #1\n add x11, x9, #" #o "\n nop\n stlr w10, [x11]\n"
#define STLUR(o) "eor w10, w10, w10, lsl #1\n nop\n stlur w10, [x9, #" #o "]\n"
#define DMB_STR(o) "eor w10, w10, w10, lsl #1\n dmb ish\n str w10, [x9, #" #o "]\n"
#define DMBST_STR(o) "eor w10, w10, w10, lsl #1\n dmb ishst\n str w10, [x9, #" #o "]\n"
#define SWPL(o) "eor w10, w10, w10, lsl #1\n add x11, x9, #" #o "\n swpl w10, w13, [x11]\n"
#define STLLR(o) "eor w10, w10, w10, lsl #1\n add x11, x9, #" #o "\n stllr w10, [x11]\n"
// A load ordered after the previous one by a false address dependency on its result, kept in x12.
#define LDR_DEP(o)                                                                                 \
    "eor x12, x12, x12\n add x11, x9, x12\n ldr w12, [x11, #" #o "]\n add w10, w10, w12\n"

#define LOADS(L) L(0) L(68) L(136) L(204) L(16) L(84) L(152) L(220)
#define STORES(S) S(0) S(68) S(136) S(204) S(16) S(84) S(152) S(220)
#define MIXED(L, S) L(0) L(68) S(136) L(204) L(16) S(84) L(152) S(220)

#define SEQUENCE(name, body)                                                                       \
    {name, [](int loops) {                                                                         \
         asm volatile("mov x9, %1\n mov w10, #1\n 1:\n" body "subs %w0, %w0, #1\n b.ne 1b\n"       \
                      : "+r"(loops)                                                                \
                      : "r"(buffer.data())                                                         \
                      : "x9", "x10", "x11", "x12", "x13", "cc", "memory");                         \
     }}

struct Sequence {
    std::string_view name;
    void (*run)(int loops);
};

constexpr std::array kSequences{
    Sequence SEQUENCE("load  ldr (no TSO)", LOADS(LDR)),
    Sequence SEQUENCE("load  ldapr", LOADS(LDAPR)),
    Sequence SEQUENCE("load  ldapur", LOADS(LDAPUR)),
    Sequence SEQUENCE("load  ldar", LOADS(LDAR)),
    Sequence SEQUENCE("load  ldr+dmb ishld", LOADS(LDR_DMB)),
    Sequence SEQUENCE("store str (no TSO)", STORES(STR)),
    Sequence SEQUENCE("store stlr", STORES(STLR)),
    Sequence SEQUENCE("store stlur", STORES(STLUR)),
    Sequence SEQUENCE("store dmb ish+str", STORES(DMB_STR)),
    Sequence SEQUENCE("store dmb ishst+str", STORES(DMBST_STR)),
    Sequence SEQUENCE("mixed ldr/str (no TSO)", MIXED(LDR, STR)),
    Sequence SEQUENCE("mixed ldapr/stlr", MIXED(LDAPR, STLR)),
    Sequence SEQUENCE("mixed ldapur/stlur", MIXED(LDAPUR, STLUR)),
    Sequence SEQUENCE("mixed ldapr/stlur", MIXED(LDAPR, STLUR)),
    Sequence SEQUENCE("mixed ldapur/str", MIXED(LDAPUR, STR)),
    Sequence SEQUENCE("mixed ldr/stlur", MIXED(LDR, STLUR)),
    Sequence SEQUENCE("mixed ldapur/dmb ishst+str", MIXED(LDAPUR, DMBST_STR)),
    Sequence SEQUENCE("mixed ldapur/swpl", MIXED(LDAPUR, SWPL)),
    Sequence SEQUENCE("mixed ldapur/stllr", MIXED(LDAPUR, STLLR)),
    Sequence SEQUENCE("mixed dependent ldr/stlur", MIXED(LDR_DEP, STLUR)),
    Sequence SEQUENCE("mixed ldar/stlr", MIXED(LDAR, STLR)),
    Sequence SEQUENCE("mixed barriers", MIXED(LDR_DMB, DMB_STR)),
};

bool pin(int cpu) {
    if (cpu < 0 || cpu >= CPU_SETSIZE) {
        return false;
    }
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    return sched_setaffinity(0, sizeof(set), &set) == 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || std::string_view(argv[1]) == "--help") {
        std::puts("usage: memory_order_bench CPU...\nprints the best of 5 runs in ns per access");
        return argc < 2 ? 2 : 0;
    }
    for (int i = 1; i < argc; ++i) {
        const std::string_view text = argv[i];
        int cpu = -1;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), cpu);
        if (error != std::errc{} || end != text.data() + text.size() || !pin(cpu)) {
            std::printf("cpu %s: cannot run there\n", argv[i]);
            continue;
        }
        for (const Sequence& sequence : kSequences) {
            double best = 1e30;
            double worst = 0;
            for (int run = 0; run < kRuns; ++run) {
                const double start = nowNs();
                sequence.run(kLoops);
                const double ns = (nowNs() - start) / kLoops / kAccesses;
                best = std::min(best, ns);
                worst = std::max(worst, ns);
            }
            std::printf("cpu %d  %-24.*s %6.3f ns  (worst %.3f)\n", cpu,
                        static_cast<int>(sequence.name.size()), sequence.name.data(), best, worst);
        }
    }
    return 0;
}
