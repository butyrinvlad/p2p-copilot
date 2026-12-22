#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

#include "p2p/app/ports.hpp"

namespace p2p::infra {

// Дедупликация апдейтов по update_id. Живёт в памяти: это защита от повторной доставки,
// а не источник истины. Идемпотентность записи согласия обеспечивает БД.
class MemoryUpdateDedup final : public app::IUpdateDedup {
 public:
  explicit MemoryUpdateDedup(std::size_t capacity = 10000,
                             std::chrono::seconds ttl = std::chrono::seconds{3600});

  [[nodiscard]] bool first_seen(std::int64_t update_id) override;

 private:
  struct Entry {
    std::int64_t update_id;
    std::chrono::steady_clock::time_point expires_at;
  };

  void evict_expired(std::chrono::steady_clock::time_point now);

  std::mutex mutex_;
  std::size_t capacity_;
  std::chrono::seconds ttl_;
  std::unordered_map<std::int64_t, std::chrono::steady_clock::time_point> seen_;
  std::deque<Entry> order_;
};

class Sha256Hasher final : public app::IHasher {
 public:
  [[nodiscard]] std::string sha256(std::string_view data) override;
};

// Мост app -> spdlog: app-слой не тянет зависимость на логирование.
class SpdlogLogSink final : public app::ILogSink {
 public:
  void info(std::string_view message) override;
  void warn(std::string_view message) override;
};

}  // namespace p2p::infra
