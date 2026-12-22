#pragma once

#include <optional>
#include <string_view>

namespace p2p::domain {

// Валюты MVP. Новая валюта = новая специализация CurrencyTraits (см. money.hpp),
// а не новый класс денег.
enum class Currency { rub, usdt, usdc };

[[nodiscard]] std::string_view to_iso(Currency currency) noexcept;

[[nodiscard]] std::optional<Currency> from_iso(std::string_view iso) noexcept;

}  // namespace p2p::domain
