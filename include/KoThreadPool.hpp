/******************************************************************************
 Copyright (c) 2017 ko jung hyun
 
 Permission is hereby granted, free of charge, to any person obtaining a copy
 of this software and associated documentation files (the "Software"), to deal
 in the Software without restriction, including without limitation the rights
 to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 copies of the Software, and to permit persons to whom the Software is
 furnished to do so, subject to the following conditions:
 
 The above copyright notice and this permission notice shall be included in
 all copies or substantial portions of the Software.

 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 THE SOFTWARE.
 *****************************************************************************/
#ifndef KOTHREADPOOL_HPP
#define KOTHREADPOOL_HPP

#include <condition_variable>
#include <cstddef>
#include <exception>
#include <functional>
#include <future>
#include <iostream>
#include <memory>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

class KoThreadPool
{
public:
    class TaskGroup; // waits for some of the tasks. See below

    KoThreadPool() = default;

    // Must not run inside a task of this pool, e.g. because the task owns the last shared_ptr.
    ~KoThreadPool() {
        if (current_pool_ == this) {
            // The worker would continue with a destroyed pool. A destructor cannot throw.
            std::cerr << "KoThreadPool: destroyed inside its own task\n";
            std::terminate();
        }
        TerminateGracefully();
    }

    KoThreadPool(const KoThreadPool&) = delete;
    KoThreadPool(KoThreadPool&&) = delete;
    KoThreadPool& operator=(const KoThreadPool&) = delete;
    KoThreadPool& operator=(KoThreadPool&&) = delete;

    bool InitThreadPool(int num_of_threads = 0) {
        int thread_count = num_of_threads;
        if (thread_count == 0) {
            const unsigned int hint = std::thread::hardware_concurrency();
            if (hint == 0) {
                std::cerr << "KoThreadPool: hardware_concurrency() unavailable; "
                             "specify a thread count.\n";
                return false;
            }
            thread_count = static_cast<int>(hint);
        }
        if (thread_count < 1){
            return false;
        }

        // Held until all workers are created. Otherwise another thread could stop the pool halfway.
        std::unique_lock<std::mutex> lock(mutex_);
        if (initialized_ || stopping_ || !workers_.empty()){
            return false;
        }
        initialized_ = true;
        stopping_ = false;
        discard_pending_ = false;
        active_tasks_ = 0;
        num_of_threads_ = thread_count;

        try {
            for (int i = 0; i < thread_count; ++i) {
                workers_.emplace_back(&KoThreadPool::WorkerThreadRoutine, this, i);
            }
        } catch (...) {
            stopping_ = true;
            discard_pending_ = true;
            initialized_ = false;
            lock.unlock();
            task_condition_.notify_all();
            JoinWorkers();
            lock.lock();
            stopping_ = false;
            discard_pending_ = false;
            num_of_threads_ = 0;
            return false;
        }
        return true;
    }

    void AssignTask(std::function<void()>& func) { EnqueueTask(func); }
    void AssignTask(const std::function<void()>& func) { EnqueueTask(func); }
    void AssignTask(std::function<void()>&& func) { EnqueueTask(std::move(func)); }

    // For callables that cannot be copied, e.g. a lambda that captures a std::unique_ptr.
    template <typename Func, typename = std::enable_if_t<
                  !std::is_lvalue_reference_v<Func> &&
                  !std::is_copy_constructible_v<Func>>>
    void AssignTask(Func&& func) {
        EnqueueTask([shared = std::make_shared<Func>(std::move(func))] { (*shared)(); });
    }

    // AssignTask(func, arg1, arg2, ...) : like std::thread, arguments are copied (or moved).
    // Use std::ref() to pass a reference. For a member function, pass the object pointer first.
    template <typename Func, typename Arg, typename... Args>
    void AssignTask(Func&& func, Arg&& arg, Args&&... args) {
        AssignTask([func = std::decay_t<Func>(std::forward<Func>(func)),
                    params = std::make_tuple(std::forward<Arg>(arg),
                                             std::forward<Args>(args)...)]() mutable {
            std::apply(std::move(func), std::move(params));
        });
    }

