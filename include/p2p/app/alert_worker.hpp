#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>

#include "p2p/app/alert_key.hpp"
#include "p2p/app/messages.hpp"
#include "p2p/app/ports.hpp"
#include "p2p/app/risk_service.hpp"
#include "p2p/app/scan_service.hpp"
#include "p2p/domain/alert.hpp"
#include "p2p/domain/ports/alert_repository.hpp"

namespace p2p::app {

struct AlertWorkerRunResult {
  std::size_t alerts_sent = 0;
  std::size_t rules_checked = 0;
  std::size_t skipped_filter = 0;
  std::size_t skipped_risk = 0;
  std::size_t skipped_threshold = 0;
  std::size_t skipped_quiet = 0;
  std::size_t skipped_dup = 0;
};

// Фоновый воркер алертов (ADR-016): периодически сканирует рынок и рассылает
// уведомления по включённым правилам. Отправка инжектируется (app не знает Telegram).
class AlertWorker {
 public:
  using NowFn = std::function<std::chrono::system_clock::time_point()>;
  using SendFn = std::function<void(const OutgoingMessage&)>;

  AlertWorker(ScanService& scans,
              RiskService& risk,
              domain::IAlertRepository& alerts,
              ILogSink& log,
              SendFn send,
              std::chrono::seconds interval = std::chrono::seconds{300},
              NowFn now = [] { return std::chrono::system_clock::now(); });

  // Запуск фонового потока. При interval <= 0 — no-op.
  void start();
  // Остановка: флаг + notify + join. Идемпотентно.
  void stop();
  ~AlertWorker();

  // Один проход (для тестов и для потока).
  [[nodiscard]] AlertWorkerRunResult run_once();

  AlertWorker(const AlertWorker&) = delete;
  AlertWorker& operator=(const AlertWorker&) = delete;

 private:
  void loop();
  [[nodiscard]] bool in_quiet_hours(
      const std::optional<std::pair<std::string, std::string>>& quiet_hours,
      std::chrono::system_clock::time_point now) const;
  [[nodiscard]] bool try_insert_dedup(const AlertKey& key,
                                      std::chrono::system_clock::time_point now);
  void cleanup_dedup(std::chrono::system_clock::time_point now);

  ScanService& scans_;
  RiskService& risk_;
  domain::IAlertRepository& alerts_;
  ILogSink& log_;
  SendFn send_;
  std::chrono::seconds interval_;
  NowFn now_;

  std::thread thread_;
  std::mutex mu_;
  std::condition_variable cv_;
  std::atomic<bool> stop_{false};
  bool started_ = false;

  std::mutex dedup_mu_;
  std::unordered_map<AlertKey, std::chrono::system_clock::time_point, AlertKeyHash> dedup_;
};

}  // namespace p2p::app
