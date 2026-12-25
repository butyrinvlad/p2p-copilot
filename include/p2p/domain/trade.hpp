#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include "p2p/domain/dynamic_money.hpp"
#include "p2p/domain/percent.hpp"

namespace p2p::domain {

// Сделка журнала — неизменяемый снимок: результат и процент считаются
// в момент добавления и хранятся рядом с исходными ценами.
struct Trade {
  std::int64_t id = 0;
  std::int64_t user_id = 0;
  std::string platform_code;
  std::string asset;
  std::string fiat;
  DynamicMoney buy_price;
  DynamicMoney sell_price;
  DynamicMoney volume;
  DynamicMoney fees;
  DynamicMoney net_profit;
  Percent net_profit_pct;
  std::optional<std::string> payment_method_code;
  std::optional<std::string> notes;
  std::chrono::system_clock::time_point created_at{};
};

// buy_price/sell_price/fees — в фиате одной валюты, volume — в активе.
struct TradeResult {
  DynamicMoney net_profit;
  Percent net_profit_pct;
};

[[nodiscard]] TradeResult calculate_trade_result(const DynamicMoney& buy_price,
                                                 const DynamicMoney& sell_price,
                                                 const DynamicMoney& volume,
                                                 const DynamicMoney& fees);

}  // namespace p2p::domain
