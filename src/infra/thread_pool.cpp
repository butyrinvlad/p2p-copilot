#include "p2p/infra/thread_pool.hpp"

#include <stdexcept>
#include <utility>

namespace p2p::infra {

ThreadPool::ThreadPool(std::size_t thread_count, std::size_t max_queue)
    : max_queue_(max_queue == 0 ? 1 : max_queue) {
  if (thread_count == 0) throw std::invalid_argument("thread pool requires at least one worker");

  workers_.reserve(thread_count);
  for (std::size_t i = 0; i < thread_count; ++i) {
    workers_.emplace_back([this] { worker_loop(); });
  }
}

ThreadPool::~ThreadPool() { shutdown(); }

bool ThreadPool::try_submit(std::function<void()> task) {
  {
    std::lock_guard lock{mutex_};
    if (stopping_ || tasks_.size() >= max_queue_) return false;
    tasks_.push_back(std::move(task));
  }
  has_work_.notify_one();
  return true;
}

void ThreadPool::shutdown() noexcept {
  {
    std::lock_guard lock{mutex_};
    if (stopping_ && workers_.empty()) return;
    stopping_ = true;
  }
  has_work_.notify_all();

  for (auto& worker : workers_) {
    if (worker.joinable()) {
      try {
        worker.join();
      } catch (...) {
      }
    }
  }
  workers_.clear();
}

std::size_t ThreadPool::queued() const {
  std::lock_guard lock{mutex_};
  return tasks_.size();
}

void ThreadPool::worker_loop() {
  for (;;) {
    std::function<void()> task;
    {
      std::unique_lock lock{mutex_};
      has_work_.wait(lock, [this] { return stopping_ || !tasks_.empty(); });

      if (tasks_.empty()) {
        if (stopping_) return;  // очередь пуста и остановка запрошена — выходим
        continue;
      }

      task = std::move(tasks_.front());
      tasks_.pop_front();
    }

    try {
      task();
    } catch (...) {
      // Задача не должна ронять воркер: ошибки логирует вызывающий код.
    }
  }
}

}  // namespace p2p::infra
