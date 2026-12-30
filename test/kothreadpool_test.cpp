#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "KoThreadPool.hpp"

namespace {

// Keeps tasks blocked until Open() is called, so that tests do not depend on timing.
class Gate
{
public:
    void Open() { promise_.set_value(); }
    void Wait() const { future_.wait(); }

private:
    std::promise<void> promise_;
    std::shared_future<void> future_{promise_.get_future()};
};

// Returns after another thread has started to terminate the pool. Tasks assigned here are no-ops.
void WaitUntilStopping(KoThreadPool& pool) {
    for (;;) {
        try {
            pool.AssignTask([] {});
        } catch (const std::logic_error&) {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

std::string ExceptionMessage(const std::exception_ptr& exception) {
    if (!exception) {
        return "";
    }
    try {
        std::rethrow_exception(exception);
    } catch (const std::exception& e) {
        return e.what();
    } catch (...) {
        return "unknown";
    }
}

std::atomic<int> g_sum{0};

void AddTen() { g_sum += 10; }
void AddLength(const std::string& text, int times) {
    g_sum += static_cast<int>(text.size()) * times;
}
int AddAndReturn(int value) {
    g_sum += value;
    return value;
}
void AddPointee(std::unique_ptr<int> value) { g_sum += *value; }
void SetSeven(int& value) { value = 7; }
void Overloaded(int value) { g_sum += value; }
void Overloaded(const std::string&) { g_sum += 1000; }

class MyClass
{
public:
    void Work() { sum_ += 1; }
    void WorkWithArgs(int a, int b, int c) { sum_ += a + b + c; }
    void ConstWork(int a) const { sum_ += a; }
    int Sum() const { return sum_; }

private:
    mutable std::atomic<int> sum_{0};
};

class AssignTaskTest : public ::testing::Test
{
protected:
    void SetUp() override {
        g_sum = 0;
        ASSERT_TRUE(pool_.InitThreadPool(4));
    }

    KoThreadPool pool_;
};

} // namespace

///////////////////////////////////////////////////////////////////////////////
// Basic usage : ways to assign a task

TEST_F(AssignTaskTest, FreeFunction) {
    pool_.AssignTask(AddTen);
    pool_.AssignTask(&AddTen);
    pool_.WaitAllWorkDone();
    EXPECT_EQ(g_sum, 20);
}

TEST_F(AssignTaskTest, FreeFunctionWithArguments) {
    pool_.AssignTask(AddLength, "abc", 2);
    pool_.WaitAllWorkDone();
    EXPECT_EQ(g_sum, 6);
}

TEST_F(AssignTaskTest, MemberFunction) {
    MyClass object;
    pool_.AssignTask(&MyClass::Work, &object);
    pool_.AssignTask(&MyClass::WorkWithArgs, &object, 1, 2, 3);
    pool_.AssignTask(&MyClass::ConstWork, &object, 10);
    pool_.WaitAllWorkDone();
    EXPECT_EQ(object.Sum(), 17);
}

TEST_F(AssignTaskTest, MemberFunctionWithSharedPtr) {
    auto object = std::make_shared<MyClass>();
    pool_.AssignTask(&MyClass::WorkWithArgs, object, 1, 2, 3);
    pool_.WaitAllWorkDone();
    EXPECT_EQ(object->Sum(), 6);
}

TEST_F(AssignTaskTest, Lambda) {
    int result = 0;
    pool_.AssignTask([&result] { result = 5; });
    pool_.WaitAllWorkDone();
    EXPECT_EQ(result, 5);
}

TEST_F(AssignTaskTest, LambdaWithArguments) {
    pool_.AssignTask([](int a, int b) { g_sum += a * b; }, 3, 4);
    pool_.WaitAllWorkDone();
    EXPECT_EQ(g_sum, 12);
}

TEST_F(AssignTaskTest, StdFunction) {
    std::function<void()> func = [] { ++g_sum; };
    const std::function<void()> const_func = func;
    pool_.AssignTask(func);
    pool_.AssignTask(const_func);
    pool_.AssignTask(func); // still usable, it was copied
    pool_.AssignTask(std::move(func));
    pool_.WaitAllWorkDone();
    EXPECT_EQ(g_sum, 4);
}

TEST_F(AssignTaskTest, StdBind) {
    MyClass object;
    pool_.AssignTask(std::bind(&MyClass::WorkWithArgs, &object, 1, 1, 1));
    pool_.WaitAllWorkDone();
    EXPECT_EQ(object.Sum(), 3);
}

TEST_F(AssignTaskTest, ReturnValueIsIgnored) {
    pool_.AssignTask(AddAndReturn, 3);
    pool_.AssignTask([] { return AddAndReturn(4); });
    pool_.WaitAllWorkDone();
    EXPECT_EQ(g_sum, 7);
}

TEST_F(AssignTaskTest, OverloadedFunctionThroughLambda) {
    pool_.AssignTask([] { Overloaded(5); });
    pool_.AssignTask([] { Overloaded("text"); });
    pool_.WaitAllWorkDone();
    EXPECT_EQ(g_sum, 1005);
}

TEST_F(AssignTaskTest, ArgumentsAreCopiedWhenAssigned) {
    Gate gate;
    std::string text = "abc";
    std::string received;
    pool_.AssignTask([&](const std::string& value) {
        gate.Wait();
        received = value;
    }, text);
    text = "changed";
    gate.Open();
    pool_.WaitAllWorkDone();
    EXPECT_EQ(received, "abc");
}

TEST_F(AssignTaskTest, StdRefPassesReference) {
    int value = 0;
    pool_.AssignTask(SetSeven, std::ref(value));
    pool_.WaitAllWorkDone();
    EXPECT_EQ(value, 7);
}

TEST_F(AssignTaskTest, MoveOnlyArgument) {
    pool_.AssignTask(AddPointee, std::make_unique<int>(9));
    pool_.WaitAllWorkDone();
    EXPECT_EQ(g_sum, 9);
}

TEST_F(AssignTaskTest, MoveOnlyLambda) {
    auto first = std::make_unique<int>(3);
    auto second = std::make_unique<int>(4);
    pool_.AssignTask([value = std::move(first)] { g_sum += *value; });
    auto task = [value = std::move(second)]() mutable {
        g_sum += *value;
        value.reset();
    };
    pool_.AssignTask(std::move(task));
    pool_.WaitAllWorkDone();
    EXPECT_EQ(g_sum, 7);
}

TEST_F(AssignTaskTest, CapturedObjectIsDestroyedOnce) {
    struct Counter
    {
        explicit Counter(std::atomic<int>& count) : count_(count) {}
        ~Counter() { ++count_; }
        std::atomic<int>& count_;
    };
    std::atomic<int> destroyed{0};
    pool_.AssignTask([value = std::make_unique<Counter>(destroyed)] {});
    pool_.TerminateGracefully();
    EXPECT_EQ(destroyed, 1);
}

///////////////////////////////////////////////////////////////////////////////
// SubmitTask

class SubmitTaskTest : public AssignTaskTest {};

TEST_F(SubmitTaskTest, ReturnsValue) {
    auto future = pool_.SubmitTask(AddAndReturn, 5);
    EXPECT_EQ(5, future.get());
    EXPECT_EQ(5, g_sum);
}

TEST_F(SubmitTaskTest, VoidFunction) {
    std::future<void> future = pool_.SubmitTask(AddTen);
    future.get();
    EXPECT_EQ(10, g_sum);
}

TEST_F(SubmitTaskTest, MemberFunction) {
    const std::string text = "hello";
    EXPECT_EQ(5u, pool_.SubmitTask(&std::string::length, &text).get());
}

TEST_F(SubmitTaskTest, StdRefAndReturnedReference) {
    int value = 0;
    pool_.SubmitTask(SetSeven, std::ref(value)).get();
    EXPECT_EQ(7, value);
    int& returned = pool_.SubmitTask([&value]() -> int& { return value; }).get();
    EXPECT_EQ(&value, &returned);
}

TEST_F(SubmitTaskTest, MoveOnlyArgumentCaptureAndResult) {
    pool_.SubmitTask(AddPointee, std::make_unique<int>(3)).get();
    EXPECT_EQ(3, g_sum);
    auto future = pool_.SubmitTask(
        [value = std::make_unique<int>(4)]() mutable { return std::move(value); });
    EXPECT_EQ(4, *future.get());
}

TEST_F(SubmitTaskTest, ExceptionIsThrownByGet) {
    auto future = pool_.SubmitTask([]() -> int { throw std::runtime_error("failed"); });
    EXPECT_THROW(future.get(), std::runtime_error);
    pool_.WaitAllWorkDone();
    EXPECT_FALSE(pool_.GetLastTaskException());
}

TEST_F(SubmitTaskTest, FuturesAreReadyAfterWaitAllWorkDone) {
    std::vector<std::future<int>> futures;
    for (int i = 0; i < 1000; ++i) {
        futures.push_back(pool_.SubmitTask([i] { return i; }));
    }
    pool_.WaitAllWorkDone();
    for (int i = 0; i < 1000; ++i) {
        ASSERT_EQ(std::future_status::ready, futures[i].wait_for(std::chrono::seconds(0)));
        EXPECT_EQ(i, futures[i].get());
    }
}

TEST_F(SubmitTaskTest, CapturedObjectIsDestroyedBeforeFutureIsRead) {
    auto captured = std::make_shared<int>(1);
    auto future = pool_.SubmitTask([captured] { return *captured; });
    pool_.WaitAllWorkDone();
    EXPECT_EQ(1, captured.use_count());
    EXPECT_EQ(1, future.get());
}

TEST(SubmitTaskLifecycleTest, DiscardedTaskBreaksThePromise) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    Gate started;
    Gate gate;
    auto running = pool.SubmitTask([&] {
        started.Open();
        gate.Wait();
        return 1;
    });
    started.Wait();
    auto discarded = pool.SubmitTask([] { return 2; });

    std::thread terminator([&pool] { pool.TerminateImmediately(); });
    WaitUntilStopping(pool);
    gate.Open();
    terminator.join();

    EXPECT_EQ(1, running.get());
    EXPECT_THROW(discarded.get(), std::future_error);
}

TEST(SubmitTaskLifecycleTest, InactivePoolThrows) {
    KoThreadPool pool;
    EXPECT_THROW((void)pool.SubmitTask([] { return 1; }), std::logic_error);
}

///////////////////////////////////////////////////////////////////////////////
// AssignLoop

class AssignLoopTest : public AssignTaskTest {};

TEST_F(AssignLoopTest, EveryIndexRunsExactlyOnce) {
    for (std::size_t count : {1, 2, 7, 63, 64, 65, 1000}) {
        for (std::size_t blocks : {0, 1, 3, 64, 5000}) { // 0 : default
            std::vector<std::atomic<int>> runs(count + 20);
            pool_.AssignLoop(10, 10 + count, [&](std::size_t i) { ++runs[i]; }, blocks);
            pool_.WaitAllWorkDone();
            for (std::size_t i = 0; i < runs.size(); ++i) {
                const int expected = (i >= 10 && i < 10 + count) ? 1 : 0;
                ASSERT_EQ(runs[i], expected) << "count " << count << " blocks " << blocks
                                             << " index " << i;
            }
        }
    }
}

TEST_F(AssignLoopTest, EmptyRangeDoesNothing) {
    std::atomic<int> count{0};
    pool_.AssignLoop(0, 0, [&](std::size_t) { ++count; });
    pool_.AssignLoop(5, 5, [&](std::size_t) { ++count; }, 3);
    pool_.AssignLoop(5, 4, [&](std::size_t) { ++count; });
    pool_.WaitAllWorkDone();
    EXPECT_EQ(count, 0);
}

TEST_F(AssignLoopTest, MoveOnlyCaptureIsShared) {
    std::atomic<int> sum{0};
    pool_.AssignLoop(0, 100, [&sum, value = std::make_unique<int>(3)](std::size_t) {
        sum += *value;
    });
    pool_.WaitAllWorkDone();
    EXPECT_EQ(sum, 300);
}

TEST_F(AssignLoopTest, CapturedObjectIsDestroyedBeforeWaitReturns) {
    auto object = std::make_shared<int>(1);
    std::weak_ptr<int> weak = object;
    pool_.AssignLoop(0, 100, [object = std::move(object)](std::size_t) {});
    pool_.WaitAllWorkDone();
    EXPECT_TRUE(weak.expired());
}

TEST_F(AssignLoopTest, FromRunningTask) {
    std::atomic<int> count{0};
    pool_.AssignTask([&] {
        pool_.AssignLoop(0, 1000, [&](std::size_t) { ++count; });
    });
    pool_.WaitAllWorkDone();
    EXPECT_EQ(count, 1000);
}

TEST_F(AssignLoopTest, OtherIterationsRunAfterException) {
    std::atomic<int> count{0};
    pool_.AssignLoop(0, 100, [&](std::size_t i) {
        if (i == 30) {
            throw std::runtime_error("30");
        }
        ++count;
    }, 2);
    pool_.WaitAllWorkDone();
    EXPECT_EQ(count, 99);
    EXPECT_EQ(ExceptionMessage(pool_.GetLastTaskException()), "30");
}

TEST_F(AssignLoopTest, InactivePoolThrows) {
    KoThreadPool pool;
    EXPECT_THROW(pool.AssignLoop(0, 10, [](std::size_t) {}), std::logic_error);
    pool_.TerminateGracefully();
    EXPECT_THROW(pool_.AssignLoop(0, 10, [](std::size_t) {}), std::logic_error);
}

TEST(AssignLoopSingleThreadTest, KeepsOrder) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    std::vector<std::size_t> order;
    pool.AssignLoop(0, 1000, [&](std::size_t i) { order.push_back(i); });
    pool.WaitAllWorkDone();
    std::vector<std::size_t> expected(1000);
    std::iota(expected.begin(), expected.end(), std::size_t{0});
    EXPECT_EQ(order, expected);
}

TEST(AssignLoopSingleThreadTest, TerminateImmediatelyCompletesTheRunningBlock) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    Gate started;
    Gate gate;
    std::atomic<int> count{0};
    pool.AssignLoop(0, 100, [&](std::size_t i) {
        if (i == 0) {
            started.Open();
            gate.Wait();
        }
        ++count;
    }, 10);
    started.Wait();
    std::thread terminator([&] { pool.TerminateImmediately(); });
    WaitUntilStopping(pool);
    gate.Open();
    terminator.join();
    EXPECT_EQ(count, 10); // the other 9 blocks are discarded
}

