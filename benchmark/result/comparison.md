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
g++ -std=c++17 -O3 -DNDEBUG -pthread -DKOTHREADPOOL_BENCHMARK_ADAPTER='"bs_adapter.hpp"' -I include -I /path/to/BS/include benchmark/comparison/capture_and_idle.cpp -o capture_and_idle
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

**With many tasks of 100 us or more, all four libraries are about equally fast. Choose by features, not by speed.**
In other situations the library can matter :

| situation | fastest | KoThreadPool |
|:--|:--|:--|
| Many tasks of 100 us or more | all about the same | as fast as the fastest |
| Short tasks (1 to 2 us), 8 threads | dp::thread_pool (needs C++20) | second, takes 1.2 to 1.4 times as long |
| The same work for every element of an array | KoThreadPool `AssignLoop`, BS::thread_pool `detach_loop` | as fast as the fastest |
| Many different tasks assigned at once | BS::thread_pool `detach_bulk` | no such function, `AssignTask` takes 1.2 to 1.3 times as long |
| Large captures, 1 thread | BS::thread_pool | takes 1.6 to 2.6 times as long |
| A few tasks to an idle pool | no clear winner | 0.03 to 0.34 ms slower than the fastest |
| Empty tasks (only the cost of the pool) | KoThreadPool | fastest |

### Use KoThreadPool if

- **you do the same work for every element of an array or a list.** `AssignLoop` is as fast as the fastest.
- **you assign many short tasks one by one, and use C++17.** It is the fastest of the three C++17 libraries.
- **your tasks take 100 us or more, and you want a simple library.** You lose no speed.

### Use another library if

- **you need the highest speed for short tasks, and can use C++20** : dp::thread_pool.
- **you assign many different tasks at once, or use only 1 thread and large captures** : BS::thread_pool.

### Before you use these numbers

Only one machine was measured for each system, so do not read differences of about 10% as a ranking.
Measure with your own tasks if the speed is important.
