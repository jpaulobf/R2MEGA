#pragma once
#include <condition_variable>
#include <future>
#include <mutex>
#include <thread>
#include <utility>

namespace R2MEGA::Systems
{
    class EmulationWorker
    {
    public:
        EmulationWorker() : thread_([this]
                                    { run(); }) {}

        ~EmulationWorker()
        {
            {
                std::lock_guard lock(mutex_);
                stopping_ = true;
            }
            ready_.notify_one();
            thread_.join();
        }

        // A thread principal recolhe o resultado antes de despachar outro lote.
        std::future<void> submit(std::packaged_task<void()> job)
        {
            auto result = job.get_future();
            {
                std::lock_guard lock(mutex_);
                job_ = std::move(job);
            }
            ready_.notify_one();
            return result;
        }

    private:
        void run()
        {
            for (;;)
            {
                std::packaged_task<void()> job;
                {
                    std::unique_lock lock(mutex_);
                    ready_.wait(lock, [this]
                                { return stopping_ || job_.valid(); });
                    if (!job_.valid())
                        return;
                    job = std::move(job_);
                }
                job();
            }
        }

        std::mutex mutex_;
        std::condition_variable ready_;
        std::packaged_task<void()> job_;
        bool stopping_ = false;
        std::thread thread_;
    };
}