///////////////////////////////////////////////////////////////////////////////
// TaskGroup

class TaskGroupTest : public AssignTaskTest {};

TEST_F(TaskGroupTest, WaysToAssignATask) {
    MyClass object;
    int value = 0;
    std::function<void()> function = AddTen;
    KoThreadPool::TaskGroup group(pool_);
    group.AssignTask(AddTen);
    group.AssignTask(function);
    group.AssignTask(AddLength, "abc", 2);
    group.AssignTask(AddPointee, std::make_unique<int>(5));
    group.AssignTask([pointer = std::make_unique<int>(3)] { g_sum += *pointer; });
    group.AssignTask(&MyClass::WorkWithArgs, &object, 1, 2, 3);
    group.AssignTask(SetSeven, std::ref(value));
    group.Wait();
    EXPECT_EQ(g_sum, 34);
    EXPECT_EQ(object.Sum(), 6);
    EXPECT_EQ(value, 7);
    EXPECT_FALSE(group.GetLastTaskException());
}

TEST_F(TaskGroupTest, WaitsForItsOwnTasksOnly) {
    Gate gate;
    std::atomic<int> count{0};
    pool_.AssignTask([&] { gate.Wait(); });
    KoThreadPool::TaskGroup blocked(pool_);
    blocked.AssignTask([&] { gate.Wait(); });
    {
        KoThreadPool::TaskGroup group(pool_);
        for (int i = 0; i < 100; ++i) {
            group.AssignTask([&] { ++count; });
        }
        group.Wait(); // hangs if it waits for the other tasks
        EXPECT_EQ(count, 100);
    }
    gate.Open();
    pool_.WaitAllWorkDone(); // the tasks use gate
}

