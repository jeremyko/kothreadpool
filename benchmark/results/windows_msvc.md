# Benchmark results : Windows

Intel Core i7-9700 (8 cores, 8 threads), Windows 11, MSVC 19.52, Release (/O2), C++17

| relative |               ms/op |                op/s |    err% |     total | 100,000 empty tasks
|---------:|--------------------:|--------------------:|--------:|----------:|:--------------------
|   100.0% |                7.96 |              125.56 |    0.3% |      1.20 | `KoThreadPool threads: 1`
|    88.6% |                8.99 |              111.29 |    0.6% |      1.20 | `KoThreadPool threads: 2`
|    49.7% |               16.03 |               62.40 |    1.7% |      1.24 | `KoThreadPool threads: 4`
|    12.0% |               66.53 |               15.03 |    4.6% |      1.46 | `KoThreadPool threads: 8`

| relative |               ms/op |                op/s |    err% |     total | 100,000 empty tasks from 4 threads
|---------:|--------------------:|--------------------:|--------:|----------:|:-----------------------------------
|   100.0% |                9.18 |              108.99 |    0.9% |      1.21 | `KoThreadPool threads: 1`
|    84.1% |               10.92 |               91.62 |    0.9% |      1.20 | `KoThreadPool threads: 2`
|    71.0% |               12.92 |               77.43 |    1.2% |      1.19 | `KoThreadPool threads: 4`
|    44.0% |               20.85 |               47.97 |    5.3% |      1.27 | :wavy_dash: `KoThreadPool threads: 8` (Unstable with ~5.5 iters. Increase `minEpochIterations` to e.g. 55)

| relative |               ms/op |                op/s |    err% |     total | 65,534 nested tasks
|---------:|--------------------:|--------------------:|--------:|----------:|:--------------------
|   100.0% |                4.85 |              206.07 |    0.6% |      1.18 | `KoThreadPool threads: 1`
|    90.3% |                5.38 |              186.02 |    1.2% |      1.22 | `KoThreadPool threads: 2`
|    72.1% |                6.73 |              148.50 |    0.5% |      1.20 | `KoThreadPool threads: 4`
|    49.1% |                9.89 |              101.09 |    1.1% |      1.21 | `KoThreadPool threads: 8`

| relative |               ms/op |                op/s |    err% |     total | 20,000 short tasks (1,000 rounds)
|---------:|--------------------:|--------------------:|--------:|----------:|:----------------------------------
|   100.0% |               26.99 |               37.05 |    0.5% |      1.19 | `no thread pool`
|    93.6% |               28.85 |               34.67 |    0.5% |      1.24 | `KoThreadPool threads: 1`
|   176.9% |               15.26 |               65.53 |    0.2% |      1.24 | `KoThreadPool threads: 2`
|   318.4% |                8.48 |              117.98 |    0.3% |      1.21 | `KoThreadPool threads: 4`
|   314.7% |                8.58 |              116.59 |    0.8% |      1.19 | `KoThreadPool threads: 8`

| relative |               ms/op |                op/s |    err% |     total | 500 long tasks (100,000 rounds)
|---------:|--------------------:|--------------------:|--------:|----------:|:--------------------------------
|   100.0% |               67.85 |               14.74 |    0.5% |      1.49 | `no thread pool`
|   100.4% |               67.56 |               14.80 |    0.2% |      1.49 | `KoThreadPool threads: 1`
|   199.6% |               34.00 |               29.41 |    0.1% |      1.16 | `KoThreadPool threads: 2`
|   398.5% |               17.03 |               58.73 |    0.2% |      1.21 | `KoThreadPool threads: 4`
|   744.1% |                9.12 |              109.66 |    1.9% |      1.22 | `KoThreadPool threads: 8`

| relative |               ms/op |                op/s |    err% |     total | count primes 32 bit 10,000
|---------:|--------------------:|--------------------:|--------:|----------:|:---------------------------
|   100.0% |               45.71 |               21.88 |    0.2% |      1.23 | `no thread pool`
|    98.7% |               46.32 |               21.59 |    0.5% |      1.12 | `KoThreadPool threads: 1`
|   194.5% |               23.50 |               42.55 |    0.2% |      1.20 | `KoThreadPool threads: 2`
|   386.6% |               11.82 |               84.59 |    0.2% |      1.22 | `KoThreadPool threads: 4`
|   699.8% |                6.53 |              153.10 |    1.1% |      1.22 | `KoThreadPool threads: 8`
