#ifndef BS_ADAPTER_HPP
#define BS_ADAPTER_HPP

#include <utility>

#include <BS_thread_pool.hpp>

// https://github.com/bshoshany/thread-pool
struct Pool
{
    static constexpr const char* kName = "BS::thread_pool";

    explicit Pool(unsigned int threads) : pool(threads) {}

    template <typename Func>
    void Assign(Func&& func) { pool.detach_task(std::forward<Func>(func)); }

    void Wait() { pool.wait(); }

    BS::thread_pool<> pool;
};

#endif // BS_ADAPTER_HPP
