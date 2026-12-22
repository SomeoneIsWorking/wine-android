// What ordering loads by an address dependency costs once loads miss the cache, against FEX's
// ldapr/stlr and against no ordering. Each pattern is compiled once per ordering.
// usage: memory_order_misses CPU...   prints ns per element, median and range of 5 runs

#include <sched.h>
#include <time.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <numeric>
#include <random>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

constexpr int kRuns = 5;
constexpr std::size_t kSmall = 16 << 10;
constexpr std::size_t kMedium = 256 << 10;
constexpr std::size_t kLarge = 64 << 20;

struct Unordered {
    std::uint32_t load(const std::uint32_t* p) {
        std::uint32_t v;
        asm volatile("ldr %w0, [%1]" : "=r"(v) : "r"(p) : "memory");
        return v;
    }
    std::int16_t load(const std::int16_t* p) {
        std::int32_t v;
        asm volatile("ldrsh %w0, [%1]" : "=r"(v) : "r"(p) : "memory");
        return static_cast<std::int16_t>(v);
    }
    void store(std::int16_t* p, int v) {
        asm volatile("strh %w1, [%0]" : : "r"(p), "r"(v) : "memory");
    }
};

struct Acquire {
    std::uint32_t load(const std::uint32_t* p) {
        std::uint32_t v;
        asm volatile("ldapr %w0, [%1]" : "=r"(v) : "r"(p) : "memory");
        return v;
    }
    std::int16_t load(const std::int16_t* p) {
        std::int32_t v;
        asm volatile("ldaprh %w0, [%1]" : "=r"(v) : "r"(p) : "memory");
        return static_cast<std::int16_t>(v);
    }
    void store(std::int16_t* p, int v) {
        asm volatile("stlrh %w1, [%0]" : : "r"(p), "r"(v) : "memory");
    }
};

// Every load's address takes in a zero computed from the previous load's result.
struct Chained {
    std::uint64_t chain = 0;
    std::uint32_t load(const std::uint32_t* p) {
        std::uint32_t v;
        asm volatile("ldr %w0, [%2, %1]\n eor %1, %x0, %x0"
                     : "=&r"(v), "+r"(chain)
                     : "r"(p)
                     : "memory");
        return v;
    }
    std::int16_t load(const std::int16_t* p) {
        std::int32_t v;
        asm volatile("ldrsh %w0, [%2, %1]\n eor %1, %x0, %x0"
                     : "=&r"(v), "+r"(chain)
                     : "r"(p)
                     : "memory");
        return static_cast<std::int16_t>(v);
    }
    void store(std::int16_t* p, int v) {
        asm volatile("stlrh %w1, [%0]" : : "r"(p), "r"(v) : "memory");
    }
};

struct Data {
    std::vector<std::uint32_t> next; // one cycle through every cache line, in random order
    std::vector<std::uint32_t> words;
    std::vector<std::uint32_t> places; // random indices into words
    std::vector<std::int16_t> image;
};

constexpr std::size_t kLineWords = 16;

Data makeData(std::size_t bytes) {
    // Every run of the bench walks the same layout.
    std::seed_seq seed{1};
    std::mt19937 random(seed);
    Data d;
    const std::size_t words = bytes / sizeof(std::uint32_t);
    std::vector<std::uint32_t> order(words / kLineWords);
    std::iota(order.begin(), order.end(), 0U);
    std::shuffle(order.begin(), order.end(), random);
    d.next.resize(words);
    for (std::size_t i = 0; i < order.size(); ++i) {
        d.next[order[i] * kLineWords] =
            static_cast<std::uint32_t>(order[(i + 1) % order.size()] * kLineWords);
    }
    d.words.assign(words, 3);
    d.places.resize(1 << 12);
    for (std::uint32_t& place : d.places) {
        place = static_cast<std::uint32_t>(random() % words);
    }
    d.image.assign(bytes / sizeof(std::int16_t), 5);
    return d;
}

std::uint64_t sink = 0;

// Each pattern returns the elements it handled; `goal` is about how many to do.
template <typename Order> std::size_t chase(Data& d, std::size_t goal) {
    Order order;
    std::uint32_t at = 0;
    for (std::size_t i = 0; i < goal; ++i) {
        at = order.load(&d.next[at]);
    }
    sink += at;
    return goal;
}

template <typename Order> std::size_t stream(Data& d, std::size_t goal) {
    Order order;
    std::uint32_t sum = 0;
    std::size_t done = 0;
    while (done < goal) {
        const std::size_t n = std::min(goal - done, d.words.size());
        for (std::size_t i = 0; i < n; ++i) {
            sum += order.load(&d.words[i]);
        }
        done += n;
    }
    sink += sum;
    return done;
}

