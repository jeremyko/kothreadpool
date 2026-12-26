#ifndef POOL_ADAPTER_HPP
#define POOL_ADAPTER_HPP

#include <utility>

#include "KoThreadPool.hpp"

// benchmark.cpp uses the thread pool only through this struct.
// To measure another library under the same conditions, write the same struct for it.
// See "Benchmark" in README.md
struct Pool
{
    static constexpr const char* kName = "KoThreadPool";

    explicit Pool(unsigned int threads) { pool.InitThreadPool(static_cast<int>(threads)); }

    template <typename Func>
    void Assign(Func&& func) { pool.AssignTask(std::forward<Func>(func)); }

    // Must block until all assigned tasks, including nested ones, are done.
    void Wait() { pool.WaitAllWorkDone(); }

    KoThreadPool pool;
};

#endif // POOL_ADAPTER_HPP