    // Like AssignTask(), but returns a std::future for the return value of func.
    // If func throws, get() of the future throws the same exception. If the task is discarded by
    // TerminateImmediately(), get() throws std::future_error.
    // Do not wait for the future inside another task : if all workers wait, no task can run.
    template <typename Func, typename... Args>
    [[nodiscard]] auto SubmitTask(Func&& func, Args&&... args)
        -> std::future<std::invoke_result_t<std::decay_t<Func>, std::decay_t<Args>...>> {
        using Result = std::invoke_result_t<std::decay_t<Func>, std::decay_t<Args>...>;
        // shared_ptr, because std::function needs a callable that can be copied.
        auto promise = std::make_shared<std::promise<Result>>();
        auto future = promise->get_future();
        AssignTask([promise = std::move(promise),
                    func = std::decay_t<Func>(std::forward<Func>(func)),
                    params = std::tuple<std::decay_t<Args>...>(std::forward<Args>(args)...)]() mutable {
            try {
                if constexpr (std::is_void_v<Result>) {
                    std::apply(std::move(func), std::move(params));
                    promise->set_value();
                } else {
                    promise->set_value(std::apply(std::move(func), std::move(params)));
                }
            } catch (...) {
                promise->set_exception(std::current_exception());
            }
        });
        return future;
    }

    // Runs func(i) for every i in begin <= i < end.
    // The range is divided into blocks, and each block is one task. This is much faster than
    // one task for each i if func is short. By default there are 16 blocks for each worker
    // thread, so that the work is shared well even if some calls of func take longer.
    // All blocks share one copy of func, and it is called by several threads at the same time.
    // If func throws, the other iterations still run.
    template <typename Func>
    void AssignLoop(std::size_t begin, std::size_t end, Func&& func,
                    std::size_t num_of_blocks = 0) {
        if (begin >= end) {
            return;
        }
        if (num_of_blocks == 0) {
            std::lock_guard<std::mutex> lock(mutex_);
            // If the pool is inactive, EnqueueTask() throws.
            num_of_blocks = num_of_threads_ > 0 ? static_cast<std::size_t>(num_of_threads_) * 16 : 1;
        }
        const std::size_t count = end - begin;
        if (num_of_blocks > count) {
            num_of_blocks = count;
        }
        const auto shared = std::make_shared<const std::decay_t<Func>>(std::forward<Func>(func));
        std::size_t block_begin = begin;
        for (std::size_t block = 0; block < num_of_blocks; ++block) {
            // The first blocks take one more if the range cannot be divided evenly.
            const std::size_t block_end = block_begin + count / num_of_blocks +
                                          (block < count % num_of_blocks ? 1 : 0);
            EnqueueTask([shared, block_begin, block_end] {
                RunBlock(*shared, block_begin, block_end);
            });
            block_begin = block_end;
        }
    }

    // Runs all remaining tasks, then stops the worker threads.
    // Throws std::logic_error if it is called from inside a task of this pool.
    void TerminateGracefully() { StopWorkers(false); }

    // Discards the tasks that have not started yet, then stops the worker threads.
    // Running tasks are always completed.
    // Throws std::logic_error if it is called from inside a task of this pool.
    // If the destructor of a discarded task stops this pool again, that inner call returns
    // before the worker threads are stopped.
    void TerminateImmediately() { StopWorkers(true); }

    // Blocks until all assigned tasks, including tasks assigned by running tasks, are done.
    // Must not be called from inside a task.
    void WaitAllWorkDone() {
        std::unique_lock<std::mutex> lock(mutex_);
        ++completion_waiters_;
        completion_condition_.wait(lock, [this] {
            return IsAllWorkDone();
        });
        --completion_waiters_;
    }

    std::exception_ptr GetLastTaskException() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return last_task_exception_;
    }

    void ClearLastTaskException() {
        std::lock_guard<std::mutex> lock(mutex_);
        last_task_exception_ = std::exception_ptr();
    }

