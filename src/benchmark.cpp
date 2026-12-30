#include <benchmark/benchmark.h>
#include <future>
#include <vector>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <cmath>
#include <algorithm>
#include "WorkStealingPool.hpp"
#include <functional>
#include <stdexcept>
#include <utility>


// =============================================================
// Baseline 2: Classic Single-Queue Thread Pool
// =============================================================
class SimpleThreadPool {
    std::vector<std::thread> workers;
    std::queue<TaskWrapper> tasks;
    std::mutex mux;
    std::condition_variable cv;
    bool stop = false;

public:
    explicit SimpleThreadPool(
        size_t thread_count = std::thread::hardware_concurrency()
    ) {
        thread_count = std::max<size_t>(1, thread_count);

        for (size_t i = 0; i < thread_count; ++i) {
            workers.emplace_back([this] {
                while (true) {
                    TaskWrapper task;

                    {
                        std::unique_lock<std::mutex> lock(mux);

                        cv.wait(lock, [this] {
                            return stop || !tasks.empty();
                        });

                        if (stop && tasks.empty())
                            return;

                        task = std::move(tasks.front());
                        tasks.pop();
                    }

                    task();
                }
            });
        }
    }

    template <typename F, typename... Args>
    auto enqueue(F&& f, Args&&... args)
        -> std::future<std::invoke_result_t<F, Args...>>
    {
        using return_type = std::invoke_result_t<F, Args...>;

        auto task = std::make_shared<std::packaged_task<return_type()>>(
            std::bind(
                std::forward<F>(f),
                std::forward<Args>(args)...
            )
        );

        std::future<return_type> res = task->get_future();

        {
            std::lock_guard<std::mutex> lock(mux);

            if (stop)
                throw std::runtime_error("Thread pool is stopped");

            tasks.emplace([task]() {
                (*task)();
            });
        }

        cv.notify_one();
        return res;
    }

    ~SimpleThreadPool() {
        {
            std::lock_guard<std::mutex> lock(mux);
            stop = true;
        }

        cv.notify_all();

        for (auto& w : workers) {
            if (w.joinable())
                w.join();
        }
    }
};

// Shared synthetic compute kernel so every benchmark runs identical work
static double compute_work(size_t i, size_t total_tasks) {
    // Clustered imbalance: first 25% of tasks are heavy (100x more work)
    int iterations = (i < total_tasks / 4) ? 5000 : 50;
    double val = 0.0;
    for (int j = 0; j < iterations; ++j) {
        val += std::sin(static_cast<double>(j)) * std::cos(static_cast<double>(j));
    }
    return val;
}

