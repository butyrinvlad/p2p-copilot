#pragma once

#include "p2p/domain/money.hpp"
#include "p2p/domain/percent.hpp"

namespace p2p::domain {

// Политика прибыли (ADR-012). В расчёте нет магических чисел: все издержки — параметры.
struct ProfitParams {
  Percent exchange_fee_buy;   // комиссия площадки на покупку, % от стоимости покупки
  Percent exchange_fee_sell;  // комиссия площадки на продажу, % от выручки
  Percent payment_fee_buy;    // платёжная/выводная комиссия на покупке, % от стоимости покупки
  Percent payment_fee_sell;   // то же на продаже, % от выручки
  Percent slippage_buy;       // ухудшение цены покупки, %
  Percent slippage_sell;      // ухудшение цены продажи, %

  // Все проценты в [0, 100%); продажные издержки в сумме тоже < 100%.
  void validate() const;
};

struct ProfitInput {
  Rub buy_price;   // цена 1 USDT в RUB
  Rub sell_price;  // цена 1 USDT в RUB
  Usdt amount;     // объём в USDT
};

struct ProfitResult {
  Rub effective_buy_price;   // buy_price с учётом slippage_buy
  Rub effective_sell_price;  // sell_price с учётом slippage_sell
  Rub buy_cost;              // effective_buy_price × amount
  Rub sell_proceeds;         // effective_sell_price × amount
  Rub exchange_fees;         // комиссии площадок, каждая округлена вверх
  Rub payment_fees;          // платёжные комиссии, каждая округлена вверх
  Rub slippage_cost;         // справочно; в net_profit уже учтена через эффективные цены
  Rub gross_profit;          // sell_proceeds − buy_cost
  Rub risk_cost;             // ADR-012: в MVP всегда 0
  Rub total_fees;            // exchange + payment + risk_cost
  Rub net_profit;            // gross_profit − total_fees
  Percent net_profit_pct;    // от buy_cost (вложенный капитал), half_even
  Rub break_even_sell_price; // верхняя оценка минимальной цены продажи при net >= 0
  bool is_profitable{false}; // net_profit > 0
};

[[nodiscard]] ProfitResult calculate_profit(const ProfitInput& input, const ProfitParams& params);

}  // namespace p2p::domain
