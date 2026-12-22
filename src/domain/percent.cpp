#include "p2p/domain/percent.hpp"

#include <cctype>
#include <string>

namespace p2p::domain {
namespace {

std::int64_t checked(std::int64_t value) {
  if (value > Percent::kMaxMicro || value < -Percent::kMaxMicro) {
    throw NumericError("percent is out of range");
  }
  return value;
}

}  // namespace

Percent Percent::from_bps(std::int64_t basis_points) {
  if (basis_points > kMaxMicro / 10'000 || basis_points < -kMaxMicro / 10'000) {
    throw NumericError("basis points are out of range");
  }
  return Percent{basis_points * 10'000};
}

Percent Percent::from_percent(std::string_view text) {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
    text.remove_prefix(1);
  }
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
    text.remove_suffix(1);
  }
  if (text.empty()) throw NumericError("empty percent");

  bool negative = false;
  if (text.front() == '+' || text.front() == '-') {
    negative = text.front() == '-';
    text.remove_prefix(1);
  }
  if (text.empty()) throw NumericError("invalid percent");

  std::int64_t whole = 0;
  int integer_digits = 0;
  std::size_t index = 0;
  for (; index < text.size() && std::isdigit(static_cast<unsigned char>(text[index])) != 0; ++index) {
    whole = whole * 10 + static_cast<std::int64_t>(text[index] - '0');
    if (++integer_digits > 6) throw NumericError("percent integer part is too long");
  }

  std::int64_t fraction = 0;
  int fraction_digits = 0;
  if (index < text.size()) {
    if (text[index] != '.') throw NumericError("invalid percent");
    ++index;
    for (; index < text.size() && std::isdigit(static_cast<unsigned char>(text[index])) != 0;
         ++index) {
      if (fraction_digits >= 6) throw NumericError("too many percent decimals");
      fraction = fraction * 10 + static_cast<std::int64_t>(text[index] - '0');
      ++fraction_digits;
    }
    if (index != text.size()) throw NumericError("invalid percent");
  }

  if (integer_digits == 0 && fraction_digits == 0) throw NumericError("invalid percent");

  while (fraction_digits < 6) {
    fraction *= 10;
    ++fraction_digits;
  }

  const std::int64_t micro = whole * 1'000'000 + fraction;
  return Percent{checked(negative ? -micro : micro)};
}

std::string Percent::to_string(int decimals) const {
  if (decimals < 0 || decimals > 6) throw NumericError("invalid number of percent decimals");

  std::int64_t factor = 1;
  for (int i = 0; i < 6 - decimals; ++i) factor *= 10;

  const Wide scaled = detail::div_round(static_cast<Wide>(micro_), factor, Rounding::half_even);
  const bool negative = scaled < 0;
  const Wide magnitude = negative ? -scaled : scaled;

  Wide unit = 1;
  for (int i = 0; i < decimals; ++i) unit *= 10;

  const Wide whole = magnitude / unit;
  const Wide fraction = magnitude % unit;

  std::string result = negative ? "-" : "";
  result += detail::format_integer(whole);

  if (decimals > 0) {
    std::string digits = detail::format_integer(fraction);
    result.push_back('.');
    result.append(static_cast<std::size_t>(decimals) - digits.size(), '0');
    result += digits;
  }

  return result;
}

std::int64_t Percent::add_micro(std::int64_t lhs, std::int64_t rhs) {
  std::int64_t result{};
  if (__builtin_add_overflow(lhs, rhs, &result)) throw NumericError("percent addition overflow");
  return checked(result);
}

std::int64_t Percent::sub_micro(std::int64_t lhs, std::int64_t rhs) {
  std::int64_t result{};
  if (__builtin_sub_overflow(lhs, rhs, &result)) throw NumericError("percent subtraction overflow");
  return checked(result);
}

}  // namespace p2p::domain
