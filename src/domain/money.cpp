#include "p2p/domain/money.hpp"

#include <cctype>
#include <string>

namespace p2p::domain::detail {
namespace {

Wide pow10_wide(int power) {
  Wide result = 1;
  for (int i = 0; i < power; ++i) result *= 10;
  return result;
}

}  // namespace

std::string format_integer(Wide value) {
  if (value == 0) return "0";

  const bool negative = value < 0;
  Wide rest = negative ? -value : value;

  std::string digits;
  while (rest > 0) {
    digits.push_back(static_cast<char>('0' + static_cast<int>(rest % 10)));
    rest /= 10;
  }
  if (negative) digits.push_back('-');

  return std::string(digits.rbegin(), digits.rend());
}

Wide add_wide(Wide a, Wide b) {
  Wide result{};
  if (__builtin_add_overflow(a, b, &result)) throw NumericError("addition overflow");
  return result;
}

Wide sub_wide(Wide a, Wide b) {
  Wide result{};
  if (__builtin_sub_overflow(a, b, &result)) throw NumericError("subtraction overflow");
  return result;
}

Wide mul_wide(Wide a, Wide b) {
  if (a == 0 || b == 0) return 0;

  Wide result{};
  if (__builtin_mul_overflow(a, b, &result)) throw NumericError("multiplication overflow");
  return result;
}

Wide div_round(Wide numerator, Wide denominator, Rounding mode) {
  if (denominator == 0) throw NumericError("division by zero");
  if (denominator < 0) {
    numerator = -numerator;
    denominator = -denominator;
  }

  switch (mode) {
    case Rounding::toward_zero:
      return numerator / denominator;

    case Rounding::up:
      // ceil: для отрицательных усечение к нулю уже даёт нужный результат.
      if (numerator >= 0) return (numerator + denominator - 1) / denominator;
      return numerator / denominator;

    case Rounding::down:
      if (numerator >= 0) return numerator / denominator;
      return -((-numerator + denominator - 1) / denominator);

    case Rounding::half_even: {
      const bool negative = numerator < 0;
      Wide magnitude = negative ? -numerator : numerator;

      Wide quotient = magnitude / denominator;
      const Wide remainder = magnitude % denominator;
      const Wide twice = remainder * 2;

      if (twice > denominator || (twice == denominator && (quotient % 2 != 0))) ++quotient;
      return negative ? -quotient : quotient;
    }
  }

  throw NumericError("unknown rounding mode");
}

void ensure_range(Wide value) {
  if (value > kMaxMinor || value < -kMaxMinor) throw NumericError("amount is out of range");
}

std::string format_minor(Wide minor, int decimals) {
  if (decimals < 0 || decimals > 8) throw NumericError("invalid number of decimals");

  const Wide factor = pow10_wide(8 - decimals);
  const Wide rounded = div_round(minor, factor, Rounding::half_even);

  const bool negative = rounded < 0;
  const Wide magnitude = negative ? -rounded : rounded;

  const Wide unit = pow10_wide(decimals);
  const Wide whole = magnitude / unit;
  const Wide fraction = magnitude % unit;

  std::string result = negative ? "-" : "";
  result += format_integer(whole);

  if (decimals > 0) {
    std::string digits = format_integer(fraction);
    result.push_back('.');
    result.append(static_cast<std::size_t>(decimals) - digits.size(), '0');
    result += digits;
  }

  return result;
}

Wide parse_minor(std::string_view text) {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
    text.remove_prefix(1);
  }
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
    text.remove_suffix(1);
  }
  if (text.empty()) throw NumericError("empty number");

  bool negative = false;
  if (text.front() == '+' || text.front() == '-') {
    negative = text.front() == '-';
    text.remove_prefix(1);
  }
  if (text.empty()) throw NumericError("invalid number");

  Wide whole = 0;
  int integer_digits = 0;
  std::size_t index = 0;
  for (; index < text.size() && std::isdigit(static_cast<unsigned char>(text[index])) != 0; ++index) {
    whole = whole * 10 + static_cast<int>(text[index] - '0');
    if (++integer_digits > 12) throw NumericError("too many integer digits");
  }

  Wide fraction = 0;
  int fraction_digits = 0;
  if (index < text.size()) {
    if (text[index] != '.') throw NumericError("invalid number");
    ++index;
    for (; index < text.size() && std::isdigit(static_cast<unsigned char>(text[index])) != 0;
         ++index) {
      if (fraction_digits >= 8) throw NumericError("too many decimal digits");
      fraction = fraction * 10 + static_cast<int>(text[index] - '0');
      ++fraction_digits;
    }
    if (index != text.size()) throw NumericError("invalid number");
  }

  if (integer_digits == 0 && fraction_digits == 0) throw NumericError("invalid number");

  while (fraction_digits < 8) {
    fraction *= 10;
    ++fraction_digits;
  }

  Wide value = add_wide(mul_wide(whole, kScale), fraction);
  if (negative) value = -value;

  ensure_range(value);
  return value;
}

}  // namespace p2p::domain::detail