// =============================================================
// Suite 1: Clustered Imbalanced Workload
// Compares: Sequential vs Global-Queue vs Work-Stealing vs OpenMP
// =============================================================
static void BM_Sequential_Imbalanced(benchmark::State& state) {
    const size_t num_tasks = static_cast<size_t>(state.range(0));
    for (auto _ : state) {
        double sum = 0.0;
        for (size_t i = 0; i < num_tasks; ++i) {
            sum += compute_work(i, num_tasks);
        }
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_Sequential_Imbalanced)->Arg(20000)->Unit(benchmark::kMillisecond)->UseRealTime();

static void BM_GlobalQueue_Imbalanced(benchmark::State& state) {
    const size_t num_tasks = static_cast<size_t>(state.range(0));
    SimpleThreadPool pool(std::thread::hardware_concurrency());

    for (auto _ : state) {
        std::vector<std::future<double>> futures;
        futures.reserve(num_tasks);
        for (size_t i = 0; i < num_tasks; ++i) {
            futures.push_back(pool.enqueue(compute_work, i, num_tasks));
        }
        for (auto& f : futures) {
            benchmark::DoNotOptimize(f.get());
        }
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_GlobalQueue_Imbalanced)->Arg(20000)->Unit(benchmark::kMillisecond)->UseRealTime();

static void BM_WorkStealing_Imbalanced(benchmark::State& state) {
    const size_t num_tasks = static_cast<size_t>(state.range(0));
    WorkStealingPool pool(std::thread::hardware_concurrency());

    for (auto _ : state) {
        std::vector<std::future<double>> futures;
        futures.reserve(num_tasks);
        for (size_t i = 0; i < num_tasks; ++i) {
            futures.push_back(pool.enqueue(compute_work, i, num_tasks));
        }
        for (auto& f : futures) {
            benchmark::DoNotOptimize(f.get());
        }
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_WorkStealing_Imbalanced)->Arg(20000)->Unit(benchmark::kMillisecond)->UseRealTime();

#ifdef _OPENMP
static void BM_OpenMP_Static_Imbalanced(benchmark::State& state) {
    const int num_tasks = static_cast<int>(state.range(0));
    for (auto _ : state) {
        double sum = 0.0;
        #pragma omp parallel for schedule(static) reduction(+:sum)
        for (int i = 0; i < num_tasks; ++i) {
            sum += compute_work(static_cast<size_t>(i), static_cast<size_t>(num_tasks));
        }
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_OpenMP_Static_Imbalanced)->Arg(20000)->Unit(benchmark::kMillisecond)->UseRealTime();

static void BM_OpenMP_Dynamic_Imbalanced(benchmark::State& state) {
    const int num_tasks = static_cast<int>(state.range(0));
    for (auto _ : state) {
        double sum = 0.0;
        #pragma omp parallel for schedule(dynamic, 64) reduction(+:sum)
        for (int i = 0; i < num_tasks; ++i) {
            sum += compute_work(static_cast<size_t>(i), static_cast<size_t>(num_tasks));
        }
        benchmark::DoNotOptimize(sum);
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_OpenMP_Dynamic_Imbalanced)->Arg(20000)->Unit(benchmark::kMillisecond)->UseRealTime();
#endif

// =============================================================
// Suite 2: Worker-Spawned Tasks (Tests Local Push + Real Stealing)
// One worker enqueues all subtasks locally; idle threads must steal.
// =============================================================
static void BM_GlobalQueue_WorkerSpawned(benchmark::State& state) {
    const size_t num_tasks = static_cast<size_t>(state.range(0));
    SimpleThreadPool pool(std::thread::hardware_concurrency());

    for (auto _ : state) {
        auto parent = pool.enqueue([&pool, num_tasks]() {
            std::vector<std::future<double>> children;
            children.reserve(num_tasks);
            for (size_t i = 0; i < num_tasks; ++i) {
                children.push_back(pool.enqueue(compute_work, i, num_tasks));
            }
            return children;
        });

        auto children = parent.get();
        for (auto& f : children) {
            benchmark::DoNotOptimize(f.get());
        }
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_GlobalQueue_WorkerSpawned)->Arg(20000)->Unit(benchmark::kMillisecond)->UseRealTime();

static void BM_WorkStealing_WorkerSpawned(benchmark::State& state) {
    const size_t num_tasks = static_cast<size_t>(state.range(0));
    WorkStealingPool pool(std::thread::hardware_concurrency());

    for (auto _ : state) {
        auto parent = pool.enqueue([&pool, num_tasks]() {
            std::vector<std::future<double>> children;
            children.reserve(num_tasks);
            for (size_t i = 0; i < num_tasks; ++i) {
                // Uses my_pool == this fast path -> pushes to local deque!
                children.push_back(pool.enqueue(compute_work, i, num_tasks));
            }
            return children;
        });

        auto children = parent.get();
        for (auto& f : children) {
            benchmark::DoNotOptimize(f.get());
        }
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_WorkStealing_WorkerSpawned)->Arg(20000)->Unit(benchmark::kMillisecond)->UseRealTime();

// =============================================================
// Suite 3: Pure Scheduling Overhead (Micro-Tasks)
// Shows lock contention between Global Queue vs Work-Stealing
// =============================================================
static void BM_GlobalQueue_MicroTasks(benchmark::State& state) {
    const size_t num_tasks = static_cast<size_t>(state.range(0));
    SimpleThreadPool pool(std::thread::hardware_concurrency());

    for (auto _ : state) {
        std::vector<std::future<int>> futures;
        futures.reserve(num_tasks);
        for (size_t i = 0; i < num_tasks; ++i) {
            futures.push_back(pool.enqueue([](int x) { return x * x; }, static_cast<int>(i)));
        }
        for (auto& f : futures) {
            benchmark::DoNotOptimize(f.get());
        }
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_GlobalQueue_MicroTasks)->Arg(50000)->Unit(benchmark::kMillisecond)->UseRealTime();

static void BM_WorkStealing_MicroTasks(benchmark::State& state) {
    const size_t num_tasks = static_cast<size_t>(state.range(0));
    WorkStealingPool pool(std::thread::hardware_concurrency());

    for (auto _ : state) {
        std::vector<std::future<int>> futures;
        futures.reserve(num_tasks);
        for (size_t i = 0; i < num_tasks; ++i) {
            futures.push_back(pool.enqueue([](int x) { return x * x; }, static_cast<int>(i)));
        }
        for (auto& f : futures) {
            benchmark::DoNotOptimize(f.get());
        }
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_WorkStealing_MicroTasks)->Arg(50000)->Unit(benchmark::kMillisecond)->UseRealTime();

BENCHMARK_MAIN();

