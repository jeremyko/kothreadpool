// "Assigning many tasks at once" in ../result/comparison.md

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <type_traits>
#include <vector>

#include <BS_thread_pool.hpp>

#include "KoThreadPool.hpp"

namespace {

using Clock = std::chrono::steady_clock;

constexpr int kThreads = 8;
constexpr int kTasks = 20000;
constexpr int kGroups = 64;

std::atomic<std::uint64_t> g_result{0};

// The same work as in benchmark.cpp
void Compute(int rounds) {
    if (rounds == 0) {
        return;
    }
    std::uint64_t x = 88172645463325252ull + static_cast<std::uint64_t>(rounds);
    for (int i = 0; i < rounds; ++i) {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
    }
    g_result.fetch_add(x, std::memory_order_relaxed);
}

// Prints the median time.
template <typename Func>
void Measure(const char* title, int rounds, Func func) {
    func(); // warm-up

    std::vector<double> times;
    const auto end = Clock::now() + std::chrono::milliseconds(300);
    while (times.size() < 5 || Clock::now() < end) {
        const auto start = Clock::now();
        func();
        times.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
    }
    std::sort(times.begin(), times.end());
    std::printf("%s | %s | %.3f ms\n", title, rounds == 0 ? "empty" : "short",
                times[times.size() / 2]);
}

void MeasureKoThreadPool(int rounds) {
    KoThreadPool pool;
    pool.InitThreadPool(kThreads);

    Measure("KoThreadPool AssignTask", rounds, [&] {
        for (int i = 0; i < kTasks; ++i) {
            pool.AssignTask([rounds] { Compute(rounds); });
        }
        pool.WaitAllWorkDone();
    });

    Measure("KoThreadPool AssignLoop", rounds, [&] {
        pool.AssignLoop(0, kTasks, [rounds](std::size_t) { Compute(rounds); }, kGroups);
        pool.WaitAllWorkDone();
    });
}

void MeasureBsThreadPool(int rounds) {
    BS::thread_pool<> pool(kThreads);

    Measure("BS::thread_pool detach_task", rounds, [&] {
        for (int i = 0; i < kTasks; ++i) {
            pool.detach_task([rounds] { Compute(rounds); });
        }
        pool.wait();
    });

    Measure("BS::thread_pool detach_bulk", rounds, [&] {
        const auto task = [rounds] { Compute(rounds); };
        std::vector<std::decay_t<decltype(task)>> tasks(kTasks, task);
        pool.detach_bulk(tasks.begin(), tasks.end());
        pool.wait();
    });

    Measure("BS::thread_pool detach_sequence", rounds, [&] {
        pool.detach_sequence(0, kTasks, [rounds](int) { Compute(rounds); });
        pool.wait();
    });

    Measure("BS::thread_pool detach_loop", rounds, [&] {
        pool.detach_loop(0, kTasks, [rounds](int) { Compute(rounds); }, kGroups);
        pool.wait();
    });
}

} // namespace

int main() {
    for (int rounds : {0, 1000}) {
        MeasureKoThreadPool(rounds);
        MeasureBsThreadPool(rounds);
    }
    return 0;
}
