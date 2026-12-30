
# KoThreadPool #

[![CI](https://github.com/jeremyko/kothreadpool/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/jeremyko/kothreadpool/actions/workflows/ci.yml)

### What ###

simple thread pool library for c++  

KoThreadPool runs your tasks on a fixed number of worker threads. Worker threads are created
once and reused, so you do not need to create a thread for every task. Tasks wait in a single
FIFO queue, and each idle worker takes the next one.

- **Header only** : just include `include/KoThreadPool.hpp`. No dependencies other than the
  C++ standard library.
- **C++17 or later**
- **Any callable** : pass a function and its arguments directly, or use a lambda.
    - free function : `tpool.AssignTask(func, 1, 2);`
    - member function : `tpool.AssignTask(&MyClass::Work, &obj, 1, 2);`
    - lambda : `tpool.AssignTask([&obj, n]{ obj.Work(n); });`

  Arguments are copied or moved, like `std::thread`. Use `std::ref()` to pass a reference.
  Use a lambda for overloaded functions.
- **Return values** : `SubmitTask(func, 1, 2)` returns a `std::future` for the result of the task.
- **Loops** : `AssignLoop(begin, end, func)` runs `func(i)` for every index on several threads.
- **Wait for completion** : `WaitAllWorkDone()` blocks until all assigned tasks are done,
  including tasks assigned by running tasks.
- **Task groups** : `KoThreadPool::TaskGroup` waits for some of the tasks, not for the whole pool.
- **Two ways to stop** : `TerminateGracefully()` runs all remaining tasks first,
  `TerminateImmediately()` discards the tasks that have not started yet. Running tasks are always completed.
- **Exception safe workers** : an exception thrown by a task does not stop the worker.
  The last one is available through `GetLastTaskException()`.

### Usage ###

```cpp
#include <cstdio>
#include "KoThreadPool.hpp"

void PrintSum(int a, int b) { std::printf("%d\n", a + b); }

struct Printer {
    void PrintProduct(int a, int b) { std::printf("%d\n", a * b); }
};

int main() {
    KoThreadPool tpool;
    tpool.InitThreadPool(4); // 4 worker threads. InitThreadPool() uses all hardware threads

    // free function : function, arguments...
    tpool.AssignTask(PrintSum, 1, 2);

    // member function : function, object pointer, arguments...
    Printer printer;
    tpool.AssignTask(&Printer::PrintProduct, &printer, 3, 4);

    // lambda
    int n = 5;
    tpool.AssignTask([n] { std::printf("%d\n", n); });

    tpool.WaitAllWorkDone();      // wait until all tasks are done. The pool can be used again
    tpool.TerminateGracefully();  // stop the worker threads
}
```

It prints 3, 12 and 5. The order may change, because the tasks run at the same time.
See [simple_test.cpp](sample/simple_test.cpp) for a complete example.

### Use with CMake ###

You can copy `include/KoThreadPool.hpp` to your project, or let CMake find it. The target
`KoThreadPool::KoThreadPool` sets the include path, C++17 and the thread library.

Download it with `FetchContent` (CMake 3.14 or later) :

```cmake
include(FetchContent)
FetchContent_Declare(
  kothreadpool
  GIT_REPOSITORY https://github.com/jeremyko/kothreadpool.git
  GIT_TAG        v1.1.1
)
FetchContent_MakeAvailable(kothreadpool)

target_link_libraries(my_app PRIVATE KoThreadPool::KoThreadPool)
```

Or install it, and use `find_package` :

```
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/path/to/install
cmake --build build --config Release
cmake --install build --config Release
```

```cmake
# configure your project with -DCMAKE_PREFIX_PATH=/path/to/install
find_package(KoThreadPool 1.0 REQUIRED)

target_link_libraries(my_app PRIVATE KoThreadPool::KoThreadPool)
```

`cmake --install` requires CMake 3.15 or later. With an older version, build the `install` target.

### Return values ###

Use `SubmitTask()` instead of `AssignTask()` if you need the result of a task. The arguments are the same.

```cpp
int Add(int a, int b) { return a + b; }

std::future<int> sum = tpool.SubmitTask(Add, 1, 2);
std::cout << sum.get();  // waits until the task is done, and prints 3
```

- If the task throws an exception, `get()` throws it. `GetLastTaskException()` does not return it.
- If the task is discarded by `TerminateImmediately()`, `get()` throws `std::future_error`.
- Do not call `get()` inside another task. If all workers wait, no task can run any more.
- A future costs some extra time. If you do not need the result, use `AssignTask()`.

### Loops ###

Use `AssignLoop()` to do the same work for every element of an array or a list.

```cpp
std::vector<double> result(values.size());

// calls the lambda with i = 0, 1, ... values.size() - 1
tpool.AssignLoop(0, values.size(), [&](std::size_t i) {
    result[i] = Calculate(values[i]);
});
tpool.WaitAllWorkDone();
```

The range is divided into blocks, and each block is one task. If the work for one element is short,
this is much faster than calling `AssignTask()` for every element. The default is 16 blocks for each
worker thread. To use another number, pass it as the last argument : `AssignLoop(0, n, func, 64)`.

- Several threads call the function at the same time. Do not write to the same variable without
  a lock or `std::atomic`.
- If the function throws an exception, the other elements are still processed.
- `TerminateImmediately()` completes the blocks that are already running.

### Task groups ###

`WaitAllWorkDone()` waits for all tasks of the pool. If several parts of a program share one pool,
use `KoThreadPool::TaskGroup` to wait for your own tasks only.

```cpp
KoThreadPool::TaskGroup group(tpool);
group.AssignTask(func, 1, 2);
group.AssignLoop(0, n, [&](std::size_t i) { /* work */ });
group.Wait();  // does not wait for the other tasks of tpool
```

- `AssignTask()` and `AssignLoop()` are used in the same way as those of the pool.
- `Wait()` also waits for the tasks that a task of the group assigns to the same group.
- `GetLastTaskException()` of the group returns the last exception thrown by its own tasks.
- The destructor waits too, so the tasks can safely use variables declared before the group.
- Tasks discarded by `TerminateImmediately()` are counted as done.
- Do not wait for a group inside a task of the same pool. `Wait()` throws `std::logic_error`. If a
  group is destroyed there before its tasks are done, the program prints a message and aborts.

### Note: assigning tasks from another thread ###

`WaitAllWorkDone()` waits for the tasks that have been assigned so far. It cannot know about
tasks that will be assigned later. If another thread assigns tasks, make sure that thread has
finished assigning **before** calling `WaitAllWorkDone()`.

```cpp
std::thread producer([&]{
    // ... takes some time ...
    tpool.AssignTask([]{ /* work */ });
});

producer.join();          // 1. wait until all tasks are assigned
tpool.WaitAllWorkDone();  // 2. wait until all assigned tasks are done
```

If `WaitAllWorkDone()` is called before `producer.join()`, it may return before the
producer's task is assigned.

Tasks assigned from inside a running task need no special care; `WaitAllWorkDone()` waits
for them too. Do not call `WaitAllWorkDone()` from inside a task, it would wait for itself.

### Note: stopping the pool from inside a task ###

A worker thread cannot wait for itself, so a task must not stop the pool it is running on.

- `TerminateGracefully()` and `TerminateImmediately()` throw `std::logic_error`.
- If the pool is destroyed inside its own task, the program prints a message and aborts. This
  happens if the task owns the last `std::shared_ptr` to the object that contains the pool.
- Do not stop the pool in the destructor of an object that a task captures. It usually runs on the
  worker thread, and an exception thrown by a destructor aborts the program.

Tell another thread to stop the pool instead, for example with a `std::promise`.

```cpp
std::promise<void> stop;
tpool.AssignTask([&] { stop.set_value(); });

stop.get_future().wait();
tpool.TerminateImmediately();
```

### Test ###

Unit tests use [googletest](https://github.com/google/googletest), which is downloaded by CMake.
They are not built by default. CMake 3.16 or later is required.

```
cmake -S . -B build -DKOTHREADPOOL_BUILD_TESTS=ON
cmake --build build --config Release
cd build
ctest -C Release --output-on-failure
```

### Benchmark ###

The benchmark uses [nanobench](https://github.com/martinus/nanobench). It measures empty, nested,
short and long tasks with 1, 2, 4, ... threads, up to the number of hardware threads.

One op assigns all tasks of the benchmark and waits until all of them are done, so a smaller
`ms/op` is better. Creating the pool is not included. `:wavy_dash:` marks an unstable result
(`err%` over 5%).

Results compared with other thread pools :
[comparison.md](benchmark/result/comparison.md)

#### Run the benchmark

CMake 3.14 or later is required. nanobench is downloaded by CMake.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DKOTHREADPOOL_BUILD_BENCHMARKS=ON
cmake --build build --config Release
```

Then run `build/benchmark/kothreadpool_benchmark` (Linux) or
`build\benchmark\Release\kothreadpool_benchmark.exe` (Windows). It takes one or two minutes.
Close other programs while it is running.

#### Measure another library under the same conditions

The benchmark uses the pool only through `struct Pool` in
[pool_adapter.hpp](benchmark/pool_adapter.hpp). Write the same struct for another library, and
the tasks, thread counts, compiler options and table format stay the same.

```cpp
// other_adapter.hpp
#include <utility>
#include "other_pool.hpp"

struct Pool
{
    static constexpr const char* kName = "OtherPool"; // shown in the table

    explicit Pool(unsigned int threads) : pool(threads) {}

    template <typename Func>
    void Assign(Func&& func) { pool.submit(std::forward<Func>(func)); }

    void Wait() { pool.wait(); } // must wait for all tasks, including nested ones

    other_pool pool;
};
```

```
cmake -S . -B build_other -DCMAKE_BUILD_TYPE=Release -DKOTHREADPOOL_BUILD_BENCHMARKS=ON -DKOTHREADPOOL_BENCHMARK_ADAPTER=/path/to/other_adapter.hpp -DKOTHREADPOOL_BENCHMARK_INCLUDE_DIRS=/path/to/other/include -DKOTHREADPOOL_BENCHMARK_CXX_STANDARD=20
cmake --build build_other --config Release
```

- Use a function of the other library that does not create a `std::future`, if there is one.
- Compare only results measured on the same machine. Run the two programs one after the other,
  not at the same time.

### Migration from previous versions ###

This version is **not compatible** with previous versions. `SetWaitingCnt()` and the public
members `waiting_cnt_` and `done_cnt_` have been removed. `WaitAllWorkDone()` no longer needs
a task count.

1. Delete every `SetWaitingCnt(n)` call.

    ```cpp
    // before
    tpool.SetWaitingCnt(3);
    tpool.AssignTask(func1);
    tpool.AssignTask(func2);
    tpool.AssignTask(func3);
    tpool.WaitAllWorkDone();

    // after
    tpool.AssignTask(func1);
    tpool.AssignTask(func2);
    tpool.AssignTask(func3);
    tpool.WaitAllWorkDone();
    ```

2. If another thread assigns tasks, call `join()` on that thread before `WaitAllWorkDone()`
   (see the note above). Previously the count made `WaitAllWorkDone()` wait for tasks that
   were not assigned yet. **This case compiles without any error, so check it yourself.**

3. If you set a count smaller than the number of assigned tasks to return early, note that
   `WaitAllWorkDone()` now waits for all of them.

4. If you read `done_cnt_` or `waiting_cnt_` directly, count in your own tasks instead,
   for example with a `std::atomic<int>`.

5. The unused `CondVar` class and `ENUM_COND_VAR_RSLT` have been removed. If you used them
   directly, use `std::condition_variable` instead.

6. `Terminate()` has been split into two functions.
    - `Terminate()`, `Terminate(false)` -> `TerminateGracefully()`
    - `Terminate(true)` -> `TerminateImmediately()`

7. C++17 or later is required. Previous versions supported C++11.

8. CMake 3.10 or later is required to build the sample.
