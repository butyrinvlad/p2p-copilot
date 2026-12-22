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

  // /risk
  risk_header,
  risk_not_found,
  risk_stale,
  risk_unavailable,
  risk_score_line,
  risk_factors_header,
  risk_factor_rating,
  risk_factor_orders,
  risk_factor_age,
  risk_factor_kind,
  risk_blacklist_hit,
  risk_checklist,
  risk_disclaimer,

  // /spread
  spread_risk_line,
  spread_risk_more,

  // /blacklist
  bl_added,
  bl_add_consent_required,
  bl_add_invalid_code,
  bl_add_duplicate,
  bl_list_empty,
  bl_list_header,
  bl_list_item,
  bl_removed,
  bl_remove_forbidden,
  bl_remove_not_found,
  bl_remove_consent_required,
  bl_usage,

  // /admin blacklist
  admin_bl_forbidden,
  admin_bl_pending_empty,
  admin_bl_pending_header,
  admin_bl_pending_item,
  admin_bl_approved,
  admin_bl_rejected,
  admin_bl_not_found,
  admin_bl_usage,
};

[[nodiscard]] std::string_view tr(TextKey key) noexcept;

// Задел на второй язык: пока возвращает то же, что tr(key).
[[nodiscard]] std::string_view tr(TextKey key, std::string_view locale) noexcept;

// Отображаемое имя способа оплаты по коду для кнопок фильтров.
// Неизвестный код возвращается как есть: он уже прошёл проверку [a-z0-9_]{1,16}.
[[nodiscard]] std::string_view payment_method_label(std::string_view code) noexcept;

}  // namespace p2p::app
