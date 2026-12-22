#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

namespace p2p::domain {

enum class BlacklistType { payment_method, counterparty };
enum class BlacklistStatus { pending, approved, rejected };

// Запись чёрного списка (ADR-014 §5.2). Время создаётся/обновляется репозиторием,
// а не сервисом: в БД это now(), в фейках — фиксированное значение.
struct BlacklistEntry {
  std::int64_t id{0};
  BlacklistType type{BlacklistType::payment_method};
  std::string value_hash;
  std::optional<std::string> reason;
  BlacklistStatus status{BlacklistStatus::pending};
  std::int64_t added_by{0};  // внутренний User::id
  std::optional<std::int64_t> moderated_by;
  std::optional<std::chrono::system_clock::time_point> moderated_at;
  std::optional<std::chrono::system_clock::time_point> created_at;
};

}  // namespace p2p::domain
