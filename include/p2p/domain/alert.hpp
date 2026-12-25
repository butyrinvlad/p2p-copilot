#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "p2p/domain/dynamic_money.hpp"

namespace p2p::domain {

// Правило алерта (ADR-016). Пустой список фильтров = нет фильтра по этому полю.
struct Alert {
  std::int64_t id = 0;
  std::int64_t user_id = 0;
  std::optional<DynamicMoney> min_net_profit;  // валюта внутри DynamicMoney
  std::optional<int> max_risk;                 // 0..100
  std::vector<std::string> assets;
  std::vector<std::string> fiats;
  std::vector<std::string> payment_methods;
  std::optional<std::pair<std::string, std::string>> quiet_hours;  // "22:00", "08:00" (UTC)
  bool enabled = true;
  std::chrono::system_clock::time_point created_at{};
};

// Правило + Telegram id владельца (результат JOIN users в list_enabled).
struct EnabledAlert {
  Alert alert;
  std::int64_t tg_user_id = 0;
};

}  // namespace p2p::domain
