#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "p2p/app/journal_validation.hpp"

namespace p2p::app {

// Валидаторы полей алертов переиспользуются AlertService и FSM /alerts set.
// Базовые правила кодов совпадают с журналом (journal_validation.hpp).
inline bool alert_valid_asset(std::string_view code) {
  return journal_validation::valid_asset(code);
}

inline bool alert_valid_payment_code(std::string_view code) {
  return journal_validation::valid_payment_code(code);
}

inline std::string alert_normalize_upper(std::string text) {
  return journal_validation::normalize_upper(std::move(text));
}

inline bool alert_valid_hhmm(std::string_view text) {
  if (text.size() != 5 || text[2] != ':') return false;
  for (const std::size_t index : {std::size_t{0}, std::size_t{1}, std::size_t{3}, std::size_t{4}}) {
    if (text[index] < '0' || text[index] > '9') return false;
  }
  const int hour = (text[0] - '0') * 10 + (text[1] - '0');
  const int minute = (text[3] - '0') * 10 + (text[4] - '0');
  return hour >= 0 && hour <= 23 && minute >= 0 && minute <= 59;
}

// "sber, tinkoff" -> {"sber","tinkoff"}; пустые элементы отбрасываются.
inline std::vector<std::string> alert_split_csv(std::string_view text) {
  std::vector<std::string> result;
  std::size_t index = 0;
  while (index <= text.size()) {
    std::size_t end = text.find(',', index);
    if (end == std::string_view::npos) end = text.size();
    std::string_view part = text.substr(index, end - index);
    while (!part.empty() && (part.front() == ' ' || part.front() == '\t')) part.remove_prefix(1);
    while (!part.empty() && (part.back() == ' ' || part.back() == '\t')) part.remove_suffix(1);
    if (!part.empty()) result.emplace_back(part);
    if (end == text.size()) break;
    index = end + 1;
  }
  return result;
}

// "HH:MM-HH:MM" -> {start,end}; nullopt при ошибке формата.
// start == end допустимо: FSM трактует это как «нет тихих часов».
inline std::optional<std::pair<std::string, std::string>> alert_parse_quiet_hours(
    std::string_view text) {
  const auto dash = text.find('-');
  if (dash == std::string_view::npos || dash == 0 || dash + 1 >= text.size()) {
    return std::nullopt;
  }
  const auto start = text.substr(0, dash);
  const auto end = text.substr(dash + 1);
  if (!alert_valid_hhmm(start) || !alert_valid_hhmm(end)) return std::nullopt;
  return std::make_pair(std::string{start}, std::string{end});
}

}  // namespace p2p::app
