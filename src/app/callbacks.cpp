#include "p2p/app/callbacks.hpp"

#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>

namespace p2p::app {
namespace {

constexpr std::int64_t kMaxIdLength = 19;  // int64: до 19 цифр

constexpr std::string_view kJournalListPrefix = "journal:list:";
constexpr std::string_view kJournalStatsPrefix = "journal:stats:";
constexpr std::string_view kJournalAddPrefix = "journal:add:";
constexpr std::string_view kJournalConfirmPrefix = "journal:confirm:";
constexpr std::string_view kJournalExportData = "journal:export";
constexpr std::string_view kJournalSkipData = "journal:skip";
constexpr std::string_view kJournalKeepData = "journal:keep";

constexpr std::string_view kAlertConfirmPrefix = "alert:confirm:";
constexpr std::string_view kAlertSkipData = "alert:skip";

std::string checked_callback(std::string data) {
  if (data.size() > kMaxCallbackBytes) {
    throw std::length_error("callback_data exceeds Telegram limit");
  }
  return data;
}

// Неотрицательное целое без знака, мусора и ведущих нулей (кроме "0").
std::optional<std::size_t> parse_page(std::string_view text) {
  if (text.empty()) return std::nullopt;
  if (text.size() > 1 && text.front() == '0') return std::nullopt;

  std::size_t value = 0;
  for (const char symbol : text) {
    if (symbol < '0' || symbol > '9') return std::nullopt;
    const auto digit = static_cast<std::size_t>(symbol - '0');
    if (value > (std::numeric_limits<std::size_t>::max() - digit) / 10) return std::nullopt;
    value = value * 10 + digit;
  }
  return value;
}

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

std::optional<JournalListCallback> parse_journal_list_callback(std::string_view data) {
  if (data.rfind(kJournalListPrefix, 0) != 0) return std::nullopt;

  const auto rest = data.substr(kJournalListPrefix.size());
  const auto separator = rest.find(':');
  if (separator == std::string_view::npos) return std::nullopt;

  const auto period = parse_period(rest.substr(0, separator));
  const auto page = parse_page(rest.substr(separator + 1));
  if (!period || !page) return std::nullopt;

  return JournalListCallback{*period, *page};
}

std::string make_journal_list_callback(Period period, std::size_t page) {
  return checked_callback(std::string{kJournalListPrefix} + std::string{to_string(period)} + ":" +
                          std::to_string(page));
}

std::optional<Period> parse_journal_stats_callback(std::string_view data) {
  if (data.rfind(kJournalStatsPrefix, 0) != 0) return std::nullopt;
  return parse_period(data.substr(kJournalStatsPrefix.size()));
}

std::string make_journal_stats_callback(Period period) {
  return checked_callback(std::string{kJournalStatsPrefix} + std::string{to_string(period)});
}

std::optional<Period> parse_journal_export_callback(std::string_view data) {
  if (data != kJournalExportData) return std::nullopt;
  return Period::all;
}

std::string make_journal_export_callback() { return std::string{kJournalExportData}; }

std::optional<JournalAddCallback> parse_journal_add_callback(std::string_view data) {
  if (data.rfind(kJournalAddPrefix, 0) != 0) return std::nullopt;

  const auto rest = data.substr(kJournalAddPrefix.size());
  const auto separator = rest.find(':');
  if (separator == std::string_view::npos) return std::nullopt;

  const auto buy = parse_id(rest.substr(0, separator));
  const auto sell = parse_id(rest.substr(separator + 1));
  if (!buy || !sell) return std::nullopt;

  return JournalAddCallback{*buy, *sell};
}

std::string make_journal_add_callback(std::int64_t buy_id, std::int64_t sell_id) {
  if (buy_id <= 0 || sell_id <= 0) {
    throw std::invalid_argument("offer id must be positive");
  }
  return checked_callback(std::string{kJournalAddPrefix} + std::to_string(buy_id) + ":" +
                          std::to_string(sell_id));
}

std::optional<JournalConfirmAction> parse_journal_confirm_callback(std::string_view data) {
  if (data.rfind(kJournalConfirmPrefix, 0) != 0) return std::nullopt;

  const auto rest = data.substr(kJournalConfirmPrefix.size());
  if (rest == "yes") return JournalConfirmAction::yes;
  if (rest == "no") return JournalConfirmAction::no;
  if (rest == "cancel") return JournalConfirmAction::cancel;
  return std::nullopt;
}

std::string make_journal_confirm_callback(JournalConfirmAction action) {
  switch (action) {
    case JournalConfirmAction::yes:
      return std::string{kJournalConfirmPrefix} + "yes";
    case JournalConfirmAction::no:
      return std::string{kJournalConfirmPrefix} + "no";
    case JournalConfirmAction::cancel:
      return std::string{kJournalConfirmPrefix} + "cancel";
  }
  return std::string{kJournalConfirmPrefix} + "cancel";
}

std::optional<JournalStepAction> parse_journal_step_callback(std::string_view data) {
  if (data == kJournalSkipData) return JournalStepAction::skip;
  if (data == kJournalKeepData) return JournalStepAction::keep;
  return std::nullopt;
}

std::string make_journal_step_callback(JournalStepAction action) {
  return std::string{action == JournalStepAction::skip ? kJournalSkipData : kJournalKeepData};
}

std::optional<AlertConfirmAction> parse_alert_confirm_callback(std::string_view data) {
  if (data.rfind(kAlertConfirmPrefix, 0) != 0) return std::nullopt;

  const auto rest = data.substr(kAlertConfirmPrefix.size());
  if (rest == "yes") return AlertConfirmAction::yes;
  if (rest == "no") return AlertConfirmAction::no;
  if (rest == "cancel") return AlertConfirmAction::cancel;
  return std::nullopt;
}

std::string make_alert_confirm_callback(AlertConfirmAction action) {
  switch (action) {
    case AlertConfirmAction::yes:
      return std::string{kAlertConfirmPrefix} + "yes";
    case AlertConfirmAction::no:
      return std::string{kAlertConfirmPrefix} + "no";
    case AlertConfirmAction::cancel:
      return std::string{kAlertConfirmPrefix} + "cancel";
  }
  return std::string{kAlertConfirmPrefix} + "cancel";
}

std::optional<AlertStepAction> parse_alert_step_callback(std::string_view data) {
  if (data == kAlertSkipData) return AlertStepAction::skip;
  return std::nullopt;
}

std::string make_alert_step_callback(AlertStepAction action) {
  switch (action) {
    case AlertStepAction::skip:
      return std::string{kAlertSkipData};
  }
  return std::string{kAlertSkipData};
}

}  // namespace p2p::app
