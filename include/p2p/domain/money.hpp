#pragma once

#include <compare>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

#include "p2p/domain/currency.hpp"

namespace p2p::domain {

// ADR-012: 128-битная арифметика. Стек — GCC 12+/Clang 15+, MSVC не поддерживается.
#if defined(__SIZEOF_INT128__)
__extension__ typedef __int128 Wide;
#else
#error "p2p::domain requires a compiler with 128-bit integers (GCC/Clang)"
#endif

// Режим округления задаётся явно в каждой операции, меняющей масштаб.
// half_even — по умолчанию для нейтральных расчётов (не копит систематическую ошибку).
// up — для комиссий: округление в пользу площадки.
enum class Rounding { half_even, up, down, toward_zero };

// Общая ошибка числовых операций домена: переполнение, выход за диапазон, деление на ноль.
class NumericError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

namespace detail {

// Масштаб совпадает с numeric(20,8) в БД.
inline constexpr Wide kScale = 100'000'000;

// numeric(20,8) — 12 цифр до запятой и 8 после: 10^20 - 1 минорных единиц.
inline constexpr Wide kMaxMinor = Wide{1'000'000'000} * Wide{100'000'000'000LL} - 1;

[[nodiscard]] Wide add_wide(Wide a, Wide b);
[[nodiscard]] Wide sub_wide(Wide a, Wide b);
[[nodiscard]] Wide mul_wide(Wide a, Wide b);
[[nodiscard]] Wide div_round(Wide numerator, Wide denominator, Rounding mode);
void ensure_range(Wide value);

[[nodiscard]] std::string format_minor(Wide minor, int decimals);
[[nodiscard]] Wide parse_minor(std::string_view text);

// Целое Wide без разделителей: общий помощник для денег и процентов.
[[nodiscard]] std::string format_integer(Wide value);

}  // namespace detail

template <Currency C>
struct CurrencyTraits;

template <>
struct CurrencyTraits<Currency::rub> {
  static constexpr std::string_view iso = "RUB";
  static constexpr int display_decimals = 2;
};

template <>
struct CurrencyTraits<Currency::usdt> {
  static constexpr std::string_view iso = "USDT";
  static constexpr int display_decimals = 2;
};

template <>
struct CurrencyTraits<Currency::usdc> {
  static constexpr std::string_view iso = "USDC";
  static constexpr int display_decimals = 2;
};

// Деньги одной валюты. Смешение валют не компилируется: Money<RUB> и Money<USDT>
// — разные типы, общего оператора сложения у них нет.
template <Currency C>
class Money {
 public:
  static constexpr Currency currency = C;
  static constexpr int scale_digits = 8;

  constexpr Money() = default;

  [[nodiscard]] static Money from_minor(Wide minor) {
    detail::ensure_range(minor);
    return Money{minor};
  }

  [[nodiscard]] static Money from_units(std::int64_t units) {
    return from_minor(detail::mul_wide(static_cast<Wide>(units), detail::kScale));
  }

  // Разбор десятичной строки: "90.18", "-1.5", "0.00000001". До 8 знаков после запятой.
  [[nodiscard]] static Money parse(std::string_view text) { return from_minor(detail::parse_minor(text)); }

  [[nodiscard]] constexpr Wide minor() const { return minor_; }
  [[nodiscard]] constexpr bool is_zero() const { return minor_ == 0; }
  [[nodiscard]] constexpr bool is_negative() const { return minor_ < 0; }

  [[nodiscard]] std::string to_string(int decimals = CurrencyTraits<C>::display_decimals) const {
    return detail::format_minor(minor_, decimals);
  }

  [[nodiscard]] constexpr Money operator-() const { return Money{-minor_}; }

  Money& operator+=(const Money& other) {
    minor_ = checked(detail::add_wide(minor_, other.minor_));
    return *this;
  }

  Money& operator-=(const Money& other) {
    minor_ = checked(detail::sub_wide(minor_, other.minor_));
    return *this;
  }

  [[nodiscard]] friend Money operator+(Money lhs, const Money& rhs) {
    lhs += rhs;
    return lhs;
  }

  [[nodiscard]] friend Money operator-(Money lhs, const Money& rhs) {
    lhs -= rhs;
    return lhs;
  }

  [[nodiscard]] friend bool operator==(const Money&, const Money&) = default;
  [[nodiscard]] friend auto operator<=>(const Money&, const Money&) = default;

  [[nodiscard]] friend Money operator*(const Money& amount, std::int64_t factor) {
    return checked(detail::mul_wide(amount.minor_, static_cast<Wide>(factor)));
  }

  [[nodiscard]] friend Money operator*(std::int64_t factor, const Money& amount) {
    return amount * factor;
  }

  // Деление с явным режимом: округление не бывает неявным.
  [[nodiscard]] friend Money divide(const Money& amount, std::int64_t divisor, Rounding mode) {
    if (divisor == 0) throw NumericError{"division by zero"};
    return checked(detail::div_round(amount.minor_, static_cast<Wide>(divisor), mode));
  }

 private:
  constexpr explicit Money(Wide minor) : minor_(minor) {}

  [[nodiscard]] static Money checked(Wide minor) { return from_minor(minor); }

  Wide minor_{0};
};

using Rub = Money<Currency::rub>;
using Usdt = Money<Currency::usdt>;
using Usdc = Money<Currency::usdc>;

// Цена за единицу базовой валюты × количество. Разные валюты — разные типы,
// поэтому перепутать цену и объём нельзя.
template <Currency Quote, Currency Base>
[[nodiscard]] Money<Quote> price_for_quantity(const Money<Quote>& price_per_unit,
                                              const Money<Base>& quantity, Rounding mode) {
  const Wide product = detail::mul_wide(price_per_unit.minor(), quantity.minor());
  return Money<Quote>::from_minor(detail::div_round(product, detail::kScale, mode));
}

}  // namespace p2p::domain
