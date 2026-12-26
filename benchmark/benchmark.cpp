#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <nanobench.h>

#include KOTHREADPOOL_BENCHMARK_ADAPTER

// Conditions common to every benchmark
//  - One "op" assigns all tasks and waits until all of them are done.
//  - The pool is created before the measurement and is not part of it.
//  - The work of a task is a fixed amount of computation, not a fixed time.

namespace {

using namespace std::chrono_literals;

std::atomic<std::uint64_t> g_result{0};

// xorshift64 : cannot be optimized away or vectorized, does not touch memory
void Compute(int rounds) {
    std::uint64_t x = 88172645463325252ull + static_cast<std::uint64_t>(rounds);
    for (int i = 0; i < rounds; ++i) {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
    }
    g_result.fetch_add(x, std::memory_order_relaxed);
}

void CountIfPrime(std::uint32_t value) {
    for (std::uint32_t i = 2; static_cast<std::uint64_t>(i) * i <= value; ++i) {
        if (value % i == 0) {
            return;
        }
    }
    g_result.fetch_add(1, std::memory_order_relaxed);
}

void AssignTree(Pool& pool, int depth) {
    if (depth == 0) {
        return;
    }
    pool.Assign([&pool, depth] { AssignTree(pool, depth - 1); });
    pool.Assign([&pool, depth] { AssignTree(pool, depth - 1); });
}

// 1, 2, 4, ... and the number of hardware threads
std::vector<unsigned int> ThreadCounts() {
    const unsigned int hardware = std::thread::hardware_concurrency();
    std::vector<unsigned int> counts;
    for (unsigned int n = 1; n < hardware; n *= 2) {
        counts.push_back(n);
    }
    counts.push_back(hardware > 0 ? hardware : 1);
    return counts;
}

ankerl::nanobench::Bench MakeBench(const std::string& title) {
    ankerl::nanobench::Bench bench;
    bench.title(title)
        .warmup(3)
        .minEpochTime(100ms)
        .relative(true)
        .performanceCounters(false) // same columns on every platform
        .timeUnit(1ms, "ms");
    return bench;
}

template <typename Work>
void RunForEachThreadCount(ankerl::nanobench::Bench& bench, Work work) {
    for (unsigned int threads : ThreadCounts()) {
        Pool pool(threads);
        bench.run(std::string(Pool::kName) + " threads: " + std::to_string(threads), [&] {
            work(pool);
            pool.Wait();
        });
    }
}

void EmptyTasks() {
    auto bench = MakeBench("100,000 empty tasks");
    RunForEachThreadCount(bench, [](Pool& pool) {
        for (int i = 0; i < 100000; ++i) {
            pool.Assign([] {});
        }
    });
}

void EmptyTasksFromSeveralThreads() {
    auto bench = MakeBench("100,000 empty tasks from 4 threads");
    RunForEachThreadCount(bench, [](Pool& pool) {
        std::vector<std::thread> producers;
        for (int i = 0; i < 4; ++i) {
            producers.emplace_back([&pool] {
                for (int j = 0; j < 25000; ++j) {
                    pool.Assign([] {});
                }
            });
        }
        for (auto& producer : producers) {
            producer.join();
        }
    });
}

void NestedTasks() {
    auto bench = MakeBench("65,534 nested tasks");
    RunForEachThreadCount(bench, [](Pool& pool) { AssignTree(pool, 15); });
}

void ComputeTasks(const std::string& title, int tasks, int rounds) {
    auto bench = MakeBench(title);
    bench.run("no thread pool", [&] {
        for (int i = 0; i < tasks; ++i) {
            Compute(rounds);
        }
    });
    RunForEachThreadCount(bench, [&](Pool& pool) {
        for (int i = 0; i < tasks; ++i) {
            pool.Assign([rounds] { Compute(rounds); });
        }
    });
}

void CountPrimes() {
    // The sequence of std::mt19937 is defined by the standard : same values everywhere
    std::mt19937 random(12345);
    std::vector<std::uint32_t> values(10000);
    for (auto& value : values) {
        value = static_cast<std::uint32_t>(random());
    }
    auto bench = MakeBench("count primes 32 bit 10,000");
    bench.run("no thread pool", [&] {
        for (std::uint32_t value : values) {
            CountIfPrime(value);
        }
    });
    RunForEachThreadCount(bench, [&](Pool& pool) {
        for (std::uint32_t value : values) {
            pool.Assign([value] { CountIfPrime(value); });
        }
    });
}

} // namespace

int main() {
    std::cout << "hardware threads: " << std::thread::hardware_concurrency() << "\n";
    EmptyTasks();
    EmptyTasksFromSeveralThreads();
    NestedTasks();
    ComputeTasks("20,000 short tasks (1,000 rounds)", 20000, 1000);
    ComputeTasks("500 long tasks (100,000 rounds)", 500, 100000);
    CountPrimes();
    ankerl::nanobench::doNotOptimizeAway(g_result.load());
    return 0;
}
