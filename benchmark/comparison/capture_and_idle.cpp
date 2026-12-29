// Captures and idle pool in "Results" of ../result/comparison.md
// Build it once for each library, with the adapter of the library.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>

#include KOTHREADPOOL_BENCHMARK_ADAPTER

namespace {

using Clock = std::chrono::steady_clock;

std::atomic<std::uint64_t> g_result{0};

// The same work as in benchmark.cpp
void Compute(int rounds) {
    std::uint64_t x = 88172645463325252ull + static_cast<std::uint64_t>(rounds);
    for (int i = 0; i < rounds; ++i) {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
    }
    g_result.fetch_add(x, std::memory_order_relaxed);
}

// Prints the median time of assigning all tasks and waiting for them.
template <typename Func>
void Measure(const char* title, unsigned int threads, Pool& pool, bool idle, Func assign_all) {
    assign_all(); // warm-up
    pool.Wait();

    std::vector<double> times;
    const auto end = Clock::now() + std::chrono::milliseconds(300);
    while (times.size() < 5 || Clock::now() < end) {
        if (idle) {
            // Let all workers go to sleep.
            std::this_thread::sleep_for(std::chrono::microseconds(300));
        }
        const auto start = Clock::now();
        assign_all();
        pool.Wait();
        times.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
    }
    std::sort(times.begin(), times.end());
    std::printf("%s | %s | threads: %u | %.3f ms\n", title, Pool::kName, threads,
                times[times.size() / 2]);
}

// Size : number of 8 byte values that a task captures
template <std::size_t Size>
void LargeCaptures(const char* title, unsigned int threads, Pool& pool) {
    std::array<std::uint64_t, Size> values{};
    Measure(title, threads, pool, false, [&] {
        for (int i = 0; i < 20000; ++i) {
            pool.Assign([values] {
                if (values[0] != 0) {
                    g_result = values[Size - 1];
                }
            });
        }
    });
}

void FewTasks(const char* title, unsigned int threads, Pool& pool, int rounds) {
    Measure(title, threads, pool, true, [&] {
        for (int i = 0; i < 8; ++i) {
            pool.Assign([rounds] { Compute(rounds); });
        }
    });
}

} // namespace

int main() {
    for (unsigned int threads : {1u, 8u}) {
        Pool pool(threads);
        LargeCaptures<8>("64 bytes", threads, pool);
        LargeCaptures<16>("128 bytes", threads, pool);
    }
    Pool pool(8);
    FewTasks("8 x 13 us", 8, pool, 10000);
    FewTasks("8 x 130 us", 8, pool, 100000);
    return 0;
}
