#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "p2p/app/journal_period.hpp"

namespace p2p::app {

// Telegram ограничивает callback_data 64 байтами. Проверяем длину при сборке,
// а не надеемся, что Telegram не заметит.
inline constexpr std::size_t kMaxCallbackBytes = 64;

// Формат: "spread:<buy_offer_id>:<sell_offer_id>". Оба id — положительные числа.
inline constexpr std::string_view kSpreadPrefix = "spread:";

// Формат: "scan:pm:<code>" — один фильтр за раз; "scan:all" — сброс.
// Код способа оплаты — часть контракта callback_data: его переименование ломает
// старые кнопки (ADR-013), поэтому код ограничен схемой [a-z0-9_]{1,16}.
inline constexpr std::string_view kScanPrefix = "scan:";
inline constexpr std::string_view kScanFilterPrefix = "scan:pm:";
inline constexpr std::string_view kScanAll = "scan:all";
inline constexpr std::size_t kMaxPaymentCodeLength = 16;

struct SpreadCallback {
  std::int64_t buy_id{0};
  std::int64_t sell_id{0};
};

struct ScanCallback {
  enum class Kind { all, payment };
  Kind kind{Kind::all};
  std::string code;  // пусто для Kind::all
};

// Разбор строгий: мусор, пустые части, лишние разделители и переполнение дают nullopt.
[[nodiscard]] std::optional<SpreadCallback> parse_spread_callback(std::string_view data);

// Сборка с проверкой лимита 64 байта; неположительный id — std::invalid_argument,
// превышение лимита — std::length_error.
[[nodiscard]] std::string make_spread_callback(std::int64_t buy_id, std::int64_t sell_id);

// Код способа оплаты: только [a-z0-9_], 1..16 символов.
[[nodiscard]] bool is_valid_payment_code(std::string_view code);

// Разбор scan:all и scan:pm:<code>; всё остальное, включая пустой и слишком длинный
// код, — nullopt. Существование кода проверяется позже по данным, не здесь.
[[nodiscard]] std::optional<ScanCallback> parse_scan_callback(std::string_view data);

// Сборка data для фильтра. Невалидный или выходящий за 64 байта код -> nullopt:
// кнопка не создаётся, вызывающий логирует ошибку.
[[nodiscard]] std::optional<std::string> make_payment_filter_callback(std::string_view code);

// ---------- журнал сделок (этап 4b) ----------

// journal:list:<period>:<page>, page 0-based, без ведущих нулей (кроме "0").
struct JournalListCallback {
  Period period{Period::month};
  std::size_t page{0};
};

[[nodiscard]] std::optional<JournalListCallback> parse_journal_list_callback(
    std::string_view data);
[[nodiscard]] std::string make_journal_list_callback(Period period, std::size_t page);

// journal:stats:<period>
[[nodiscard]] std::optional<Period> parse_journal_stats_callback(std::string_view data);
[[nodiscard]] std::string make_journal_stats_callback(Period period);

// journal:export — экспортируется весь журнал, поэтому без периода.
// На успехе возвращает Period::all (маркер формата).
[[nodiscard]] std::optional<Period> parse_journal_export_callback(std::string_view data);
[[nodiscard]] std::string make_journal_export_callback();

// journal:add:<buy_offer_id>:<sell_offer_id>
struct JournalAddCallback {
  std::int64_t buy_id{0};
  std::int64_t sell_id{0};
};

[[nodiscard]] std::optional<JournalAddCallback> parse_journal_add_callback(std::string_view data);
[[nodiscard]] std::string make_journal_add_callback(std::int64_t buy_id, std::int64_t sell_id);

// journal:confirm:yes|no|cancel
enum class JournalConfirmAction { yes, no, cancel };
[[nodiscard]] std::optional<JournalConfirmAction> parse_journal_confirm_callback(
    std::string_view data);
[[nodiscard]] std::string make_journal_confirm_callback(JournalConfirmAction action);

// journal:skip / journal:keep — шаги payment_method и notes.
enum class JournalStepAction { skip, keep };
[[nodiscard]] std::optional<JournalStepAction> parse_journal_step_callback(std::string_view data);
[[nodiscard]] std::string make_journal_step_callback(JournalStepAction action);

// ---------- алерты (этап 5b) ----------

// alert:confirm:yes|no|cancel
enum class AlertConfirmAction { yes, no, cancel };
[[nodiscard]] std::optional<AlertConfirmAction> parse_alert_confirm_callback(std::string_view data);
[[nodiscard]] std::string make_alert_confirm_callback(AlertConfirmAction action);

// alert:skip — пропустить опциональное поле FSM /alerts set.
enum class AlertStepAction { skip };
[[nodiscard]] std::optional<AlertStepAction> parse_alert_step_callback(std::string_view data);
[[nodiscard]] std::string make_alert_step_callback(AlertStepAction action);

}  // namespace p2p::app
