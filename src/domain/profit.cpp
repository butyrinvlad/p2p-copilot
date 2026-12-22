#include "p2p/domain/profit.hpp"

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace p2p::domain {
namespace {

void require_percent_range(Percent value, std::string_view name) {
  if (value.is_negative()) {
    throw std::invalid_argument(std::string{name} + " must not be negative");
  }
  if (value.micro() >= Percent::kMicroPerUnit) {
    throw std::invalid_argument(std::string{name} + " must be less than 100%");
  }
}

void require_non_negative(const Rub& value, std::string_view name) {
  if (value.is_negative()) throw std::invalid_argument(std::string{name} + " must not be negative");
}

// Доля в micro-percent: numerator / denominator.
Percent ratio_percent(const Rub& numerator, const Rub& denominator) {
  const Wide scaled = detail::div_round(
      detail::mul_wide(numerator.minor(), static_cast<Wide>(Percent::kMicroPerUnit)),
      denominator.minor(), Rounding::half_even);

  if (scaled > std::numeric_limits<std::int64_t>::max() ||
      scaled < std::numeric_limits<std::int64_t>::min()) {
    throw NumericError("net profit percent is out of range");
  }
  return Percent::from_micro(static_cast<std::int64_t>(scaled));
}

// Верхняя (консервативная) оценка цены продажи, при которой net >= 0.
// Округление вверх на каждом шаге: цена не занижается.
Rub break_even_price(const Rub& outflow, const Usdt& amount, Percent sell_fees,
                     Percent sell_slippage) {
  try {
    const Wide proceeds_needed = detail::div_round(
        detail::mul_wide(outflow.minor(), detail::kScale),
        static_cast<Wide>(Percent::kMicroPerUnit - sell_fees.micro()), Rounding::up);

    const Wide effective_price = detail::div_round(
        detail::mul_wide(proceeds_needed, detail::kScale), amount.minor(), Rounding::up);

    const Wide price = detail::div_round(
        detail::mul_wide(effective_price, detail::kScale),
        static_cast<Wide>(Percent::kMicroPerUnit - sell_slippage.micro()), Rounding::up);

    return Rub::from_minor(price);
  } catch (const NumericError&) {
    // Цена вне представимого диапазона: возвращаем максимум, чтобы не валить расчёт прибыли.
    return Rub::from_minor(detail::kMaxMinor);
  }
}

}  // namespace

void ProfitParams::validate() const {
  require_percent_range(exchange_fee_buy, "exchange_fee_buy");
  require_percent_range(exchange_fee_sell, "exchange_fee_sell");
  require_percent_range(payment_fee_buy, "payment_fee_buy");
  require_percent_range(payment_fee_sell, "payment_fee_sell");
  require_percent_range(slippage_buy, "slippage_buy");
  require_percent_range(slippage_sell, "slippage_sell");

  const std::int64_t sell_side = exchange_fee_sell.micro() + payment_fee_sell.micro();
  if (sell_side >= Percent::kMicroPerUnit) {
    throw std::invalid_argument("sell-side fees must sum to less than 100%");
  }
  if (sell_side + slippage_sell.micro() >= Percent::kMicroPerUnit) {
    throw std::invalid_argument("sell-side fees plus slippage must sum to less than 100%");
  }
}

ProfitResult calculate_profit(const ProfitInput& input, const ProfitParams& params) {
  params.validate();
  require_non_negative(input.buy_price, "buy_price");
  require_non_negative(input.sell_price, "sell_price");
  if (input.amount.is_negative()) throw std::invalid_argument("amount must not be negative");

  ProfitResult result;

  // 1. Проскальзывание ухудшает цену: покупка дороже, продажа дешевле.
  const Rub buy_slippage = apply_percent(input.buy_price, params.slippage_buy, Rounding::half_even);
  const Rub sell_slippage =
      apply_percent(input.sell_price, params.slippage_sell, Rounding::half_even);

  result.effective_buy_price = input.buy_price + buy_slippage;
  result.effective_sell_price = input.sell_price - sell_slippage;

  // 2. Стоимость покупки и выручка от продажи.
  result.buy_cost = price_for_quantity(result.effective_buy_price, input.amount, Rounding::half_even);
  result.sell_proceeds =
      price_for_quantity(result.effective_sell_price, input.amount, Rounding::half_even);

  // Справочная стоимость проскальзывания: в net_profit она уже сидит в эффективных ценах.
  result.slippage_cost = price_for_quantity(buy_slippage, input.amount, Rounding::half_even) +
                         price_for_quantity(sell_slippage, input.amount, Rounding::half_even);

  // 3. Комиссии: каждая округляется вверх — в пользу площадки.
  const Rub exchange_fee_buy = apply_percent(result.buy_cost, params.exchange_fee_buy, Rounding::up);
  const Rub exchange_fee_sell =
      apply_percent(result.sell_proceeds, params.exchange_fee_sell, Rounding::up);
  const Rub payment_fee_buy = apply_percent(result.buy_cost, params.payment_fee_buy, Rounding::up);
  const Rub payment_fee_sell = apply_percent(result.sell_proceeds, params.payment_fee_sell, Rounding::up);

  result.exchange_fees = exchange_fee_buy + exchange_fee_sell;
  result.payment_fees = payment_fee_buy + payment_fee_sell;

  // 4. Прибыль. ADR-012: risk_cost = 0 в MVP, риск-скор в деньги не подмешивается.
  result.gross_profit = result.sell_proceeds - result.buy_cost;
  result.risk_cost = Rub{};
  result.total_fees = result.exchange_fees + result.payment_fees + result.risk_cost;
  result.net_profit = result.gross_profit - result.total_fees;
  result.is_profitable = result.net_profit.minor() > 0;

  // 5. Рентабельность от вложенного капитала (buy_cost).
  if (!result.buy_cost.is_zero()) {
    result.net_profit_pct = ratio_percent(result.net_profit, result.buy_cost);
  }

  // 6. Break-even имеет смысл только при ненулевом объёме.
  if (!input.amount.is_zero()) {
    const Rub outflow = result.buy_cost + exchange_fee_buy + payment_fee_buy;
    const Percent sell_fees = params.exchange_fee_sell + params.payment_fee_sell;
    result.break_even_sell_price =
        break_even_price(outflow, input.amount, sell_fees, params.slippage_sell);
  }

  return result;
}

}  // namespace p2p::domain
