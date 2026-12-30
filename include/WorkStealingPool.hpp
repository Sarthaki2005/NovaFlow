#pragma once

#include <algorithm>
#include <atomic>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include <type_traits>
#include <vector>

class TaskWrapper {
    struct ImplBase {
        virtual void call() = 0;
        virtual ~ImplBase() = default;
    };

    template <typename F>
    struct Impl : ImplBase {
        F f;
        template <typename Fn>
        Impl(Fn&& fn) : f(std::forward<Fn>(fn)) {}
        void call() override { f(); }
    };

    std::unique_ptr<ImplBase> impl;

public:
    template <typename F, typename = std::enable_if_t<!std::is_same_v<std::decay_t<F>, TaskWrapper>>>
    TaskWrapper(F&& f)
        : impl(std::make_unique<Impl<std::decay_t<F>>>(std::forward<F>(f))) {}

    void operator()() {
        if (impl) impl->call();
    }

    TaskWrapper() = default;
    TaskWrapper(TaskWrapper&&) = default;
    TaskWrapper& operator=(TaskWrapper&&) = default;
};

class WorkStealingPool {
    struct LocalQueue {
        std::deque<TaskWrapper> queue;
        std::mutex mux;

        void push(TaskWrapper task) {
            std::lock_guard<std::mutex> lock(mux);
            queue.push_front(std::move(task));
        }

        bool try_pop(TaskWrapper& task) {
            std::lock_guard<std::mutex> lock(mux);
            if (queue.empty()) return false;
            task = std::move(queue.front());
            queue.pop_front();
            return true;
        }

        bool try_steal(TaskWrapper& task) {
            std::lock_guard<std::mutex> lock(mux);
            if (queue.empty()) return false;
            task = std::move(queue.back());
            queue.pop_back();
            return true;
        }
    };

    std::vector<std::thread> workers;
    std::vector<std::unique_ptr<LocalQueue>> local_queues;
    std::atomic<bool> stop{ false };
    std::atomic<size_t> total_tasks{ 0 };

    inline static thread_local WorkStealingPool* my_pool = nullptr;
    inline static thread_local size_t my_index = 0;

public:
    explicit WorkStealingPool(size_t thread_count = std::thread::hardware_concurrency()) {
        thread_count = std::max<size_t>(1, thread_count);

        for (size_t i = 0; i < thread_count; ++i) {
            local_queues.push_back(std::make_unique<LocalQueue>());
        }

        for (size_t i = 0; i < thread_count; ++i) {
            workers.emplace_back([this, i] {
                my_pool = this;
                my_index = i;

                while (true) {
                    TaskWrapper task;
                    bool found = false;

                    if (local_queues[my_index]->try_pop(task)) {
                        found = true;
                    } else {
                        for (size_t j = 0; j + 1 < local_queues.size(); ++j) {
                            size_t victim = (my_index + j + 1) % local_queues.size();
                            if (local_queues[victim]->try_steal(task)) {
                                found = true;
                                break;
                            }
                        }
                    }

                    if (found) {
                        task();
                        total_tasks--;
                    } else {
                        if (stop.load() && total_tasks.load() == 0) {
                            break;
                        }
                        std::this_thread::yield();
                    }
                }
            });
        }
    }

    template <typename F, typename... Args>
    auto enqueue(F&& f, Args&&... args) -> std::future<std::invoke_result_t<F, Args...>> {
        using return_type = std::invoke_result_t<F, Args...>;

        auto task = std::make_shared<std::packaged_task<return_type()>>(
            std::bind(std::forward<F>(f), std::forward<Args>(args)...)
        );

        std::future<return_type> res = task->get_future();
        TaskWrapper wrapped_task([task]() { (*task)(); });

        total_tasks++;
        if (my_pool == this) {
            local_queues[my_index]->push(std::move(wrapped_task));
        } else {
            static thread_local std::mt19937 gen(
                static_cast<unsigned int>(std::hash<std::thread::id>{}(std::this_thread::get_id()))
            );
            std::uniform_int_distribution<size_t> dist(0, local_queues.size() - 1);
            local_queues[dist(gen)]->push(std::move(wrapped_task));
        }

        return res;
    }

    ~WorkStealingPool() {
        stop = true;
        for (auto& worker : workers) {
            if (worker.joinable()) worker.join();
        }
    }

    size_t get_pending_tasks() const { return total_tasks.load(); }
};