private:
    // The pool that the current thread works for. nullptr if it is not a worker thread.
    inline static thread_local const KoThreadPool* current_pool_ = nullptr;

    std::queue<std::function<void()> > task_queue_;
    mutable std::mutex mutex_;
    std::condition_variable task_condition_;
    std::condition_variable completion_condition_;
    std::condition_variable stop_condition_;
    std::vector<std::thread> workers_;

    bool initialized_ = false;
    bool stopping_ = false;
    bool discard_pending_ = false;
    bool wake_pending_ = false;
    std::size_t active_tasks_ = 0;
    std::size_t idle_workers_ = 0;
    std::size_t completion_waiters_ = 0;
    std::thread::id stopping_thread_; // the thread that joins the workers. Valid while stopping_
    std::size_t stop_count_ = 0; // how many times the pool has been stopped
    int num_of_threads_ = -1;
    std::exception_ptr last_task_exception_;

    // mutex_ must be held.
    bool IsAllWorkDone() const {
        return task_queue_.empty() && active_tasks_ == 0;
    }

    // Waking a thread is expensive, so only one worker is woken at a time.
    // The woken worker wakes the next one if there are still tasks.
    // mutex_ must be held. If this returns true, the caller must call
    // task_condition_.notify_one().
    bool NeedToWakeWorker() {
        if (wake_pending_ || idle_workers_ == 0 || task_queue_.empty()) {
            return false;
        }
        wake_pending_ = true;
        return true;
    }

    template <typename Task>
    void EnqueueTask(Task&& task) {
        bool wake_worker = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!initialized_ || stopping_) {
                throw std::logic_error(
                    "KoThreadPool: cannot assign task to an inactive pool");
            }
            task_queue_.emplace(std::forward<Task>(task));
            wake_worker = NeedToWakeWorker();
        }
        if (wake_worker) {
            task_condition_.notify_one();
        }
    }

    void WorkerThreadRoutine(int index) {
        current_pool_ = this;
        std::unique_lock<std::mutex> lock(mutex_);
        for (;;) {
            while (!stopping_ && task_queue_.empty()) {
                ++idle_workers_;
                task_condition_.wait(lock);
                --idle_workers_;
                // Must be reset on every wake-up, even if there is no task left.
                // Otherwise no worker would be woken any more.
                wake_pending_ = false;
            }

            if (discard_pending_){
                return;
            }
            if (task_queue_.empty()) {
                if (stopping_) {
                    return;
                }
                continue;
            }
            std::function<void()> task = std::move(task_queue_.front());
            task_queue_.pop();
            ++active_tasks_;
            const bool wake_worker = NeedToWakeWorker();
            lock.unlock();

            if (wake_worker) {
                task_condition_.notify_one();
            }

            std::exception_ptr exception;
            try {
                task();
            } catch (...) {
                exception = std::current_exception();
            }

            // Destroy captured objects before the task is counted as done.
            task = nullptr;

            // Stays locked until the next task is taken.
            lock.lock();
            if (exception) {
                last_task_exception_ = std::move(exception);
            }
            --active_tasks_;
            if (completion_waiters_ > 0 && IsAllWorkDone()) {
                completion_condition_.notify_all();
            }
        }
    }

    template <typename Func>
    static void RunBlock(const Func& func, std::size_t begin, std::size_t end) {
        std::exception_ptr exception;
        for (std::size_t i = begin; i < end; ++i) {
            try {
                func(i);
            } catch (...) {
                exception = std::current_exception();
            }
        }
        if (exception) {
            std::rethrow_exception(exception);
        }
    }

    void StopWorkers(bool discard_pending) {
        if (current_pool_ == this) {
            // A worker cannot wait for itself.
            throw std::logic_error(
                "KoThreadPool: cannot terminate the pool from inside its own task");
        }
        std::queue<std::function<void()> > discarded;
        bool already_stopping = false;
        bool called_while_discarding = false;
        std::size_t stop_count = 0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!initialized_){
                return;
            }
            already_stopping = stopping_;
            stop_count = stop_count_;
            if (!already_stopping) {
                stopping_thread_ = std::this_thread::get_id();
            } else if (stopping_thread_ == std::this_thread::get_id()) {
                called_while_discarding = true;
            }
            stopping_ = true;
            if (discard_pending) {
                discard_pending_ = true;
                discarded.swap(task_queue_);
            }
        }
        task_condition_.notify_all();
        completion_condition_.notify_all();
        // Destroy the discarded tasks without mutex_, because a captured object may use the pool
        // in its destructor. Must be done before waiting, a running task may wait for it.
        while (!discarded.empty()){
            discarded.pop();
        }
        if (called_while_discarding) {
            // A discarded object stops the pool in its destructor. The outer call joins the workers.
            return;
        }
        if (already_stopping) {
            // Only one thread joins the workers. The others wait until it is done.
            std::unique_lock<std::mutex> lock(mutex_);
            stop_condition_.wait(lock, [this, stop_count] {
                return stop_count_ != stop_count;
            });
            return;
        }
        JoinWorkers();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            initialized_ = false;
            stopping_ = false;
            discard_pending_ = false;
            active_tasks_ = 0;
            num_of_threads_ = 0;
            ++stop_count_;
            stop_condition_.notify_all();
        }
    }

    void JoinWorkers() {
        for (auto& worker : workers_) {
            if (worker.joinable()) {
                worker.join();
            }
        }
        workers_.clear();
    }
};

