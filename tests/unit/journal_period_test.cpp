#include <gtest/gtest.h>

#include <chrono>

#include "p2p/app/journal_period.hpp"

namespace {

using p2p::app::Period;
using p2p::app::parse_period;
using p2p::app::since;
using p2p::app::to_string;

std::chrono::system_clock::time_point utc(int year_value, unsigned month_value,
                                          unsigned day_value, int hour = 0, int minute = 0,
                                          int second = 0) {
  return std::chrono::time_point_cast<std::chrono::system_clock::duration>(
      std::chrono::sys_days{std::chrono::year{year_value} / std::chrono::month{month_value} /
                            std::chrono::day{day_value}} +
      std::chrono::hours{hour} + std::chrono::minutes{minute} + std::chrono::seconds{second});
}

}  // namespace

TEST(JournalPeriod, TodayStartsAtMidnightUtc) {
  const auto now = utc(2026, 12, 25, 12, 34, 56);
  EXPECT_EQ(since(Period::today, now), utc(2026, 12, 25));

  // Ровно в полночь since совпадает с now.
  const auto midnight = utc(2026, 12, 25);
  EXPECT_EQ(since(Period::today, midnight), midnight);
}

TEST(JournalPeriod, WeekStartsOnMondayUtc) {
  // 2026-12-25 — пятница, понедельник этой недели — 2026-12-21.
  EXPECT_EQ(since(Period::week, utc(2026, 12, 25, 18, 0, 0)), utc(2026, 12, 21));

  // Воскресенье относится к той же неделе.
  EXPECT_EQ(since(Period::week, utc(2026, 12, 27, 23, 59, 59)), utc(2026, 12, 21));

  // Понедельник в 00:00 — начало недели.
  EXPECT_EQ(since(Period::week, utc(2026, 12, 21)), utc(2026, 12, 21));

  // Переход через границу года: 2026-01-01 (четверг) -> понедельник 2025-12-29.
  EXPECT_EQ(since(Period::week, utc(2026, 1, 1, 10, 0, 0)), utc(2025, 12, 29));
}

TEST(JournalPeriod, MonthStartsOnFirstDayUtc) {
  EXPECT_EQ(since(Period::month, utc(2026, 12, 25, 12, 0, 0)), utc(2026, 12, 1));
  EXPECT_EQ(since(Period::month, utc(2026, 1, 15, 8, 0, 0)), utc(2026, 1, 1));
  EXPECT_EQ(since(Period::month, utc(2026, 12, 1, 0, 0, 1)), utc(2026, 12, 1));
}

TEST(JournalPeriod, AllIsEpoch) {
  EXPECT_EQ(since(Period::all, utc(2026, 12, 25, 12, 0, 0)),
            std::chrono::system_clock::time_point{});
}

TEST(JournalPeriod, ParseAndToStringRoundTrip) {
  for (const Period period : {Period::today, Period::week, Period::month, Period::all}) {
    const auto parsed = parse_period(to_string(period));
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(*parsed, period);
  }
}

TEST(JournalPeriod, ParseRejectsUnknown) {
  EXPECT_FALSE(parse_period("").has_value());
  EXPECT_FALSE(parse_period("Today").has_value());
  EXPECT_FALSE(parse_period("week ").has_value());
  EXPECT_FALSE(parse_period("year").has_value());
  EXPECT_FALSE(parse_period("month:0").has_value());
}