TEST_F(TaskGroupTest, WaitsForRunningTask) {
    KoThreadPool::TaskGroup group(pool_);
    std::atomic<bool> done{false};
    group.AssignTask([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        done = true;
    });
    group.Wait();
    EXPECT_TRUE(done);
}

TEST_F(TaskGroupTest, EmptyGroupDoesNotWait) {
    KoThreadPool::TaskGroup group(pool_);
    group.Wait();
    group.AssignLoop(5, 5, [](std::size_t) {});
    group.Wait();
}

TEST_F(TaskGroupTest, CanBeUsedAgain) {
    KoThreadPool::TaskGroup group(pool_);
    std::atomic<int> count{0};
    for (int round = 1; round <= 1000; ++round) {
        for (int i = 0; i < 5; ++i) {
            group.AssignTask([&] { ++count; });
        }
        group.Wait();
        ASSERT_EQ(count, round * 5);
    }
}

TEST_F(TaskGroupTest, CreateAndDestroyRepeatedly) {
    for (int round = 0; round < 5000; ++round) {
        std::atomic<int> count{0};
        {
            KoThreadPool::TaskGroup group(pool_);
            group.AssignTask([&] { ++count; });
            group.AssignTask([&] { ++count; });
        } // the destructor waits
        ASSERT_EQ(count, 2);
    }
}

