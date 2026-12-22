#include "p2p/domain/risk.hpp"

#include <algorithm>

namespace p2p::domain {
namespace {

int rating_risk(int rating) noexcept {
  // rating 100 -> 0; rating <= 60 -> 40; отрицательный и >100 — консервативно.
  const int clamped = std::clamp(rating, 0, 100);
  return std::clamp(100 - clamped, 0, 40);
}

int orders_risk(int completed_orders) noexcept {
  if (completed_orders < 10) return 20;
  if (completed_orders < 50) return 10;
  return 0;
}

int age_risk(int account_age_days) noexcept {
  if (account_age_days < 30) return 20;
  if (account_age_days < 180) return 10;
  return 0;
}

int kind_risk(PaymentMethodKind kind) noexcept {
  switch (kind) {
    case PaymentMethodKind::bank:
      return 5;
    case PaymentMethodKind::psp:
      return 10;
    case PaymentMethodKind::cash:
      return 15;
    case PaymentMethodKind::crypto:
      return 20;
    case PaymentMethodKind::unknown:
      return 20;
  }
  return 20;
}

}  // namespace

RiskScore RiskPolicy::calculate(const RiskInput& input) noexcept {
  RiskFactors factors;
  factors.rating = rating_risk(input.counterparty_rating);
  factors.orders = orders_risk(input.completed_orders);
  factors.age = age_risk(input.account_age_days);

  const int base_payment = kind_risk(input.payment_method_kind);
  // ADR-014 §5.2: max(kind_risk, 20) — запись чёрного списка не понижает риск.
  factors.payment =
      input.payment_method_blacklisted ? std::max(base_payment, 20) : base_payment;

  RiskScore score;
  score.factors = factors;
  score.value = std::clamp(factors.rating + factors.orders + factors.age + factors.payment, 0, 100);
  return score;
}

}  // namespace p2p::domain
