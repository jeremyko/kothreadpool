# Comparison with other thread pools

Measured on 2026-12-29. The tasks are assigned **one by one**, with one function call for each task,
unless noted otherwise. The conclusions are in [Summary](#summary).

## Conditions

| | Windows | Linux |
|:--|:--|:--|
| CPU | Intel Core i7-9700, 3.00 GHz, 8 cores, 8 threads | same machine |
| Memory | 32 GB | 16 GB assigned to WSL2 |
| OS | Windows 11 26H2 (build 26300) | Ubuntu 22.04.5 on **WSL2**, kernel 6.18.58.1 |
| Compiler | MSVC 19.52, `/O2 /DNDEBUG /MT /EHsc` | GCC 11.4.0, `-O3 -DNDEBUG -pthread` |

| library | version | C++ | assign | code |
|:--|:--|:--|:--|:--|
| KoThreadPool | c0cdbea | 17 | `AssignTask` | [pool_adapter.hpp](../pool_adapter.hpp) |
| [BS::thread_pool](https://github.com/bshoshany/thread-pool) | 5.1.0 | 17 | `detach_task` | [bs_adapter.hpp](../comparison/bs_adapter.hpp) |
| [task-thread-pool](https://github.com/alugowski/task-thread-pool) | 1.0.10 | 17 | `submit_detach` | [task_thread_pool_adapter.hpp](../comparison/task_thread_pool_adapter.hpp) |
| [dp::thread_pool](https://github.com/ptsouchlos/thread-pool) | 3599e0f | 20 (required) | `enqueue_detach` | [dp_adapter.hpp](../comparison/dp_adapter.hpp) |

- Every library was used with its default settings, and none of these functions returns a `std::future`.
- BS::thread_pool was compiled as C++17, because it is much slower as C++20 on Windows.
- The time is from the first assignment until all tasks are done. Creating the pool is not included.
- Short tasks, long tasks, primes and empty tasks : [benchmark.cpp](../benchmark.cpp) with nanobench
  4.3.11, the average of 2 runs. See "Benchmark" in [README.md](../../README.md) for how to run it.
- Captures and idle pool : [capture_and_idle.cpp](../comparison/capture_and_idle.cpp), the average of
  3 runs.

The programs in [comparison](../comparison/) are built directly, for example :

```
g++ -std=c++17 -O3 -DNDEBUG -pthread -DKOTHREADPOOL_BENCHMARK_ADAPTER='"bs_adapter.hpp"' -I include -I /path/to/BS/include benchmark/comparison/distribution.cpp -o distribution
```

## Results

The numbers are `ms`, **smaller is better**. **Bold** is the fastest, and results within 3% of it.
`a - b` shows both ends if the runs differ by more than 20%, and `~` marks an unstable result.
The pools have 8 threads unless noted otherwise.

### Windows

| tasks | KoThreadPool | BS::thread_pool | task-thread-pool | dp::thread_pool |
|:--|--:|--:|--:|--:|
| 20,000 short tasks (1.3 us) | 6.89 | 7.23 | 8.77 | **4.96** |
| 500 long tasks (130 us) | **8.68** | **8.77** | **8.80** | **8.67** |
| 10,000 prime number tests | **6.12** | 6.54 | 7.13 | **6.29** |
| 20,000 tasks, each lambda captures 64 bytes by value, 1 thread | 6.04 | **2.35** | 12.7 | 11.7 |
| 20,000 tasks, each lambda captures 64 bytes by value | 6.38 | **5.18** | 11.2 | 16.9 - 21.5 |
| 8 tasks (130 us) to an idle pool | 0.33 | **0.31** | **0.30** | **0.31** |
| 100,000 empty tasks | **9.10** | 18.7 - 22.6 | 41.7 | ~ 91.9 |

### Linux (WSL2)

| tasks | KoThreadPool | BS::thread_pool | task-thread-pool | dp::thread_pool |
|:--|--:|--:|--:|--:|
| 20,000 short tasks (1.3 us) | 7.77 | 344.8 | ~ 94.7 - 138.1 | **5.77** |
| 500 long tasks (130 us) | **9.18** | **9.41** | 10.3 | 9.54 |
| 10,000 prime number tests | **6.41** | 173.9 | ~ 12.5 | 7.05 |
| 20,000 tasks, each lambda captures 64 bytes by value, 1 thread | 5.91 | **2.26** | 10.5 | 7.72 |
| 20,000 tasks, each lambda captures 64 bytes by value | **5.38** | 334.1 | 258.0 | 236.1 |
| 8 tasks (130 us) to an idle pool | 0.52 | **0.40** | 0.43 | **0.41** |
| 100,000 empty tasks | **10.4** | 1,736.6 | 994.5 | 1,264.4 |

### How stable are the results?

On WSL2 the same program can be fast in one run and very slow in another. Here the 20,000 short tasks
were measured 70 times for each library with [distribution.cpp](../comparison/distribution.cpp).
On Windows no library needed more than 50 ms.

| WSL2, 8 threads | fastest | median | slowest | over 50 ms |
|:--|--:|--:|--:|--:|
| KoThreadPool | 6.91 | 7.84 | 9.50 | 0% |
| BS::thread_pool | 311.0 | 334.2 | 375.4 | 100% |
| task-thread-pool | 15.1 | 139.5 | 259.7 | 94% |
| dp::thread_pool | 4.62 | 5.26 | 235.1 | 26% |

### Assigning many tasks at once

These are the 20,000 short tasks again, but they are assigned with one call. The numbers are the average
of 3 runs of [bulk.cpp](../comparison/bulk.cpp). `AssignLoop` was added after the version of KoThreadPool
in the table above. The rest of the pool is the same.

| 8 threads | Windows | WSL2 |
|:--|--:|--:|
| KoThreadPool `AssignTask`, one by one | 6.76 | 7.38 |
| KoThreadPool `AssignLoop`, 64 blocks | **4.03** | **3.93** |
| BS::thread_pool `detach_bulk` | 5.53 | 5.05 |
| BS::thread_pool `detach_loop`, 64 blocks | **3.95** | **3.98** |

`AssignLoop` and `detach_loop` are the fastest because they combine the 20,000 tasks into 64 larger ones.
The calculation is the same, but there is much less work for the queue and the locks. With `detach_bulk`
there are still 20,000 tasks in the queue. task-thread-pool and dp::thread_pool have no such functions.

## Summary

**With tasks that do real work, KoThreadPool is about as fast as the fastest library, except with short
tasks and several threads, where dp::thread_pool is faster.** It is not the fastest library in every
situation. Its strength is that it stays stable, also on WSL2, where the other libraries can become very
slow with small tasks.

### Results by the length of a task

- **100 us or more** : the speed of the library hardly matters. On Windows all four are within 3%, and on
  WSL2 the slowest one needs about 12% more time than the fastest one.
- **About 1 us** : dp::thread_pool is about 1.4 times faster than KoThreadPool with 8 threads. It has one
  queue for each worker. In KoThreadPool all workers share one queue and one lock. On Windows
  KoThreadPool and BS::thread_pool are close to each other.
- **Empty tasks** : KoThreadPool is the fastest, but this shows only the cost of the pool itself and is
  not a ranking for real programs. dp::thread_pool is about 10 times slower than KoThreadPool here on
  Windows, and still faster as soon as a task takes 1.3 us. The difference between KoThreadPool and
  BS::thread_pool on Windows is only about 0.12 us per task.

### Where KoThreadPool is strong

- **Stable speed** : on WSL2 all 70 measurements of the short tasks were between 6.9 and 9.5 ms.
  BS::thread_pool needed more than 50 ms every time, task-thread-pool in 94% and dp::thread_pool in 26%
  of the measurements.
- **Why** : waking a sleeping thread is expensive on WSL2, about 13.5 us per call on this machine. A pool
  that wakes a worker for every small task spends most of its time on that. KoThreadPool wakes only one
  worker at a time, and does not wake another one while that is in progress.
- **Loops** : `AssignLoop` is about 1.7 times faster than `AssignTask` for each element on Windows, and
  1.9 times on WSL2. It is as fast as `detach_loop` of BS::thread_pool.
- **Low cost of the pool itself** : an empty task costs about 0.1 us on both systems.

### Where KoThreadPool is weak

- **Short tasks with many threads** : dp::thread_pool is faster, see above.
- **Large captures** : with 64 bytes captured, BS::thread_pool is about 2.6 times faster with 1 thread,
  and about 1.2 times faster with 8 threads on Windows. The cause was not investigated.
- **Assigning many different tasks at once** : there is no function for it. `detach_bulk` of
  BS::thread_pool is about 1.2 times faster on Windows and 1.5 times faster on WSL2 than `AssignTask`
  one by one, and it is not slow on WSL2 like `detach_task`.
- **Idle pool** : the workers are woken one after the other, so all of them start a little later. With 8
  tasks the difference is about 0.03 ms on Windows and 0.12 ms on WSL2.

### Which one to choose

| what you need | library |
|:--|:--|
| Stable speed with small tasks assigned one by one, also on WSL2 | KoThreadPool |
| The highest speed for short tasks with many threads | dp::thread_pool (sometimes much slower on WSL2) |
| The same work for every element of an array | KoThreadPool `AssignLoop` or BS::thread_pool `detach_loop` |
| Assigning many different tasks at once, large captures | BS::thread_pool |
| Tasks of 100 us or more | Choose by features, not by speed |

Features are not compared here. For example, the other three libraries can return a `std::future`.

### Before you use these numbers

- Only one machine was measured. Do not read differences of about 10% as a ranking.
- Native Linux was not measured. Do not expect the very large differences of WSL2 there.
- The results change with the length of your tasks and the number of threads. Measure with your own
  tasks if the speed is important.