TEST_F(TaskGroupTest, AssignLoop) {
    std::vector<std::atomic<int>> runs(1000);
    KoThreadPool::TaskGroup group(pool_);
    group.AssignLoop(0, runs.size(), [&, one = std::make_unique<int>(1)](std::size_t i) {
        runs[i] += *one;
    });
    group.Wait();
    for (const auto& run : runs) {
        ASSERT_EQ(run, 1);
    }
}

TEST_F(TaskGroupTest, WaitsForNestedTasks) {
    KoThreadPool::TaskGroup group(pool_);
    std::atomic<int> count{0};
    for (int i = 0; i < 10; ++i) {
        group.AssignTask([&] {
            for (int j = 0; j < 10; ++j) {
                group.AssignTask([&] {
                    group.AssignLoop(0, 10, [&](std::size_t) { ++count; });
                });
            }
        });
    }
    group.Wait();
    EXPECT_EQ(count, 1000);
}

TEST_F(TaskGroupTest, CapturedObjectIsDestroyedBeforeWaitReturns) {
    for (int round = 0; round < 1000; ++round) {
        auto object = std::make_shared<int>(1);
        std::weak_ptr<int> weak = object;
        KoThreadPool::TaskGroup group(pool_);
        group.AssignTask([object] {});
        group.AssignLoop(0, 10, [object = std::move(object)](std::size_t) {});
        group.Wait();
        ASSERT_TRUE(weak.expired());
    }
}

TEST_F(TaskGroupTest, SeveralThreadsShareThePool) {
    std::atomic<int> wrong{0};
    std::vector<std::thread> users;
    for (int user = 0; user < 4; ++user) {
        users.emplace_back([&] {
            for (int round = 0; round < 200; ++round) {
                std::atomic<int> count{0};
                KoThreadPool::TaskGroup group(pool_);
                for (int i = 0; i < 10; ++i) {
                    group.AssignTask([&] { ++count; });
                }
                group.Wait();
                if (count != 10) {
                    ++wrong;
                }
            }
        });
    }
    for (auto& user : users) {
        user.join();
    }
    EXPECT_EQ(wrong, 0);
}

TEST_F(TaskGroupTest, ExceptionIsStoredInItsGroup) {
    KoThreadPool::TaskGroup group(pool_);
    KoThreadPool::TaskGroup loop_group(pool_);
    KoThreadPool::TaskGroup other(pool_);
    std::atomic<int> count{0};
    group.AssignTask([] { throw std::runtime_error("task"); });
    group.Wait();
    loop_group.AssignLoop(0, 100, [&](std::size_t i) {
        if (i == 30) {
            throw std::runtime_error("loop");
        }
        ++count;
    });
    loop_group.Wait();
    other.AssignTask([] {});
    other.Wait();
    EXPECT_EQ(ExceptionMessage(group.GetLastTaskException()), "task");
    EXPECT_EQ(ExceptionMessage(loop_group.GetLastTaskException()), "loop");
    EXPECT_EQ(count, 99);
    EXPECT_FALSE(other.GetLastTaskException());
    pool_.WaitAllWorkDone();
    EXPECT_EQ(ExceptionMessage(pool_.GetLastTaskException()), "loop");
}

TEST_F(TaskGroupTest, WaitFromRunningTaskThrows) {
    KoThreadPool::TaskGroup group(pool_);
    EXPECT_THROW(pool_.SubmitTask([&] { group.Wait(); }).get(), std::logic_error);
    group.AssignTask([&] { group.Wait(); });
    group.Wait();
    EXPECT_TRUE(group.GetLastTaskException());
}

