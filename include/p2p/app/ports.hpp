#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace p2p::app {

// Порты приложения. Реализации живут в infra/adapters: app не знает,
// что за ними spdlog, Redis или PostgreSQL.

class ILogSink {
 public:
  virtual ~ILogSink() = default;
  virtual void info(std::string_view message) = 0;
  virtual void warn(std::string_view message) = 0;
};

class IHasher {
 public:
  virtual ~IHasher() = default;
  [[nodiscard]] virtual std::string sha256(std::string_view data) = 0;
};

class IUpdateDedup {
 public:
  virtual ~IUpdateDedup() = default;

  // true — апдейт встречается впервые; false — дубликат, обрабатывать не нужно.
  [[nodiscard]] virtual bool first_seen(std::int64_t update_id) = 0;
};

}  // namespace p2p::app
