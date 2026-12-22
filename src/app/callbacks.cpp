#include "p2p/app/callbacks.hpp"

#include <limits>
#include <stdexcept>
#include <string>

namespace p2p::app {
namespace {

constexpr std::int64_t kMaxIdLength = 19;  // int64: до 19 цифр

// Строго положительное число без знака, ведущих плюсов и мусора.
std::optional<std::int64_t> parse_id(std::string_view text) {
  if (text.empty() || text.size() > static_cast<std::size_t>(kMaxIdLength)) return std::nullopt;
  if (text.front() == '0') return std::nullopt;

  std::int64_t value = 0;
  for (const char symbol : text) {
    if (symbol < '0' || symbol > '9') return std::nullopt;
    const int digit = symbol - '0';
    if (value > (std::numeric_limits<std::int64_t>::max() - digit) / 10) return std::nullopt;
    value = value * 10 + digit;
  }
  return value == 0 ? std::nullopt : std::optional<std::int64_t>{value};
}

}  // namespace

std::optional<SpreadCallback> parse_spread_callback(std::string_view data) {
  if (data.rfind(kSpreadPrefix, 0) != 0) return std::nullopt;

  const auto rest = data.substr(kSpreadPrefix.size());
  const auto separator = rest.find(':');
  if (separator == std::string_view::npos) return std::nullopt;

  const auto buy = parse_id(rest.substr(0, separator));
  const auto sell = parse_id(rest.substr(separator + 1));
  if (!buy || !sell) return std::nullopt;

  return SpreadCallback{*buy, *sell};
}

std::string make_spread_callback(std::int64_t buy_id, std::int64_t sell_id) {
  if (buy_id <= 0 || sell_id <= 0) {
    throw std::invalid_argument("offer id must be positive");
  }

  const std::string data = std::string{kSpreadPrefix} + std::to_string(buy_id) + ":" +
                           std::to_string(sell_id);
  if (data.size() > kMaxCallbackBytes) {
    throw std::length_error("callback_data exceeds Telegram limit");
  }
  return data;
}

bool is_valid_payment_code(std::string_view code) {
  if (code.empty() || code.size() > kMaxPaymentCodeLength) return false;
  for (const char symbol : code) {
    const bool allowed = (symbol >= 'a' && symbol <= 'z') || (symbol >= '0' && symbol <= '9') ||
                         symbol == '_';
    if (!allowed) return false;
  }
  return true;
}

std::optional<ScanCallback> parse_scan_callback(std::string_view data) {
  if (data == kScanAll) return ScanCallback{ScanCallback::Kind::all, {}};
  if (data.rfind(kScanFilterPrefix, 0) != 0) return std::nullopt;

  const auto code = data.substr(kScanFilterPrefix.size());
  if (!is_valid_payment_code(code)) return std::nullopt;

  return ScanCallback{ScanCallback::Kind::payment, std::string{code}};
}

std::optional<std::string> make_payment_filter_callback(std::string_view code) {
  if (!is_valid_payment_code(code)) return std::nullopt;

  std::string data = std::string{kScanFilterPrefix} + std::string{code};
  if (data.size() > kMaxCallbackBytes) return std::nullopt;
  return data;
}

}  // namespace p2p::app