TEST_F(TaskGroupTest, TaskCanWaitForAGroupOfAnotherPool) {
    KoThreadPool other;
    ASSERT_TRUE(other.InitThreadPool(1));
    std::atomic<int> count{0};
    pool_.SubmitTask([&] {
        KoThreadPool::TaskGroup group(other);
        group.AssignTask([&] { ++count; });
        group.Wait();
    }).get();
    EXPECT_EQ(count, 1);
}

TEST_F(TaskGroupTest, InactivePoolThrows) {
    pool_.TerminateGracefully();
    KoThreadPool::TaskGroup group(pool_);
    EXPECT_THROW(group.AssignTask([] {}), std::logic_error);
    EXPECT_THROW(group.AssignLoop(0, 10, [](std::size_t) {}), std::logic_error);
    group.Wait(); // hangs if the rejected tasks are counted
}

TEST(TaskGroupLifecycleTest, DiscardedTasksAreDone) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    Gate started, gate;
    std::atomic<int> count{0};
    pool.AssignTask([&] {
        started.Open();
        gate.Wait();
    });
    started.Wait();
    KoThreadPool::TaskGroup group(pool);
    for (int i = 0; i < 10; ++i) {
        group.AssignTask([&] { ++count; });
    }
    group.AssignLoop(0, 10, [&](std::size_t) { ++count; });
    std::thread terminator([&] { pool.TerminateImmediately(); });
    group.Wait(); // hangs if the discarded tasks are still counted
    gate.Open();
    terminator.join();
    EXPECT_EQ(count, 0);
}

TEST(TaskGroupLifecycleTest, PoolCanBeDestroyedBeforeTheGroup) {
    auto pool = std::make_unique<KoThreadPool>();
    ASSERT_TRUE(pool->InitThreadPool(2));
    std::atomic<int> count{0};
    KoThreadPool::TaskGroup group(*pool);
    for (int i = 0; i < 100; ++i) {
        group.AssignTask([&] { ++count; });
    }
    pool.reset();
    group.Wait();
    EXPECT_EQ(count, 100);
}

TEST(TaskGroupDeathTest, UnfinishedGroupDestroyedInsideTaskAborts) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH({
        KoThreadPool pool;
        pool.InitThreadPool(1);
        pool.AssignTask([&pool] {
            KoThreadPool::TaskGroup group(pool);
            group.AssignTask([] {});
        });
        pool.WaitAllWorkDone();
    }, "unfinished task group destroyed inside a task");
}

///////////////////////////////////////////////////////////////////////////////
// WaitAllWorkDone

TEST(WaitTest, ReturnsWhenNothingIsAssigned) {
    KoThreadPool pool;
    pool.WaitAllWorkDone(); // before InitThreadPool
    ASSERT_TRUE(pool.InitThreadPool(2));
    pool.WaitAllWorkDone();
    pool.WaitAllWorkDone();
    pool.TerminateGracefully();
    pool.WaitAllWorkDone(); // after termination
}

TEST(WaitTest, WaitsForRunningTask) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(2));
    std::atomic<bool> done{false};
    pool.AssignTask([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        done = true;
    });
    pool.WaitAllWorkDone();
    EXPECT_TRUE(done);
}

TEST(WaitTest, DoesNotReturnWhileTaskIsRunning) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(2));
    Gate gate;
    pool.AssignTask([&] { gate.Wait(); });
    auto waiter = std::async(std::launch::async, [&] { pool.WaitAllWorkDone(); });
    EXPECT_EQ(waiter.wait_for(std::chrono::milliseconds(100)), std::future_status::timeout);
    gate.Open();
    waiter.get();
}

TEST(WaitTest, CapturedObjectIsDestroyedBeforeReturn) {
    struct SlowToDestroy
    {
        explicit SlowToDestroy(std::atomic<bool>& destroyed) : destroyed_(destroyed) {}
        ~SlowToDestroy() {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            destroyed_ = true;
        }
        std::atomic<bool>& destroyed_;
    };
    std::atomic<bool> destroyed{false};
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(2));
    pool.AssignTask([object = std::make_unique<SlowToDestroy>(destroyed)] {});
    pool.WaitAllWorkDone();
    EXPECT_TRUE(destroyed);
}

TEST(WaitTest, RepeatedBatches) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(4));
    std::atomic<int> count{0};
    for (int batch = 1; batch <= 2000; ++batch) {
        for (int i = 0; i < 7; ++i) {
            pool.AssignTask([&] { ++count; });
        }
        pool.WaitAllWorkDone();
        ASSERT_EQ(count, batch * 7);
    }
}

TEST(WaitTest, SeveralThreadsCanWait) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(4));
    for (int round = 0; round < 200; ++round) {
        std::atomic<int> count{0};
        std::atomic<int> returned_early{0};
        for (int i = 0; i < 20; ++i) {
            pool.AssignTask([&] { ++count; });
        }
        std::vector<std::thread> waiters;
        for (int i = 0; i < 4; ++i) {
            waiters.emplace_back([&] {
                pool.WaitAllWorkDone();
                if (count != 20) {
                    ++returned_early;
                }
            });
        }
        for (auto& waiter : waiters) {
            waiter.join();
        }
        ASSERT_EQ(returned_early, 0);
    }
}

