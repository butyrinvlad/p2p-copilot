#include "p2p/domain/trade.hpp"

namespace p2p::domain {

TradeResult calculate_trade_result(const DynamicMoney& buy_price,
                                   const DynamicMoney& sell_price,
                                   const DynamicMoney& volume,
                                   const DynamicMoney& fees) {
  if (buy_price.currency() != sell_price.currency() ||
      buy_price.currency() != fees.currency()) {
    throw NumericError("calculate_trade_result: fiat currency mismatch");
  }
  if (buy_price.minor() <= 0) {
    throw NumericError("calculate_trade_result: buy_price must be positive");
  }
  if (sell_price.minor() <= 0) {
    throw NumericError("calculate_trade_result: sell_price must be positive");
  }
  if (volume.minor() <= 0) {
    throw NumericError("calculate_trade_result: volume must be positive");
  }
  if (fees.minor() < 0) {
    throw NumericError("calculate_trade_result: fees must not be negative");
  }

  const DynamicMoney buy_cost = price_for_quantity(buy_price, volume, Rounding::half_even);
  const DynamicMoney sell_proceeds = price_for_quantity(sell_price, volume, Rounding::half_even);
  const DynamicMoney net_profit = sell_proceeds - buy_cost - fees;

  // Комиссия и объём таковы, что стоимость покупки округлилась в ноль:
  // процент от нуля не определён.
  if (buy_cost.minor() <= 0) {
    throw NumericError("calculate_trade_result: buy cost must be positive");
  }

  // pct = net / buy_cost * 100% = net_minor * 10^8 / buy_cost_minor (micro-percent).
  const Wide numerator = detail::mul_wide(net_profit.minor(), Wide{Percent::kMicroPerUnit});
  const Wide micro = detail::div_round(numerator, buy_cost.minor(), Rounding::half_even);
  if (micro < -Wide{Percent::kMaxMicro} || micro > Wide{Percent::kMaxMicro}) {
    throw NumericError("calculate_trade_result: percent is out of range");
  }

  return TradeResult{net_profit, Percent::from_micro(static_cast<std::int64_t>(micro))};
}

}  // namespace p2p::domain