template <typename Order> std::size_t scattered(Data& d, std::size_t goal) {
    Order order;
    std::uint32_t sum = 0;
    // The index list is small and cached; a moving offset keeps the targets cold.
    const std::size_t mask = d.words.size() - 1;
    for (std::size_t i = 0; i < goal; ++i) {
        const std::uint32_t place = order.load(&d.places[i & (d.places.size() - 1)]);
        sum += order.load(&d.words[(place + i * 5 * kLineWords) & mask]);
    }
    sink += sum;
    return goal;
}

// Rounds down, as the arithmetic shift in a decoder does.
int half(int v) {
    int out;
    asm("asr %w0, %w1, #1" : "=r"(out) : "r"(v));
    return out;
}

// The two lifting steps of a 5/3 wavelet over one line of samples `step` apart, in place.
template <typename Order>
void lift(Order& order, std::int16_t* line, std::size_t count, std::size_t step) {
    for (std::size_t i = 2; i + 2 < count; i += 2) {
        std::int16_t* const at = line + i * step;
        const int before = order.load(at - step);
        const int after = order.load(at + step);
        order.store(at, order.load(at) - half(half(before + after + 2)));
        const int left = order.load(at - 2 * step);
        const int right = order.load(at);
        order.store(at - step, order.load(at - step) + half(left + right));
    }
}

constexpr std::size_t kSide = 64; // samples in a line of the smallest image

template <typename Order> std::size_t rows(Data& d, std::size_t goal) {
    Order order;
    const std::size_t width = d.image.size() / kSide;
    std::size_t done = 0;
    for (std::size_t y = 0; done < goal; y = (y + 1) % kSide) {
        lift(order, d.image.data() + y * width, width, 1);
        done += width;
    }
    return done;
}

template <typename Order> std::size_t columns(Data& d, std::size_t goal) {
    Order order;
    const std::size_t width = std::min<std::size_t>(d.image.size() / kSide, 1024);
    const std::size_t height = d.image.size() / width;
    std::size_t done = 0;
    for (std::size_t x = 0; done < goal; x = (x + 1) % width) {
        lift(order, d.image.data() + x, height, width);
        done += height;
    }
    return done;
}

using Run = std::size_t (*)(Data&, std::size_t);
struct Pattern {
    std::string_view name;
    std::array<Run, 3> runs; // unordered, acquire, chained
};
constexpr std::array kPatterns{
    Pattern{"pointer chase", {chase<Unordered>, chase<Acquire>, chase<Chained>}},
    Pattern{"streaming read", {stream<Unordered>, stream<Acquire>, stream<Chained>}},
    Pattern{"scattered reads", {scattered<Unordered>, scattered<Acquire>, scattered<Chained>}},
    Pattern{"wavelet, rows", {rows<Unordered>, rows<Acquire>, rows<Chained>}},
    Pattern{"wavelet, columns", {columns<Unordered>, columns<Acquire>, columns<Chained>}},
};
constexpr std::array<std::string_view, 3> kOrders{"none", "ldapr", "chain"};

double nowNs() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<double>(t.tv_sec) * 1e9 + static_cast<double>(t.tv_nsec);
}

bool pin(int cpu) {
    if (cpu < 0 || cpu >= CPU_SETSIZE) {
        return false;
    }
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    return sched_setaffinity(0, sizeof(set), &set) == 0;
}

void measure(int cpu, std::size_t bytes) {
    Data data = makeData(bytes);
    constexpr std::size_t kGoal = 1 << 20;
    for (const Pattern& pattern : kPatterns) {
        std::array<std::array<double, kRuns>, 3> ns{};
        for (int run = 0; run < kRuns; ++run) {
            for (std::size_t o = 0; o < pattern.runs.size(); ++o) {
                const double start = nowNs();
                const std::size_t done = pattern.runs[o](data, kGoal);
                ns[o][run] = (nowNs() - start) / static_cast<double>(done);
            }
        }
        std::printf("cpu %d %6zu KB  %-17.*s", cpu, bytes >> 10,
                    static_cast<int>(pattern.name.size()), pattern.name.data());
        for (std::size_t o = 0; o < ns.size(); ++o) {
            std::sort(ns[o].begin(), ns[o].end());
            std::printf("  %.*s %7.2f (%.2f-%.2f)", static_cast<int>(kOrders[o].size()),
                        kOrders[o].data(), ns[o][kRuns / 2], ns[o].front(), ns[o].back());
        }
        std::puts("");
    }
}

} // namespace

int main(int argc, char** argv) try {
    if (argc < 2 || std::string_view(argv[1]) == "--help") {
        std::puts("usage: memory_order_misses CPU...\n"
                  "prints ns per element for each access pattern, working set and ordering");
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
        for (const std::size_t bytes : {kSmall, kMedium, kLarge}) {
            measure(cpu, bytes);
        }
    }
    return sink == 1 ? 1 : 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "memory_order_misses: %s\n", error.what());
    return 1;
}