TEST(WaitTest, WaitsForNestedTasks) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(4));
    std::atomic<int> count{0};
    std::function<void(int)> node = [&](int depth) {
        ++count;
        if (depth > 0) {
            pool.AssignTask([&node, depth] { node(depth - 1); });
            pool.AssignTask([&node, depth] { node(depth - 1); });
        }
    };
    for (int round = 1; round <= 50; ++round) {
        pool.AssignTask([&node] { node(8); });
        pool.WaitAllWorkDone();
        ASSERT_EQ(count, round * 511); // 2^9 - 1 nodes
    }
}

// See "assigning tasks from another thread" in README.md
TEST(WaitTest, ProducerThreadJoinedBeforeWait) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(4));
    std::atomic<int> count{0};
    pool.AssignTask([&] { ++count; });
    std::thread producer([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        pool.AssignTask([&] { ++count; });
    });
    producer.join();
    pool.WaitAllWorkDone();
    EXPECT_EQ(count, 2);
}

TEST(WaitTest, SeveralProducerThreads) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(4));
    std::atomic<int> count{0};
    std::vector<std::thread> producers;
    for (int i = 0; i < 4; ++i) {
        producers.emplace_back([&] {
            for (int j = 0; j < 5000; ++j) {
                pool.AssignTask([&] { ++count; });
            }
        });
    }
    for (auto& producer : producers) {
        producer.join();
    }
    pool.WaitAllWorkDone();
    EXPECT_EQ(count, 20000);
}

///////////////////////////////////////////////////////////////////////////////
// InitThreadPool, TerminateGracefully, TerminateImmediately

TEST(LifecycleTest, DefaultThreadCount) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool());
    std::atomic<int> count{0};
    pool.AssignTask([&] { ++count; });
    pool.WaitAllWorkDone();
    EXPECT_EQ(count, 1);
}

TEST(LifecycleTest, NegativeThreadCountFails) {
    KoThreadPool pool;
    EXPECT_FALSE(pool.InitThreadPool(-1));
    EXPECT_TRUE(pool.InitThreadPool(1)); // can be retried
}

TEST(LifecycleTest, SecondInitFails) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(2));
    EXPECT_FALSE(pool.InitThreadPool(2));
    std::atomic<int> count{0};
    pool.AssignTask([&] { ++count; }); // the pool still works
    pool.WaitAllWorkDone();
    EXPECT_EQ(count, 1);
}

TEST(LifecycleTest, AssignTaskOnInactivePoolThrows) {
    KoThreadPool pool;
    EXPECT_THROW(pool.AssignTask([] {}), std::logic_error);
    ASSERT_TRUE(pool.InitThreadPool(1));
    pool.TerminateGracefully();
    EXPECT_THROW(pool.AssignTask([] {}), std::logic_error);
}

TEST(LifecycleTest, TerminateWithoutInit) {
    KoThreadPool pool;
    pool.TerminateGracefully();
    pool.TerminateImmediately();
}

TEST(LifecycleTest, TerminateTwice) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(2));
    pool.TerminateGracefully();
    pool.TerminateGracefully();
}

TEST(LifecycleTest, CanBeInitializedAgainAfterTerminate) {
    KoThreadPool pool;
    std::atomic<int> count{0};
    for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(pool.InitThreadPool(2));
        pool.AssignTask([&] { ++count; });
        pool.WaitAllWorkDone();
        pool.TerminateGracefully();

        ASSERT_TRUE(pool.InitThreadPool(2));
        pool.AssignTask([&] { ++count; });
        pool.WaitAllWorkDone();
        pool.TerminateImmediately();
    }
    EXPECT_EQ(count, 6);
}

TEST(LifecycleTest, TerminateGracefullyRunsRemainingTasks) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    std::atomic<int> count{0};
    for (int i = 0; i < 100; ++i) {
        pool.AssignTask([&] {
            std::this_thread::sleep_for(std::chrono::microseconds(100));
            ++count;
        });
    }
    pool.TerminateGracefully();
    EXPECT_EQ(count, 100);
}

TEST(LifecycleTest, DestructorRunsRemainingTasks) {
    std::atomic<int> count{0};
    {
        KoThreadPool pool;
        ASSERT_TRUE(pool.InitThreadPool(2));
        for (int i = 0; i < 100; ++i) {
            pool.AssignTask([&] { ++count; });
        }
    }
    EXPECT_EQ(count, 100);
}

TEST(LifecycleTest, TerminateImmediatelyDiscardsPendingTasks) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    Gate started, gate;
    std::atomic<bool> running_task_done{false};
    std::atomic<int> pending_done{0};
    pool.AssignTask([&] {
        started.Open();
        gate.Wait();
        running_task_done = true;
    });
    started.Wait();
    for (int i = 0; i < 10; ++i) {
        pool.AssignTask([&] { ++pending_done; });
    }
    std::thread terminator([&] { pool.TerminateImmediately(); });
    WaitUntilStopping(pool);
    gate.Open();
    terminator.join();
    EXPECT_TRUE(running_task_done);
    EXPECT_EQ(pending_done, 0);
}

TEST(LifecycleTest, TerminateImmediatelyReleasesWaiter) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    Gate started, gate;
    pool.AssignTask([&] {
        started.Open();
        gate.Wait();
    });
    started.Wait();
    for (int i = 0; i < 10; ++i) {
        pool.AssignTask([] {});
    }
    std::thread waiter([&] { pool.WaitAllWorkDone(); });
    std::thread terminator([&] { pool.TerminateImmediately(); });
    WaitUntilStopping(pool);
    gate.Open();
    terminator.join();
    waiter.join(); // hangs if the waiter is not released
}

