#pragma once

#include "p2p/domain/payment_method.hpp"

namespace p2p::domain {

// Вход риск-модели (ADR-014 §2). Поля — сырые данные ставки:
// counterparty_rating 0..100, completed_orders/account_age_days >= 0.
// Значения вне диапазона клампятся консервативно (0/неизвестно -> максимум фактора).
struct RiskInput {
  int counterparty_rating{0};
  int completed_orders{0};
  int account_age_days{0};
  PaymentMethodKind payment_method_kind{PaymentMethodKind::unknown};
  // approved-запись чёрного списка по способу оплаты глобальна (ADR-014 §5.2).
  bool payment_method_blacklisted{false};
};

struct RiskFactors {
  int rating{0};   // 0..40
  int orders{0};   // 0..20
  int age{0};      // 0..20
  int payment{0};  // 0..20

  [[nodiscard]] friend bool operator==(const RiskFactors&, const RiskFactors&) = default;
};

// Шкала 0..100: больше — рискованнее. Сумма факторов = value.
struct RiskScore {
  int value{0};
  RiskFactors factors;

  [[nodiscard]] friend bool operator==(const RiskScore&, const RiskScore&) = default;
};

// ADR-014: чистая доменная функция без БД и Telegram.
// Риск не вычитается из net_profit (ADR-012) — это отдельная справочная оценка.
class RiskPolicy {
 public:
  [[nodiscard]] static RiskScore calculate(const RiskInput& input) noexcept;
};

}  // namespace p2p::domain
