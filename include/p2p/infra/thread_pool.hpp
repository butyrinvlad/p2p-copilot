#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace p2p::infra {

// Пул воркеров: polling-поток только принимает апдейты, тяжёлая обработка (БД, отправка)
// уходит сюда. Очередь ограничена, чтобы всплеск не съел память.
class ThreadPool {
 public:
  explicit ThreadPool(std::size_t thread_count, std::size_t max_queue = 1024);
  ~ThreadPool();

  ThreadPool(const ThreadPool&) = delete;
  ThreadPool& operator=(const ThreadPool&) = delete;
  ThreadPool(ThreadPool&&) = delete;
  ThreadPool& operator=(ThreadPool&&) = delete;

  // false — очередь заполнена, задача не принята.
  [[nodiscard]] bool try_submit(std::function<void()> task);

  // Дренаж очереди и остановка потоков. Идемпотентно.
  void shutdown() noexcept;

  [[nodiscard]] std::size_t queued() const;

 private:
  void worker_loop();

  mutable std::mutex mutex_;
  std::condition_variable has_work_;
  std::deque<std::function<void()>> tasks_;
  std::vector<std::thread> workers_;
  std::size_t max_queue_;
  bool stopping_{false};
};

}  // namespace p2p::infra