// Assigns tasks to a pool, and waits for these tasks only. WaitAllWorkDone() waits for all tasks
// of the pool, also for those of other users.
// The pool must exist as long as tasks are assigned to the group.
class KoThreadPool::TaskGroup
{
public:
    explicit TaskGroup(KoThreadPool& pool) : pool_(pool) {}

    // Waits like Wait(), because the tasks may use variables of the caller.
    // Must not run inside a task of the pool while tasks of the group are not done.
    ~TaskGroup() {
        std::unique_lock<std::mutex> lock(mutex_);
        if (unfinished_tasks_ > 0 && current_pool_ == &pool_) {
            // Waiting could block forever. A destructor cannot throw.
            std::cerr << "KoThreadPool: unfinished task group destroyed inside a task\n";
            std::terminate();
        }
        WaitUntilDone(lock);
    }

    TaskGroup(const TaskGroup&) = delete;
    TaskGroup(TaskGroup&&) = delete;
    TaskGroup& operator=(const TaskGroup&) = delete;
    TaskGroup& operator=(TaskGroup&&) = delete;

    // Same as KoThreadPool::AssignTask().
    template <typename Func, typename... Args>
    void AssignTask(Func&& func, Args&&... args) {
        auto call = [func = std::decay_t<Func>(std::forward<Func>(func)),
                     params = std::make_tuple(std::forward<Args>(args)...)]() mutable {
            std::apply(std::move(func), std::move(params));
        };
        pool_.AssignTask(GroupTask<decltype(call)>{Ticket(this), std::move(call)});
    }

    // Same as KoThreadPool::AssignLoop().
    template <typename Func>
    void AssignLoop(std::size_t begin, std::size_t end, Func&& func,
                    std::size_t num_of_blocks = 0) {
        pool_.AssignLoop(begin, end,
                         GroupTask<std::decay_t<Func>>{Ticket(this), std::forward<Func>(func)},
                         num_of_blocks);
    }

    // Blocks until all tasks of this group, including tasks that they assigned to this group,
    // are done or discarded by TerminateImmediately(). The group can be used again.
    // Throws std::logic_error if it is called from inside a task of the pool.
    void Wait() {
        if (current_pool_ == &pool_) {
            // If all workers wait, no task can run.
            throw std::logic_error(
                "KoThreadPool: cannot wait for a task group from inside a task of the pool");
        }
        std::unique_lock<std::mutex> lock(mutex_);
        WaitUntilDone(lock);
    }

    // The last exception thrown by a task of this group.
    std::exception_ptr GetLastTaskException() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return last_task_exception_;
    }

private:
    // Counts a task until it is destroyed, so a discarded task is counted as done too.
    class Ticket
    {
    public:
        explicit Ticket(TaskGroup* group) : group_(group) {
            std::lock_guard<std::mutex> lock(group_->mutex_);
            ++group_->unfinished_tasks_;
        }
        // std::function needs a callable that can be copied.
        Ticket(const Ticket& other) : Ticket(other.group_) {}
        Ticket(Ticket&& other) noexcept : group_(std::exchange(other.group_, nullptr)) {}
        Ticket& operator=(const Ticket&) = delete;
        Ticket& operator=(Ticket&&) = delete;
        ~Ticket() {
            if (group_ == nullptr) {
                return;
            }
            // Notify while mutex_ is held. After that, the group may be destroyed.
            std::lock_guard<std::mutex> lock(group_->mutex_);
            if (--group_->unfinished_tasks_ == 0) {
                group_->done_condition_.notify_all();
            }
        }

        void StoreException() const {
            std::lock_guard<std::mutex> lock(group_->mutex_);
            group_->last_task_exception_ = std::current_exception();
        }

    private:
        TaskGroup* group_;
    };

    // The pool stores the exception too, so it is thrown again.
    template <typename Func>
    struct GroupTask
    {
        Ticket ticket; // declared first, so captured objects are destroyed before the task is done
        Func func;

        void operator()() {
            try {
                func();
            } catch (...) {
                ticket.StoreException();
                throw;
            }
        }
        void operator()(std::size_t i) const {
            try {
                func(i);
            } catch (...) {
                ticket.StoreException();
                throw;
            }
        }
    };

    KoThreadPool& pool_;
    mutable std::mutex mutex_;
    std::condition_variable done_condition_;
    std::size_t unfinished_tasks_ = 0;
    std::exception_ptr last_task_exception_;

    void WaitUntilDone(std::unique_lock<std::mutex>& lock) {
        done_condition_.wait(lock, [this] { return unfinished_tasks_ == 0; });
    }
};

#endif // KOTHREADPOOL_HPP
