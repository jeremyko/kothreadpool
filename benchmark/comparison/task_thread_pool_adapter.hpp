#ifndef TASK_THREAD_POOL_ADAPTER_HPP
#define TASK_THREAD_POOL_ADAPTER_HPP

#include <utility>

#include <task_thread_pool.hpp>

// https://github.com/alugowski/task-thread-pool
struct Pool
{
    static constexpr const char* kName = "task-thread-pool";

    explicit Pool(unsigned int threads) : pool(threads) {}

    template <typename Func>
    void Assign(Func&& func) { pool.submit_detach(std::forward<Func>(func)); }

    void Wait() { pool.wait_for_tasks(); }

    task_thread_pool::task_thread_pool pool;
};

#endif // TASK_THREAD_POOL_ADAPTER_HPP
