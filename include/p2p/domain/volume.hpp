#pragma once

#include <stdexcept>

#include "p2p/domain/money.hpp"
#include "p2p/domain/offer.hpp"

namespace p2p::domain {

// Перевод лимита в фиате в объём в активе: fiat / price.
// Режим округления задаётся явно: для нижней границы — up, для верхней — down.
[[nodiscard]] Usdt asset_for_fiat(const Rub& fiat, const Rub& price, Rounding mode);

// Максимальный объём, который одновременно:
// - не меньше min_amount обеих ставок,
// - не больше max_amount обеих ставок,
// - не больше available обеих ставок,
// - не больше желаемого объёма.
// Если непротиворечивого объёма нет — возвращает 0.
[[nodiscard]] Usdt feasible_volume(const P2POffer& buy, const P2POffer& sell, const Usdt& desired);

}  // namespace p2p::domain
