#pragma once

#include <cctype>
#include <string>
#include <string_view>

namespace p2p::app::journal_validation {

// Маршрут из /spread: buy→sell, стрелка — UTF-8 \xE2\x86\x92.
inline constexpr std::string_view kRouteArrow = "\xE2\x86\x92";

inline bool is_lower_code_char(char symbol) {
  return (symbol >= 'a' && symbol <= 'z') || (symbol >= '0' && symbol <= '9') || symbol == '_';
}

inline bool valid_platform_code(std::string_view code) {
  if (code.empty() || code.size() > 32) return false;
  for (const char symbol : code) {
    if (!is_lower_code_char(symbol)) return false;
  }
  return true;
}

// Простой код площадки ИЛИ маршрут "buy→sell" (две площадки, до 65 байт).
inline bool valid_platform(std::string_view code) {
  const auto arrow = code.find(kRouteArrow);
  if (arrow == std::string_view::npos) return valid_platform_code(code);
  if (code.find(kRouteArrow, arrow + kRouteArrow.size()) != std::string_view::npos) return false;
  return valid_platform_code(code.substr(0, arrow)) &&
         valid_platform_code(code.substr(arrow + kRouteArrow.size()));
}

inline std::string normalize_upper(std::string text) {
  for (char& symbol : text) {
    symbol = static_cast<char>(std::toupper(static_cast<unsigned char>(symbol)));
  }
  return text;
}

inline bool valid_asset(std::string_view code) {
  if (code.size() < 2 || code.size() > 16) return false;
  for (const char symbol : code) {
    const bool allowed = (symbol >= 'A' && symbol <= 'Z') || (symbol >= '0' && symbol <= '9');
    if (!allowed) return false;
  }
  return true;
}

inline bool valid_payment_code(std::string_view code) {
  if (code.empty() || code.size() > 16) return false;
  for (const char symbol : code) {
    if (!is_lower_code_char(symbol)) return false;
  }
  return true;
}

}  // namespace p2p::app::journal_validation