TEST(LifecycleTest, AssignTaskFromRunningTaskWhileTerminatingThrows) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    Gate gate;
    std::atomic<bool> thrown{false};
    pool.AssignTask([&] {
        gate.Wait();
        try {
            pool.AssignTask([] {});
        } catch (const std::logic_error&) {
            thrown = true;
        }
    });
    std::thread terminator([&] { pool.TerminateGracefully(); });
    WaitUntilStopping(pool);
    gate.Open();
    terminator.join();
    EXPECT_TRUE(thrown);
}

TEST(LifecycleTest, TerminateFromRunningTaskThrows) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(2));
    EXPECT_THROW(pool.SubmitTask([&] { pool.TerminateGracefully(); }).get(), std::logic_error);
    EXPECT_THROW(pool.SubmitTask([&] { pool.TerminateImmediately(); }).get(), std::logic_error);
    pool.AssignTask([&] { pool.TerminateGracefully(); });
    pool.WaitAllWorkDone();
    EXPECT_TRUE(pool.GetLastTaskException());

    std::atomic<int> count{0};
    pool.AssignTask([&] { ++count; }); // the pool still works
    pool.WaitAllWorkDone();
    EXPECT_EQ(count, 1);
}

TEST(LifecycleTest, TaskCanTerminateAnotherPool) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    std::atomic<int> count{0};
    pool.SubmitTask([&] {
        KoThreadPool other;
        other.InitThreadPool(2);
        other.AssignTask([&] { ++count; });
        other.TerminateGracefully();
    }).get();
    EXPECT_EQ(count, 1);
}

TEST(LifecycleDeathTest, DestroyedInsideTaskAborts) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH({
        Gate gate;
        auto pool = std::make_shared<KoThreadPool>();
        pool->InitThreadPool(2);
        pool->AssignTask([&gate, pool] { gate.Wait(); });
        pool.reset(); // now the task is the last owner
        gate.Open();
        std::this_thread::sleep_for(std::chrono::seconds(5));
    }, "destroyed inside its own task");
}

TEST(LifecycleTest, SeveralThreadsCanTerminate) {
    KoThreadPool pool;
    std::atomic<int> count{0};
    for (int round = 1; round <= 200; ++round) {
        ASSERT_TRUE(pool.InitThreadPool(4));
        for (int i = 0; i < 20; ++i) {
            pool.AssignTask([&] { ++count; });
        }
        std::atomic<int> returned_early{0};
        std::vector<std::thread> terminators;
        for (int i = 0; i < 4; ++i) {
            terminators.emplace_back([&] {
                pool.TerminateGracefully();
                if (count != round * 20) {
                    ++returned_early;
                }
            });
        }
        for (auto& terminator : terminators) {
            terminator.join();
        }
        ASSERT_EQ(returned_early, 0);
    }
}

TEST(LifecycleTest, TerminateImmediatelyWhileTerminatingGracefully) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    Gate started, gate;
    std::atomic<int> pending_done{0};
    pool.AssignTask([&] {
        started.Open();
        gate.Wait();
    });
    started.Wait();
    auto pending = pool.SubmitTask([&] { ++pending_done; });
    std::thread graceful([&] { pool.TerminateGracefully(); });
    WaitUntilStopping(pool);
    std::thread immediate([&] { pool.TerminateImmediately(); });
    pending.wait(); // ready when the task is discarded
    gate.Open();
    graceful.join();
    immediate.join();
    EXPECT_EQ(pending_done, 0);
    EXPECT_THROW(pending.get(), std::future_error);
}

TEST(LifecycleTest, DiscardedObjectCanUseThePool) {
    struct UsesPool
    {
        UsesPool(KoThreadPool& pool, std::atomic<bool>& destroyed)
            : pool_(pool), destroyed_(destroyed) {}
        ~UsesPool() {
            pool_.ClearLastTaskException();
            destroyed_ = true;
        }
        KoThreadPool& pool_;
        std::atomic<bool>& destroyed_;
    };
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    Gate started, gate;
    std::atomic<bool> destroyed{false};
    pool.AssignTask([&] {
        started.Open();
        gate.Wait();
    });
    started.Wait();
    pool.AssignTask([object = std::make_unique<UsesPool>(pool, destroyed)] {});
    std::thread terminator([&] { pool.TerminateImmediately(); });
    WaitUntilStopping(pool);
    gate.Open();
    terminator.join();
    EXPECT_TRUE(destroyed);
}

TEST(LifecycleTest, DiscardedObjectCanTerminateThePool) {
    struct StopsPool
    {
        StopsPool(KoThreadPool& pool, bool immediately) : pool_(pool), immediately_(immediately) {}
        ~StopsPool() {
            if (immediately_) {
                pool_.TerminateImmediately();
            } else {
                pool_.TerminateGracefully();
            }
        }
        KoThreadPool& pool_;
        bool immediately_;
    };
    KoThreadPool pool;
    for (bool immediately : {false, true}) {
        ASSERT_TRUE(pool.InitThreadPool(1));
        Gate started, gate;
        std::atomic<bool> running_task_done{false};
        pool.AssignTask([&] {
            started.Open();
            gate.Wait();
            running_task_done = true;
        });
        started.Wait();
        pool.AssignTask([object = std::make_unique<StopsPool>(pool, immediately)] {});
        std::thread terminator([&] {
            pool.TerminateImmediately(); // hangs if it waits for itself
            EXPECT_TRUE(running_task_done);
        });
        WaitUntilStopping(pool);
        gate.Open();
        terminator.join();
    }
}

