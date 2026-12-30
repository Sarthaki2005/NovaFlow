

# NovaFlow

A C++17 work-stealing thread pool for parallel task execution.

NovaFlow uses per-worker task queues to distribute work. Workers execute tasks from their own queues and steal tasks from other workers when idle.

## Features

- Per-worker task queues
- Work-stealing scheduler
- Worker-local task submission
- `std::future` and `std::packaged_task`
- Thread-safe scheduling using mutexes and atomics
- Google Benchmark performance tests

## Build

```bash
git clone https://github.com/Sarthaki2005/NovaFlow.git
cd NovaFlow

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
./build/bench_pool
```

## Benchmarks

Google Benchmark was used to compare NovaFlow with a centralized global-queue thread pool.

Five-run mean real execution times:

| Workload | Global Queue | NovaFlow |
|---|---:|---:|
| Imbalanced (20K tasks) | 396 ms | 333 ms |
| Worker-spawned (20K tasks) | 343 ms | 319 ms |
| Microtasks (50K tasks) | 2035 ms | 52.8 ms |

Microtask benchmark variability: 21.36% CV for NovaFlow.

OpenMP comparisons are also included for imbalanced workloads.

Results depend on hardware, compiler settings and system load.

## Project Structure

```text
NovaFlow/
├── include/
│   └── WorkStealingPool.hpp
├── src/
│   └── benchmark.cpp
├── CMakeLists.txt
├── results.json
├── results.py
└── plot_imbalance.py
```

## Requirements

- C++17 compiler
- CMake 3.14+
- Google Benchmark
- OpenMP (optional)

Created by Sarthaki Bhoir.

