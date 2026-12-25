#include "p2p/domain/dynamic_money.hpp"

#include <cctype>
#include <string>
#include <string_view>
#include <utility>

namespace p2p::domain {
namespace {

std::string normalize_currency(std::string_view currency) {
  if (currency.empty()) throw NumericError("DynamicMoney: empty currency");
  if (currency.size() > 16) throw NumericError("DynamicMoney: currency is too long");

  std::string result(currency);
  for (char& ch : result) {
    ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  }
  return result;
}

void require_same_currency(const DynamicMoney& lhs, const DynamicMoney& rhs) {
  if (lhs.currency() != rhs.currency()) {
    throw NumericError("DynamicMoney: currency mismatch: " + lhs.currency() + " vs " +
                       rhs.currency());
  }
}

}  // namespace

DynamicMoney DynamicMoney::from_minor(Wide minor, std::string currency) {
  detail::ensure_range(minor);

  DynamicMoney money;
  money.minor_ = minor;
  money.currency_ = normalize_currency(currency);
  return money;
}

DynamicMoney DynamicMoney::from_units(std::string_view units, std::string currency) {
  return from_minor(detail::parse_minor(units), std::move(currency));
}

DynamicMoney DynamicMoney::parse(std::string_view amount, std::string_view currency) {
  return from_minor(detail::parse_minor(amount), std::string{currency});
}

std::string DynamicMoney::to_string(int decimals) const {
  return detail::format_minor(minor_, decimals);
}

DynamicMoney DynamicMoney::operator+(const DynamicMoney& rhs) const {
  require_same_currency(*this, rhs);
  return from_minor(detail::add_wide(minor_, rhs.minor_), currency_);
}

DynamicMoney DynamicMoney::operator-(const DynamicMoney& rhs) const {
  require_same_currency(*this, rhs);
  return from_minor(detail::sub_wide(minor_, rhs.minor_), currency_);
}

DynamicMoney DynamicMoney::operator-() const {
  return from_minor(-minor_, currency_);
}

bool DynamicMoney::operator==(const DynamicMoney& rhs) const noexcept {
  return currency_ == rhs.currency_ && minor_ == rhs.minor_;
}

DynamicMoney& DynamicMoney::operator+=(const DynamicMoney& rhs) {
  *this = *this + rhs;
  return *this;
}

DynamicMoney& DynamicMoney::operator-=(const DynamicMoney& rhs) {
  *this = *this - rhs;
  return *this;
}

DynamicMoney price_for_quantity(const DynamicMoney& price, const DynamicMoney& quantity,
                                Rounding mode) {
  const Wide product = detail::mul_wide(price.minor(), quantity.minor());
  return DynamicMoney::from_minor(detail::div_round(product, detail::kScale, mode),
                                  price.currency());
}

}  // namespace p2p::domain
