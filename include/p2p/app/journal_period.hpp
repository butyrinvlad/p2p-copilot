#pragma once

#include <chrono>
#include <optional>
#include <string_view>

namespace p2p::app {

// Период выборки журнала — UI-понятие, поэтому живёт в app, а не в domain.
enum class Period { today, week, month, all };

// since = начало периода (UTC) относительно now.
// today  — 00:00:00 UTC текущих суток
// week   — понедельник 00:00:00 UTC текущей недели
// month  — 1-е число 00:00:00 UTC текущего месяца
// all    — system_clock::time_point{} (epoch)
[[nodiscard]] std::chrono::system_clock::time_point since(
    Period period, std::chrono::system_clock::time_point now);

// "today" / "week" / "month" / "all" -> Period; иначе nullopt.
[[nodiscard]] std::optional<Period> parse_period(std::string_view text);

[[nodiscard]] std::string_view to_string(Period period);

}  // namespace p2p::app
