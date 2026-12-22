#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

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

}  // namespace p2p::app
