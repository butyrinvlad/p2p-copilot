#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "p2p/domain/money.hpp"

namespace p2p::domain {

// Процент в micro-percent: 1% = 1'000'000.
// Basis points поддерживаются как вход (1 bp = 0.01% = 10'000 micro),
// но хранить значение в bp нельзя: net_profit_pct вида 3.333333% в bp не представим.
class Percent {
 public:
  static constexpr std::int64_t kMicroPerUnit = 100'000'000;  // 100%
  static constexpr std::int64_t kMaxMicro = 1'000'000'000'000;

  constexpr Percent() = default;

  [[nodiscard]] static constexpr Percent from_micro(std::int64_t micro) { return Percent{micro}; }

  [[nodiscard]] static Percent from_bps(std::int64_t basis_points);

  // "0.15" -> 150'000 (0.15%), до 6 знаков после запятой.
  [[nodiscard]] static Percent from_percent(std::string_view text);

  [[nodiscard]] constexpr std::int64_t micro() const { return micro_; }
  [[nodiscard]] constexpr bool is_zero() const { return micro_ == 0; }
  [[nodiscard]] constexpr bool is_negative() const { return micro_ < 0; }

  [[nodiscard]] std::string to_string(int decimals = 4) const;

  [[nodiscard]] constexpr Percent operator-() const { return Percent{-micro_}; }

  [[nodiscard]] friend Percent operator+(Percent lhs, Percent rhs) {
    return Percent{add_micro(lhs.micro_, rhs.micro_)};
  }

  [[nodiscard]] friend Percent operator-(Percent lhs, Percent rhs) {
    return Percent{sub_micro(lhs.micro_, rhs.micro_)};
  }

  [[nodiscard]] friend bool operator==(const Percent&, const Percent&) = default;

 private:
  constexpr explicit Percent(std::int64_t micro) : micro_(micro) {}

  [[nodiscard]] static std::int64_t add_micro(std::int64_t lhs, std::int64_t rhs);
  [[nodiscard]] static std::int64_t sub_micro(std::int64_t lhs, std::int64_t rhs);

  std::int64_t micro_{0};
};

// Применение процента к сумме. Режим округления обязателен:
// комиссии — up, нейтральные расчёты — half_even.
template <Currency C>
[[nodiscard]] Money<C> apply_percent(const Money<C>& base, Percent rate, Rounding mode) {
  const Wide numerator = detail::mul_wide(base.minor(), static_cast<Wide>(rate.micro()));
  return Money<C>::from_minor(detail::div_round(numerator, Percent::kMicroPerUnit, mode));
}

}  // namespace p2p::domain
