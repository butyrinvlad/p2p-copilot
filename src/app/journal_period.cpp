#include "p2p/app/journal_period.hpp"

#include <chrono>

namespace p2p::app {
namespace {

std::chrono::system_clock::time_point day_start(std::chrono::sys_days day) {
  return std::chrono::system_clock::time_point{
      std::chrono::duration_cast<std::chrono::system_clock::duration>(day.time_since_epoch())};
}

}  // namespace

std::chrono::system_clock::time_point since(Period period,
                                            std::chrono::system_clock::time_point now) {
  if (period == Period::all) return std::chrono::system_clock::time_point{};

  const std::chrono::sys_days today = std::chrono::floor<std::chrono::days>(now);

  if (period == Period::today) return day_start(today);

  if (period == Period::week) {
    // iso_encoding(): понедельник = 1, воскресенье = 7.
    const std::chrono::weekday weekday{today};
    const std::chrono::days shift{static_cast<int>(weekday.iso_encoding()) - 1};
    return day_start(today - shift);
  }

  const std::chrono::year_month_day ymd{today};
  const std::chrono::sys_days month_start{
      std::chrono::year_month_day{ymd.year(), ymd.month(), std::chrono::day{1}}};
  return day_start(month_start);
}

std::optional<Period> parse_period(std::string_view text) {
  if (text == "today") return Period::today;
  if (text == "week") return Period::week;
  if (text == "month") return Period::month;
  if (text == "all") return Period::all;
  return std::nullopt;
}

std::string_view to_string(Period period) {
  switch (period) {
    case Period::today:
      return "today";
    case Period::week:
      return "week";
    case Period::month:
      return "month";
    case Period::all:
      return "all";
  }
  return "month";
}

}  // namespace p2p::app
