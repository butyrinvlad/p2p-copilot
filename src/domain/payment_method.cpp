#include "p2p/domain/payment_method.hpp"

namespace p2p::domain {

std::string_view to_string(PaymentMethodKind kind) noexcept {
  switch (kind) {
    case PaymentMethodKind::bank:
      return "bank";
    case PaymentMethodKind::psp:
      return "psp";
    case PaymentMethodKind::cash:
      return "cash";
    case PaymentMethodKind::crypto:
      return "crypto";
    case PaymentMethodKind::unknown:
      return "unknown";
  }
  return "unknown";
}

PaymentMethodKind payment_method_kind_from_string(std::string_view value) noexcept {
  if (value == "bank") return PaymentMethodKind::bank;
  if (value == "psp") return PaymentMethodKind::psp;
  if (value == "cash") return PaymentMethodKind::cash;
  if (value == "crypto") return PaymentMethodKind::crypto;
  return PaymentMethodKind::unknown;
}

}  // namespace p2p::domain
