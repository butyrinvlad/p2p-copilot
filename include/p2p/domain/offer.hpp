#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "p2p/domain/money.hpp"
#include "p2p/domain/payment_method.hpp"

namespace p2p::domain {

// Сторона со стороны пользователя: buy — пользователь покупает актив, sell — продаёт.
enum class OfferSide { buy, sell };

[[nodiscard]] std::string_view to_string(OfferSide side) noexcept;
[[nodiscard]] std::optional<OfferSide> offer_side_from_string(std::string_view value) noexcept;

// Лимиты одной ставки.
// ВАЖНО: min_amount/max_amount — в ФИАТЕ (RUB), available — в АКТИВЕ (USDT).
// Подбор объёма делает feasible_volume (volume.hpp); не сравнивайте эти поля напрямую.
struct OfferLimits {
  Rub min_amount;
  Rub max_amount;
  Usdt available;
};

// Ставка P2P-площадки в нормализованном виде: адаптер провайдера уже привёл
// платформенный формат к этому типу.
struct P2POffer {
  std::int64_t id{0};          // id в БД; 0 — ставка ещё не сохранена (например, из провайдера)
  std::int64_t snapshot_id{0}; // снимок, к которому относится ставка; 0 — не сохранена
  std::string external_id;
  std::string platform_code;
  OfferSide side{OfferSide::buy};
  Rub price;
  OfferLimits limits;
  std::string payment_method;
  int counterparty_rating{0};  // 0..100
  int completed_orders{0};
  int account_age_days{0};
  // Вид способа оплаты из payment_methods.kind; unknown — консервативно (риск 20).
  PaymentMethodKind payment_method_kind{PaymentMethodKind::unknown};
};

}  // namespace p2p::domain
