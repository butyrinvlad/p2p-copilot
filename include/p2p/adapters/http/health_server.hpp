#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace p2p::adapters::http {

struct HealthProbe {
  std::string name;
  std::function<bool()> check;
};

// Служебный HTTP-сервер (ADR-002): только GET /healthz и GET /readyz.
// Тело ответов не содержит DSN, токенов и версий зависимостей.
class HealthServer {
 public:
  HealthServer(std::string host, std::uint16_t port, std::vector<HealthProbe> probes);
  ~HealthServer();

  HealthServer(const HealthServer&) = delete;
  HealthServer& operator=(const HealthServer&) = delete;
  HealthServer(HealthServer&&) = delete;
  HealthServer& operator=(HealthServer&&) = delete;

  // Бросает std::runtime_error, если порт занят или адрес недоступен.
  void start();

  void stop() noexcept;

 private:
  struct Impl;

  std::vector<HealthProbe> probes_;
  std::unique_ptr<Impl> impl_;
};

}  // namespace p2p::adapters::http
