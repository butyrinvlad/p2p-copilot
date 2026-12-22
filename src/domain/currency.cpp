#include "p2p/domain/currency.hpp"

#include <array>
#include <utility>

namespace p2p::domain {
namespace {

constexpr std::array<std::pair<Currency, std::string_view>, 3> kCurrencyIso{{
    {Currency::rub, "RUB"},
    {Currency::usdt, "USDT"},
    {Currency::usdc, "USDC"},
}};

}  // namespace

std::string_view to_iso(Currency currency) noexcept {
  for (const auto& [value, iso] : kCurrencyIso) {
    if (value == currency) return iso;
  }
  return {};
}

std::optional<Currency> from_iso(std::string_view iso) noexcept {
  for (const auto& [value, name] : kCurrencyIso) {
    if (name == iso) return value;
  }
  return std::nullopt;
}

}  // namespace p2p::domain
