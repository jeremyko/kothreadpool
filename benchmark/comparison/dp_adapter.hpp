#ifndef DP_ADAPTER_HPP
#define DP_ADAPTER_HPP

#include <utility>

#include <thread_pool/thread_pool.h>

// https://github.com/ptsouchlos/thread-pool
// C++20 is required.
struct Pool
{
    static constexpr const char* kName = "dp::thread_pool";

    explicit Pool(unsigned int threads) : pool(threads) {}

    template <typename Func>
    void Assign(Func&& func) { pool.enqueue_detach(std::forward<Func>(func)); }

    void Wait() { pool.wait_for_tasks(); }

    dp::thread_pool<> pool;
};

#endif // DP_ADAPTER_HPP
