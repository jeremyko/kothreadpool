
# KoThreadPool #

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
- **Wait for completion** : `WaitAllWorkDone()` blocks until all assigned tasks are done,
  including tasks assigned by running tasks. No task count is needed.
- **Two ways to stop** : `TerminateGracefully()` runs all remaining tasks first,
  `TerminateImmediately()` discards the tasks that have not started yet. Running tasks are always completed.
- **Exception safe workers** : an exception thrown by a task does not stop the worker.
  The last one is available through `GetLastTaskException()`.

Tasks do not return a value. If you need a result, store it from inside the task or use
`std::promise`.

### Usage ###

see sample directory

```cpp

MyClass myclass; // Assume that MyClass has the following member functions:
                 // void MyThreadWork1(), void MyThreadWork2(int,int,int)
void MyThreadWork() ; // Let's assume there is a free function 

// ------------ Then you can use this library like this ------------
KoThreadPool tpool;
tpool.InitThreadPool(); 
//tpool.InitThreadPool(4); //explicit thread worker count 

//assign your work.
tpool.AssignTask(MyThreadWork);                              //free function
tpool.AssignTask(&MyClass::MyThreadWork2, &myclass,1,1,1);   //member function with arguments
tpool.AssignTask([&myclass]{ myclass.MyThreadWork1(); });    //lambda

//wait until all assigned works are done.
//or you can call "TerminateImmediately()" here to exit program. 
tpool.WaitAllWorkDone(); // --> blocking call. 

//At the end of the program, exit the thread pool.
tpool.TerminateGracefully(); //wait until all work done
//tpool.TerminateImmediately(); //discard pending works

```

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

The benchmark uses [nanobench](https://github.com/martinus/nanobench), and the tables are its
standard output format. One op assigns all tasks of the benchmark and waits until all of them
are done, so a smaller `ms/op` is better. Creating the pool is not included.
`:wavy_dash:` marks an unstable result (`err%` over 5%).

One round is one step of a xorshift generator. A short task takes about 1.3 us, a long task
about 130 us on the machine below.

#### Windows

Intel Core i7-9700 (8 cores, 8 threads), Windows 11, MSVC 19.52, Release (/O2), C++17

|               ms/op |                op/s |    err% |     total | benchmark
|--------------------:|--------------------:|--------:|----------:|:----------
|               16.03 |               62.40 |    1.7% |      1.24 | 100,000 empty tasks - `threads: 4`
|               66.53 |               15.03 |    4.6% |      1.46 | 100,000 empty tasks - `threads: 8`
|               12.92 |               77.43 |    1.2% |      1.19 | 100,000 empty tasks from 4 threads - `threads: 4`
|               20.85 |               47.97 |    5.3% |      1.27 | :wavy_dash: 100,000 empty tasks from 4 threads - `threads: 8`
|                6.73 |              148.50 |    0.5% |      1.20 | 65,534 nested tasks - `threads: 4`
|                9.89 |              101.09 |    1.1% |      1.21 | 65,534 nested tasks - `threads: 8`
|               26.99 |               37.05 |    0.5% |      1.19 | 20,000 short tasks (1,000 rounds) - `no thread pool`
|                8.48 |              117.98 |    0.3% |      1.21 | 20,000 short tasks (1,000 rounds) - `threads: 4`
|                8.58 |              116.59 |    0.8% |      1.19 | 20,000 short tasks (1,000 rounds) - `threads: 8`
|               67.85 |               14.74 |    0.5% |      1.49 | 500 long tasks (100,000 rounds) - `no thread pool`
|               17.03 |               58.73 |    0.2% |      1.21 | 500 long tasks (100,000 rounds) - `threads: 4`
|                9.12 |              109.66 |    1.9% |      1.22 | 500 long tasks (100,000 rounds) - `threads: 8`
|               45.71 |               21.88 |    0.2% |      1.23 | count primes 32 bit 10,000 - `no thread pool`
|               11.82 |               84.59 |    0.2% |      1.22 | count primes 32 bit 10,000 - `threads: 4`
|                6.53 |              153.10 |    1.1% |      1.22 | count primes 32 bit 10,000 - `threads: 8`

Results for every thread count : [windows_msvc.md](benchmark/results/windows_msvc.md)

- Tasks of about 100 us or more scale almost linearly with the number of threads.
- All tasks go through one queue and one lock. For very small tasks this costs more than the
  work itself, and more threads make it slower. Combine very small tasks into larger ones.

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
