#pragma once

#include <deque>
#include <functional>
#include <mutex>
#include <queue>

    // Thread safe task queue
    struct TaskQueue
    {
        void Add(std::function<void()> aFunction) noexcept;
        size_t Drain() noexcept;

        void UnsafeAdd(std::function<void()> aFunction) noexcept;


    private:

        std::mutex m_mutex;
        std::queue<std::function<void()>> m_tasks;
    };
