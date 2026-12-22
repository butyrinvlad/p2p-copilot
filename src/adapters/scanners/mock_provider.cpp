#include "p2p/adapters/scanners/mock_provider.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace p2p::adapters::scanners {
namespace {

// splitmix64: только целочисленные операции, поведение не зависит от реализации stdlib.
// std::uniform_int_distribution для этого не годится — её алгоритм стандартом не зафиксирован.
std::uint64_t mix(std::uint64_t value) {
  value += 0x9E3779B97F4A7C15ULL;
  std::uint64_t z = value;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31);
}

constexpr std::int64_t kBasePriceMinor = 9'000'000'000;      // 90.00 RUB
constexpr std::int64_t kSideShiftMinor = 100'000'000;        // ±1.00 RUB между сторонами
constexpr std::int64_t kPriceJitterMinor = 150'000'000;      // ±1.50 RUB

constexpr std::int64_t kMinAmountBaseMinor = 100'000'000'000;      // 1 000.00 RUB
constexpr std::int64_t kMinAmountSpanMinor = 400'000'000'000;      // +4 000.00 RUB
constexpr std::int64_t kMaxAmountExtraMinor = 1'000'000'000'000;   // +10 000.00 RUB
constexpr std::int64_t kMaxAmountSpanMinor = 9'000'000'000'000;    // +90 000.00 RUB

constexpr std::int64_t kAvailableBaseMinor = 10'000'000'000;   // 100 USDT
constexpr std::int64_t kAvailableSpanMinor = 490'000'000'000;  // +4 900 USDT

std::int64_t pick(std::uint64_t random, std::int64_t base, std::int64_t span) {
  return base + static_cast<std::int64_t>(random % static_cast<std::uint64_t>(span + 1));
}

// Соответствие кодов mock-провайдера виду способа оплаты (ADR-014 §2.4).
// Незнакомый код — unknown: риск-модель трактует его консервативно (20).
domain::PaymentMethodKind kind_from_mock_code(std::string_view code) {
  using domain::PaymentMethodKind;
  if (code == "sber" || code == "tinkoff") return PaymentMethodKind::bank;
  if (code == "sbp") return PaymentMethodKind::psp;
  if (code == "cash") return PaymentMethodKind::cash;
  return PaymentMethodKind::unknown;
}

}  // namespace

MockProvider::MockProvider(MockProviderOptions options) : options_(std::move(options)) {}

std::string_view MockProvider::code() const noexcept { return options_.platform_code; }

domain::ProviderSnapshot MockProvider::fetch(const domain::OfferQuery& query) {
  domain::ProviderSnapshot snapshot;
  snapshot.provider_code = options_.platform_code;

  // MVP работает только с парой USDT/RUB: остальные пары честно отдают пустой снимок.
  if (query.asset != "USDT" || query.fiat != "RUB") return snapshot;
  if (!query.platform_code.empty() && query.platform_code != options_.platform_code) return snapshot;

  snapshot.asset = query.asset;
  snapshot.fiat = query.fiat;

  static constexpr std::array<std::string_view, 3> kPaymentMethods{"sber", "tinkoff", "sbp"};

  snapshot.offers.reserve(options_.offer_count);

  for (std::size_t index = 0; index < options_.offer_count; ++index) {
    // Собственное состояние на каждую ставку: seed + номер, дальше — цепочка mix.
    std::uint64_t state = mix(options_.seed * 7919ULL + index);
    const auto next = [&state]() {
      state = mix(state);
      return state;
    };

    domain::P2POffer offer;
    offer.external_id = "mock-" + std::to_string(index + 1);
    offer.platform_code = options_.platform_code;
    offer.side = (index % 2 == 0) ? domain::OfferSide::buy : domain::OfferSide::sell;

    // Покупателю ставка ниже, продавцу выше — на этом и возникает спред.
    const std::int64_t shift =
        offer.side == domain::OfferSide::buy ? -kSideShiftMinor : kSideShiftMinor;
    const std::int64_t jitter =
        static_cast<std::int64_t>(next() % static_cast<std::uint64_t>(2 * kPriceJitterMinor + 1)) -
        kPriceJitterMinor;
    offer.price =
        domain::Rub::from_minor(static_cast<domain::Wide>(kBasePriceMinor + shift + jitter));

    const std::int64_t min_amount = pick(next(), kMinAmountBaseMinor, kMinAmountSpanMinor);
    const std::int64_t max_amount =
        min_amount + pick(next(), kMaxAmountExtraMinor, kMaxAmountSpanMinor);
    const std::int64_t available = pick(next(), kAvailableBaseMinor, kAvailableSpanMinor);

    offer.limits = domain::OfferLimits{
        domain::Rub::from_minor(static_cast<domain::Wide>(min_amount)),
        domain::Rub::from_minor(static_cast<domain::Wide>(max_amount)),
        domain::Usdt::from_minor(static_cast<domain::Wide>(available)),
    };

    offer.payment_method = std::string{kPaymentMethods[index % kPaymentMethods.size()]};
    offer.payment_method_kind = kind_from_mock_code(offer.payment_method);
    offer.counterparty_rating = static_cast<int>(60 + next() % 41);  // 60..100
    offer.completed_orders = static_cast<int>(next() % 2000);
    // 0..1499 (ADR-014 §2.6): молодые аккаунты должны встречаться и в демо-данных.
    offer.account_age_days = static_cast<int>(next() % 1500);

    snapshot.offers.push_back(std::move(offer));
  }

  return snapshot;
}

}  // namespace p2p::adapters::scanners
