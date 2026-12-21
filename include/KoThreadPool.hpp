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

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <functional>
#include <iostream>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

enum ENUM_COND_VAR_RSLT
{
    COND_VAR_RSLT_TIMEOUT = 0,
    COND_VAR_RSLT_SIGNALED
};

class CondVar
{
public:
    CondVar() = default;
    ~CondVar() = default;

    void NotifyOne() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++notifications_;
        }
        condition_.notify_one();
    }

    void NotifyAll() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++notifications_;
        }
        condition_.notify_all();
    }

    void WaitForSignal() {
        std::unique_lock<std::mutex> lock(mutex_);
        condition_.wait(lock, [this] {
            return notifications_ > 0 || all_waiters_released_;
        });
        if (!all_waiters_released_ && notifications_ > 0)
            --notifications_;
    }

    ENUM_COND_VAR_RSLT WaitForSignalTimeout(int timeout_secs) {
        std::unique_lock<std::mutex> lock(mutex_);
        const bool signaled = condition_.wait_for(
            lock, std::chrono::seconds(timeout_secs), [this] {
                return notifications_ > 0 || all_waiters_released_;
            });
        if (!signaled)
            return COND_VAR_RSLT_TIMEOUT;
        if (!all_waiters_released_ && notifications_ > 0)
            --notifications_;
        return COND_VAR_RSLT_SIGNALED;
    }

    void SetAllWaitingEnd() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            all_waiters_released_ = true;
        }
        condition_.notify_all();
    }

private:
    std::mutex mutex_;
    std::condition_variable condition_;
    std::size_t notifications_ = 0;
    bool all_waiters_released_ = false;
};

class KoThreadPool
{
public:
    KoThreadPool() = default;

    ~KoThreadPool() {
        Terminate(false);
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

        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (initialized_ || stopping_ || !workers_.empty()){
                return false;
            }
            initialized_ = true;
            stopping_ = false;
            discard_pending_ = false;
            active_tasks_ = 0;
            num_of_threads_ = thread_count;
        }

        try {
            for (int i = 0; i < thread_count; ++i) {
                workers_.emplace_back(&KoThreadPool::WorkerThreadRoutine, this, i);
            }
        } catch (...) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                stopping_ = true;
                discard_pending_ = true;
                initialized_ = false;
                while (!task_queue_.empty())
                    task_queue_.pop();
            }
            task_condition_.notify_all();
            JoinWorkers();
            {
                std::lock_guard<std::mutex> lock(mutex_);
                stopping_ = false;
                discard_pending_ = false;
                num_of_threads_ = 0;
            }
            return false;
        }
        return true;
    }

    void AssignTask(std::function<void()>& func) { EnqueueTask(func); }
    void AssignTask(const std::function<void()>& func) { EnqueueTask(func); }
    void AssignTask(std::function<void()>&& func) { EnqueueTask(std::move(func)); }

    void Terminate(bool terminate_immediately = false) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!initialized_ && workers_.empty()){
                return;
            }
            stopping_ = true;
            discard_pending_ = terminate_immediately;
            if (discard_pending_) {
                while (!task_queue_.empty()){
                    task_queue_.pop();
                }
            }
        }
        task_condition_.notify_all();
        completion_condition_.notify_all();
        JoinWorkers();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            initialized_ = false;
            stopping_ = false;
            discard_pending_ = false;
            active_tasks_ = 0;
            num_of_threads_ = 0;
        }
    }


    void SetWaitingCnt(std::size_t count) {
        std::lock_guard<std::mutex> lock(mutex_);
        waiting_cnt_.store(count);
        done_cnt_.store(0);
    }

    void WaitAllWorkDone() {
        std::unique_lock<std::mutex> lock(mutex_);
        completion_condition_.wait(lock, [this] {
            return done_cnt_.load() >= waiting_cnt_.load() ||
                   (stopping_ && task_queue_.empty() && active_tasks_ == 0);
        });
    }

    std::exception_ptr GetLastTaskException() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return last_task_exception_;
    }

    void ClearLastTaskException() {
        std::lock_guard<std::mutex> lock(mutex_);
        last_task_exception_ = std::exception_ptr();
    }

    std::atomic<std::size_t> waiting_cnt_{static_cast<std::size_t>(-1)};
    std::atomic<std::size_t> done_cnt_{0};

private:
    std::queue<std::function<void()> > task_queue_;
    mutable std::mutex mutex_;
    std::condition_variable task_condition_;
    std::condition_variable completion_condition_;
    std::vector<std::thread> workers_;

    bool initialized_ = false;
    bool stopping_ = false;
    bool discard_pending_ = false;
    std::size_t active_tasks_ = 0;
    int num_of_threads_ = -1;
    std::exception_ptr last_task_exception_;

    template <typename Task>
    void EnqueueTask(Task&& task) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!initialized_ || stopping_) {
                throw std::logic_error(
                    "KoThreadPool: cannot assign task to an inactive pool");
            }
            task_queue_.emplace(std::forward<Task>(task));
        }
        task_condition_.notify_one();
    }

    void WorkerThreadRoutine(int index) {
        for (;;) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                task_condition_.wait(lock, [this] {
                    return stopping_ || !task_queue_.empty();
                });

                if (discard_pending_){
                    return;
                }
                if (task_queue_.empty()) {
                    if (stopping_) {
                        return;
                    }
                    continue;
                }
                task = std::move(task_queue_.front());
                task_queue_.pop();
                ++active_tasks_;
            }

            try {
                task();
            } catch (...) {
                std::lock_guard<std::mutex> lock(mutex_);
                last_task_exception_ = std::current_exception();
            }

            {
                std::lock_guard<std::mutex> lock(mutex_);
                --active_tasks_;
                ++done_cnt_;
            }
            completion_condition_.notify_all();
        }
    }

    void JoinWorkers() {
        for (auto& worker : workers_) {
            if (worker.joinable()) {
                if (worker.get_id() == std::this_thread::get_id()){
                    worker.detach();
                } else {
                    worker.join();
                }
            }
        }
        workers_.clear();
    }
};

#endif // KOTHREADPOOL_HPP
