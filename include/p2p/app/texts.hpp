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

  // /journal (этап 4b)
  journal_usage,
  journal_add_started,
  journal_add_ask_platform,
  journal_add_ask_asset,
  journal_add_ask_fiat,
  journal_add_ask_buy_price,
  journal_add_ask_sell_price,
  journal_add_ask_volume,
  journal_add_ask_fees,
  journal_add_ask_payment_method,
  journal_add_ask_notes,
  journal_add_confirm_prompt,
  journal_add_invalid_platform,
  journal_add_invalid_asset,
  journal_add_invalid_fiat,
  journal_add_invalid_price,
  journal_add_invalid_volume,
  journal_add_invalid_fees,
  journal_add_invalid_payment_method,
  journal_add_invalid_notes,
  journal_add_confirm_line,  // 13 {}: площадка, актив, фиат, покупка, фиат, продажа, фиат,
                             // объём, актив, издержки, фиат, способ оплаты, заметка
  journal_add_saved,
  journal_add_failed,
  journal_add_consent_required,
  journal_add_spread_stale,
  journal_add_spread_not_a_pair,
  journal_list_header,
  journal_list_empty,
  journal_list_item,
  journal_list_page_info,
  journal_stats_header,
  journal_stats_empty,
  journal_stats_line,
  journal_stats_top_worst,
  journal_stats_top_best,
  journal_stats_by_platform,
  journal_stats_by_method,
  journal_export_empty,
  journal_export_caption,
  journal_export_warning,
  journal_btn_period_today,
  journal_btn_period_week,
  journal_btn_period_month,
  journal_btn_period_all,
  journal_btn_prev,
  journal_btn_next,
  journal_btn_export,
  journal_btn_stats,
  journal_btn_add,
  journal_btn_skip,
  journal_btn_keep,
  journal_confirm_yes,
  journal_confirm_no,
  journal_confirm_cancel,
  journal_cancel_done,
  journal_unavailable,
  journal_add_ask_confirm,
  journal_add_expired,
  journal_add_payment_prefilled,
  journal_stats_top_item,
  journal_stats_platform_item,
  journal_stats_method_item,
};

[[nodiscard]] std::string_view tr(TextKey key) noexcept;

// Задел на второй язык: пока возвращает то же, что tr(key).
[[nodiscard]] std::string_view tr(TextKey key, std::string_view locale) noexcept;

// Отображаемое имя способа оплаты по коду для кнопок фильтров.
// Неизвестный код возвращается как есть: он уже прошёл проверку [a-z0-9_]{1,16}.
[[nodiscard]] std::string_view payment_method_label(std::string_view code) noexcept;

}  // namespace p2p::app
