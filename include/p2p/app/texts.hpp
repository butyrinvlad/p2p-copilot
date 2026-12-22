#pragma once

#include <string>
#include <string_view>

namespace p2p::app {

// ADR-008: единственная точка пользовательских строк. На MVP словарь один — ru.
enum class TextKey {
  start_disclaimer,
  btn_accept,
  btn_decline,
  consent_accepted,
  consent_declined,
  consent_save_failed,
  access_denied,
  service_unavailable,
  help,
  unknown_command,
  menu_stub,
  scan_header,
  scan_disclaimer,
  scan_disabled,
  scan_unavailable,
  scan_empty,
  spread_unavailable,
  spread_invalid,
  spread_not_found,
  spread_stale,
  spread_disabled,
  spread_no_volume,
  scan_invalid,
  scan_filter_unknown,
  scan_filter_no_data,
  btn_details,
  btn_all_payments,
};

[[nodiscard]] std::string_view tr(TextKey key) noexcept;

// Задел на второй язык: пока возвращает то же, что tr(key).
[[nodiscard]] std::string_view tr(TextKey key, std::string_view locale) noexcept;

// Отображаемое имя способа оплаты по коду для кнопок фильтров.
// Неизвестный код возвращается как есть: он уже прошёл проверку [a-z0-9_]{1,16}.
[[nodiscard]] std::string_view payment_method_label(std::string_view code) noexcept;

}  // namespace p2p::app
