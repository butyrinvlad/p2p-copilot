#include "p2p/domain/volume.hpp"

#include <stdexcept>

namespace p2p::domain {

Usdt asset_for_fiat(const Rub& fiat, const Rub& price, Rounding mode) {
  if (price.is_zero()) throw std::invalid_argument("price must be positive");
  if (fiat.is_negative()) throw std::invalid_argument("fiat amount must not be negative");

  const Wide numerator = detail::mul_wide(fiat.minor(), detail::kScale);
  return Usdt::from_minor(detail::div_round(numerator, price.minor(), mode));
}

Usdt feasible_volume(const P2POffer& buy, const P2POffer& sell, const Usdt& desired) {
  if (desired.is_negative()) throw std::invalid_argument("desired volume must not be negative");

  const Usdt buy_min = asset_for_fiat(buy.limits.min_amount, buy.price, Rounding::up);
  const Usdt buy_max = asset_for_fiat(buy.limits.max_amount, buy.price, Rounding::down);
  const Usdt sell_min = asset_for_fiat(sell.limits.min_amount, sell.price, Rounding::up);
  const Usdt sell_max = asset_for_fiat(sell.limits.max_amount, sell.price, Rounding::down);

  Usdt volume = desired;
  for (const auto* bound : {&buy_max, &sell_max, &buy.limits.available, &sell.limits.available}) {
    if (*bound < volume) volume = *bound;
  }

  const Usdt min_required = buy_min < sell_min ? sell_min : buy_min;
  if (volume < min_required) return Usdt{};

  return volume;
}

}  // namespace p2p::domain
