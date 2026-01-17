#include <boost/fiber/all.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <iostream>
#include <thread>
#include <utility>
#include <vector>

#include <mutex> // std::unique_lock

namespace bf = boost::fibers;

class GreenExecutorMT {
public:
    // thread_count — общее число потоков, участвующих в work-stealing,
    // включая текущий (создатель объекта).
    explicit GreenExecutorMT(std::size_t thread_count)
        : n_(thread_count < 1 ? 1 : thread_count)
        , barrier_(static_cast<unsigned>(n_))
    {
        // Запускаем N-1 воркер-потоков
        workers_.reserve(n_ > 0 ? n_ - 1 : 0);
        for (std::size_t i = 0; i + 1 < n_; ++i) {
            workers_.emplace_back([this] { worker_thread(); });
        }

        // Регистрируем текущий поток в work-stealing
        bf::use_scheduling_algorithm<bf::algo::work_stealing>(
            static_cast<unsigned>(n_));

        // Ждём, пока все потоки поставят scheduling algorithm
        barrier_.wait();
    }

    GreenExecutorMT(GreenExecutorMT const&) = delete;
    GreenExecutorMT& operator=(GreenExecutorMT const&) = delete;

    template <class F>
    void PostWork(F&& functor) {
        // Создаём fiber в текущем потоке.
        // Он станет runnable, и другие потоки смогут его "украсть".
        bf::fiber(std::forward<F>(functor)).detach();
    }

    ~GreenExecutorMT() {
        stop_.store(true, std::memory_order_release);
        cv_.notify_all();
        for (auto& t : workers_) {
            if (t.joinable()) t.join();
        }
    }

private:
    void worker_thread() {
        bf::use_scheduling_algorithm<bf::algo::work_stealing>(
            static_cast<unsigned>(n_));

        barrier_.wait();

        // Держим поток живым: main-fiber ждёт, отдавая управление scheduler'у.
        std::unique_lock<bf::mutex> lk(mtx_);
        cv_.wait(lk, [this] { return stop_.load(std::memory_order_acquire); });
    }

private:
    std::size_t n_;
    std::vector<std::thread> workers_;

    bf::condition_variable_any cv_;
    bf::mutex mtx_;
    bf::barrier barrier_;

    std::atomic_bool stop_{false};
};


constexpr int64_t PARALLEL_FIBERS = 1000;
constexpr int64_t EACH_FIBER_RESCHEDULE_COUNT = 100000;
std::atomic_int64_t fibers_stopped = 0;

void create_task(GreenExecutorMT& pool, int64_t reschedule_count) {
    if (reschedule_count > 0) {
        pool.PostWork([&pool, reschedule_count] {
            create_task(pool, reschedule_count - 1);
        });
    } else {
        fibers_stopped.fetch_add(1, std::memory_order_relaxed);
    }
}

int main() {
    using clock = std::chrono::steady_clock;

    GreenExecutorMT pool(8);

    auto t0 = clock::now();
    for (int i = 0; i < PARALLEL_FIBERS; ++i) {
        create_task(pool, EACH_FIBER_RESCHEDULE_COUNT);
    }

    while (fibers_stopped.load(std::memory_order_relaxed) < PARALLEL_FIBERS) {
        boost::this_fiber::yield();
    }

    auto t1 = clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();

    std::cout << "elapsed:   " << ms << " ms\n";
}