TEST(LifecycleTest, TerminateWhileAnotherThreadInitializes) {
    for (int round = 0; round < 500; ++round) {
        KoThreadPool pool;
        std::atomic<bool> start{false};
        std::thread initializer([&] {
            while (!start) {}
            EXPECT_TRUE(pool.InitThreadPool(8));
        });
        std::thread terminator([&] {
            while (!start) {}
            for (int i = 0; i < 20; ++i) {
                pool.TerminateGracefully();
            }
        });
        start = true;
        initializer.join();
        terminator.join();
    }
}

///////////////////////////////////////////////////////////////////////////////
// Exceptions thrown by tasks

TEST(ExceptionTest, NoExceptionByDefault) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    pool.AssignTask([] {});
    pool.WaitAllWorkDone();
    EXPECT_FALSE(pool.GetLastTaskException());
}

TEST(ExceptionTest, LastExceptionIsStoredAndCleared) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    pool.AssignTask([] { throw std::runtime_error("first"); });
    pool.AssignTask([](const char* message) { throw std::runtime_error(message); }, "second");
    pool.AssignTask([] {}); // does not reset the exception
    pool.WaitAllWorkDone();
    EXPECT_EQ(ExceptionMessage(pool.GetLastTaskException()), "second");
    pool.ClearLastTaskException();
    EXPECT_FALSE(pool.GetLastTaskException());
}

TEST(ExceptionTest, NonStandardException) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    pool.AssignTask([] { throw 42; });
    pool.WaitAllWorkDone();
    EXPECT_EQ(ExceptionMessage(pool.GetLastTaskException()), "unknown");
}

TEST(ExceptionTest, WorkersSurviveExceptions) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(2));
    std::atomic<int> count{0};
    for (int i = 0; i < 100; ++i) {
        pool.AssignTask([] { throw std::runtime_error("error"); });
        pool.AssignTask([&] { ++count; });
    }
    pool.WaitAllWorkDone();
    EXPECT_EQ(count, 100);
}

TEST(ExceptionTest, EmptyFunctionIsReportedAsException) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    pool.AssignTask(std::function<void()>());
    pool.WaitAllWorkDone();
    EXPECT_TRUE(pool.GetLastTaskException()); // std::bad_function_call
}

///////////////////////////////////////////////////////////////////////////////
// Concurrency

TEST(ConcurrencyTest, TasksRunInParallel) {
    constexpr int kThreads = 4;
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(kThreads));
    std::mutex mutex;
    std::condition_variable condition;
    int arrived = 0;
    std::atomic<int> met{0};
    for (int i = 0; i < kThreads; ++i) {
        // Every task waits for the others, so this hangs unless all run at once.
        pool.AssignTask([&] {
            std::unique_lock<std::mutex> lock(mutex);
            ++arrived;
            condition.notify_all();
            condition.wait(lock, [&] { return arrived == kThreads; });
            ++met;
        });
    }
    pool.WaitAllWorkDone();
    EXPECT_EQ(met, kThreads);
}

TEST(ConcurrencyTest, RunsOnWorkerThreadsOnly) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(3));
    std::mutex mutex;
    std::set<std::thread::id> ids;
    for (int i = 0; i < 1000; ++i) {
        pool.AssignTask([&] {
            std::lock_guard<std::mutex> lock(mutex);
            ids.insert(std::this_thread::get_id());
        });
    }
    pool.WaitAllWorkDone();
    EXPECT_GE(ids.size(), 1u);
    EXPECT_LE(ids.size(), 3u);
    EXPECT_EQ(ids.count(std::this_thread::get_id()), 0u);
}

TEST(ConcurrencyTest, SingleThreadKeepsOrder) {
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(1));
    std::vector<int> order;
    for (int i = 0; i < 1000; ++i) {
        pool.AssignTask([&order, i] { order.push_back(i); });
    }
    pool.WaitAllWorkDone();
    std::vector<int> expected(1000);
    std::iota(expected.begin(), expected.end(), 0);
    EXPECT_EQ(order, expected);
}

TEST(ConcurrencyTest, EveryTaskRunsExactlyOnce) {
    constexpr int kTasks = 100000;
    KoThreadPool pool;
    ASSERT_TRUE(pool.InitThreadPool(8));
    std::vector<std::atomic<int>> runs(kTasks);
    for (int i = 0; i < kTasks; ++i) {
        pool.AssignTask([&runs, i] { ++runs[i]; });
    }
    pool.WaitAllWorkDone();
    EXPECT_TRUE(std::all_of(runs.begin(), runs.end(),
                            [](const std::atomic<int>& count) { return count == 1; }));
}

TEST(ConcurrencyTest, CreateAndDestroyRepeatedly) {
    std::atomic<int> count{0};
    for (int i = 0; i < 200; ++i) {
        KoThreadPool pool;
        ASSERT_TRUE(pool.InitThreadPool(4));
        pool.AssignTask([&] { ++count; });
    }
    EXPECT_EQ(count, 200);
}
