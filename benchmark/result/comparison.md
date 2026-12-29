# Comparison with other thread pools

Measured on 2026-12-29. The tasks are assigned **one by one**, with one function call for each task,
unless noted otherwise. The conclusions are in [Summary](#summary).

## Conditions

| | Windows | Linux |
|:--|:--|:--|
| CPU | Intel Core i7-9700, 3.00 GHz, 8 cores, 8 threads | Intel Core i7-3615QM, 2.30 GHz, 4 cores, 8 threads |
| Memory | 32 GB | 16 GB |
| OS | Windows 11 26H2 (build 26300) | Linux Mint 22.3, kernel 6.8.0 |
| Compiler | MSVC 19.52, `/O2 /DNDEBUG /MT /EHsc` | GCC 13.3.0, `-O3 -DNDEBUG -pthread` |

These are two different machines, so compare the libraries within one table, not Windows with Linux.
On the Linux machine 8 worker threads share 4 cores. It ran with the default CPU governor `schedutil`.

| library | version | C++ | assign | code |
|:--|:--|:--|:--|:--|
| KoThreadPool | c0cdbea (Windows), a016efa (Linux) | 17 | `AssignTask` | [pool_adapter.hpp](../pool_adapter.hpp) |
| [BS::thread_pool](https://github.com/bshoshany/thread-pool) | 5.1.0 | 17 | `detach_task` | [bs_adapter.hpp](../comparison/bs_adapter.hpp) |
| [task-thread-pool](https://github.com/alugowski/task-thread-pool) | 1.0.10 | 17 | `submit_detach` | [task_thread_pool_adapter.hpp](../comparison/task_thread_pool_adapter.hpp) |
| [dp::thread_pool](https://github.com/ptsouchlos/thread-pool) | 3599e0f | 20 (required) | `enqueue_detach` | [dp_adapter.hpp](../comparison/dp_adapter.hpp) |

- Every library was used with its default settings, and none of these functions returns a `std::future`.
- BS::thread_pool was compiled as C++17, because it is much slower as C++20 on Windows.
- The time is from the first assignment until all tasks are done. Creating the pool is not included.
- Short tasks, long tasks, primes and empty tasks : [benchmark.cpp](../benchmark.cpp) with nanobench
  4.3.11, the average of 2 runs on Windows and 3 runs on Linux. See "Benchmark" in
  [README.md](../../README.md) for how to run it.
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

### Linux

The same tasks take longer on this machine : a short task 1.9 us, a long task 190 us.

| tasks | KoThreadPool | BS::thread_pool | task-thread-pool | dp::thread_pool |
|:--|--:|--:|--:|--:|
| 20,000 short tasks (1.9 us) | 9.13 | ~ 47.6 | 22.6 | **7.54** |
| 20,000 short tasks (1.9 us), 4 threads | **11.6** | 13.5 | 30.1 | **11.5** |
| 500 long tasks (190 us) | **14.5** | **14.7** | 15.2 | **14.6** |
| 10,000 prime number tests | **18.3** | 19.2 | 21.4 | **18.5** |
| 20,000 tasks, each lambda captures 64 bytes by value, 1 thread | 8.06 | **4.89** | 28.3 | 11.3 |
| 20,000 tasks, each lambda captures 64 bytes by value | **8.90** | 53.3 | 41.5 | 29.4 |
| 8 tasks (190 us) to an idle pool | 1.01 | 0.59 - 0.81 | **0.67** | 0.88 |
| 100,000 empty tasks | **29.9** | 260.7 | 195.6 | 132.9 |

### How stable are the results?

The 20,000 short tasks were measured 70 times for each library on Linux with
[distribution.cpp](../comparison/distribution.cpp).

| Linux, 8 threads | fastest | median | slowest | slowest / fastest |
|:--|--:|--:|--:|--:|
| KoThreadPool | 9.25 | 9.81 | 12.5 | 1.4 |
| BS::thread_pool | 31.2 | 49.7 | 62.4 | 2.0 |
| task-thread-pool | 19.4 | 21.6 | 23.0 | 1.2 |
| dp::thread_pool | 6.65 | 7.28 | 9.08 | 1.4 |

Only BS::thread_pool varies much. With 4 threads it is as stable as the others, 12.2 to 14.0 ms.

### Assigning many tasks at once

These are the 20,000 short tasks again, but they are assigned with one call. The numbers are the average
of 3 runs of [bulk.cpp](../comparison/bulk.cpp). `AssignLoop` was added in a016efa. The rest of the pool
is the same as in c0cdbea.

| 8 threads | Windows | Linux |
|:--|--:|--:|
| KoThreadPool `AssignTask`, one by one | 6.76 | 9.77 |
| KoThreadPool `AssignLoop`, 64 blocks | **4.03** | **6.10** |
| BS::thread_pool `detach_bulk` | 5.53 | 7.33 |
| BS::thread_pool `detach_loop`, 64 blocks | **3.95** | 6.35 |

`AssignLoop` and `detach_loop` are the fastest because they combine the 20,000 tasks into 64 larger ones.
The calculation is the same, but there is much less work for the queue and the locks. With `detach_bulk`
there are still 20,000 tasks in the queue. task-thread-pool and dp::thread_pool have no such functions.

## Summary

**With tasks that do real work, KoThreadPool is about as fast as the fastest library, except with short
tasks and several threads, where dp::thread_pool is faster.** It is not the fastest library in every
situation. Its strength is the low cost of small tasks that are assigned one by one.

### Results by the length of a task

- **100 us or more** : the speed of the library hardly matters. On Windows all four are within 3%, and on
  Linux the slowest one needs about 5% more time than the fastest one.
- **1 to 2 us** : with 8 threads dp::thread_pool is about 1.4 times faster than KoThreadPool on Windows and
  1.2 times on Linux. It has one queue for each worker. In KoThreadPool all workers share one queue and
  one lock. With 4 threads on Linux, one for each core, both are equally fast. On Windows
  BS::thread_pool is close to KoThreadPool. On Linux it is about 1.2 times slower with 4 threads and
  about 5 times slower with 8 threads.
- **Empty tasks** : KoThreadPool is the fastest, but this shows only the cost of the pool itself and is
  not a ranking for real programs. dp::thread_pool is about 10 times slower than KoThreadPool here on
  Windows and 4 times on Linux, and still faster with short tasks and 8 threads. The difference between
  KoThreadPool and BS::thread_pool on Windows is only about 0.12 us per task.

### Where KoThreadPool is strong

- **Small tasks assigned one by one** : an empty task costs about 0.1 us on Windows and 0.3 us on Linux with
  8 threads. With the short tasks on Linux, BS::thread_pool needs about 5 times and task-thread-pool about
  2.5 times as long as KoThreadPool.
- **Why** : waking a sleeping thread is expensive, about 3.5 us per `notify_one()` call on the Linux machine.
  KoThreadPool wakes only one worker at a time, and does not wake another one while that is in progress.
  BS::thread_pool and task-thread-pool call `notify_one()` for every task. This is the likely reason, it was
  not confirmed with a profiler.
- **Loops** : `AssignLoop` is about 1.7 times faster than `AssignTask` for each element on Windows, and
  1.6 times on Linux. It is about as fast as `detach_loop` of BS::thread_pool.

### Where KoThreadPool is weak

- **Short tasks with many threads** : dp::thread_pool is faster, see above.
- **Large captures with 1 thread** : with 64 bytes captured, BS::thread_pool is about 2.6 times faster on
  Windows and 1.6 times on Linux. With 8 threads it is about 1.2 times faster on Windows, but on Linux
  KoThreadPool is the fastest. The cause was not investigated.
- **Assigning many different tasks at once** : there is no function for it. `detach_bulk` of
  BS::thread_pool is about 1.2 times faster on Windows and 1.3 times faster on Linux than `AssignTask`
  one by one.
- **Idle pool** : the workers are woken one after the other, so all of them start a little later. With 8
  tasks the difference is about 0.03 ms on Windows and 0.34 ms on Linux.

### Which one to choose

| what you need | library |
|:--|:--|
| Short tasks assigned one by one, with C++17 | KoThreadPool |
| The highest speed for short tasks with many threads | dp::thread_pool (C++20 is required) |
| The same work for every element of an array | KoThreadPool `AssignLoop` or BS::thread_pool `detach_loop` |
| Assigning many different tasks at once | BS::thread_pool `detach_bulk` |
| Large captures with 1 thread | BS::thread_pool |
| Tasks of 100 us or more | Choose by features, not by speed |

Features are not compared here. For example, the other three libraries can return a `std::future`.

### Before you use these numbers

- Only one machine was measured for each system. Do not read differences of about 10% as a ranking.
- The results change with the length of your tasks and the number of threads. Measure with your own
  tasks if the speed is important.
