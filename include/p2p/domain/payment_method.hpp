#pragma once

#include <string_view>

namespace p2p::domain {

// Вид способа оплаты из payment_methods.kind (миграция 0004).
// Неизвестное значение не бросает исключение, а даёт максимальный риск (ADR-014 §2.6).
enum class PaymentMethodKind { bank, psp, cash, crypto, unknown };

[[nodiscard]] std::string_view to_string(PaymentMethodKind kind) noexcept;
[[nodiscard]] PaymentMethodKind payment_method_kind_from_string(std::string_view value) noexcept;

}  // namespace p2p::domain
