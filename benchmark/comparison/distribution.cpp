// "How stable are the results?" in ../result/comparison.md
// Build it once for each library, with the adapter of the library, and run it many times.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>

#include KOTHREADPOOL_BENCHMARK_ADAPTER

namespace {

using Clock = std::chrono::steady_clock;

std::atomic<std::uint64_t> g_result{0};

// The same work as in benchmark.cpp
//
// Stands for the work of a real task : it only keeps a CPU core busy for a fixed time.
// The time is proportional to rounds, 1,000 rounds take about 1.3 us.
//
// The calculation is xorshift64, a simple random number generator. The random numbers are not
// needed, it is used because
// - every line needs the result of the line before, so the compiler cannot calculate several
//   rounds at once (vectorize) and the time stays predictable
// - the loop does not touch memory, so the speed of caches and memory does not change the result
// - unlike sleeping, it really uses the CPU, and it can be as short as 1 us
void Compute(int rounds) {
    // Any start value except 0 works : 0 would stay 0 forever.
    std::uint64_t x = 88172645463325252ull + static_cast<std::uint64_t>(rounds);
    for (int i = 0; i < rounds; ++i) {
        // Mix the bits of x. With 13, 7 and 17, x goes through every 64 bit value except 0
        // before it repeats.
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
    }
    // Use the result, otherwise the compiler could remove the whole loop.
    // Many workers add at the same time, so it is atomic. Only the sum matters, not the order
    // with other data, so relaxed is enough. It runs once per task, not once per round.
    g_result.fetch_add(x, std::memory_order_relaxed);
}

} // namespace

// Prints the time of every repetition, not an average.
//
// Measures 20,000 short tasks with 4 and with 8 threads, 5 times each. An average would hide that
// some libraries are sometimes fast and sometimes much slower. One run of the program is often
// only fast or only slow, so run it many times and look at all the values together.
//
// Pool is the adapter of the library : Assign() adds one task, Wait() returns when all tasks
// are done.
int main() {
    for (unsigned int threads : {4u, 8u}) {
        // The same pool is used for all repetitions. Starting and stopping the threads is not
        // part of the measured time.
        Pool pool(threads);
        for (int repeat = 0; repeat < 6; ++repeat) {
            // The measured time is from the first Assign() until all tasks are done. It contains
            // the work itself and the overhead of the pool : queue, locks and waking threads.
            // The work alone would take about 20,000 x 1.3 us / threads : 6.5 ms with 4 threads,
            // 3.3 ms with 8 threads. The rest is mostly overhead.
            const auto start = Clock::now();
            // One thread assigns all tasks one by one, while the workers already run them.
            for (int i = 0; i < 20000; ++i) {
                pool.Assign([] { Compute(1000); });
            }
            pool.Wait();
            const std::chrono::duration<double, std::milli> time = Clock::now() - start;
            if (repeat > 0) { // the first one is a warm-up
                std::printf("short tasks | %s | threads: %u | %.3f ms\n", Pool::kName, threads,
                            time.count());
            }
        }
    }
    return 0;
}
