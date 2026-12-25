#include <gtest/gtest.h>

#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "p2p/app/callbacks.hpp"

namespace {

using p2p::app::AlertConfirmAction;
using p2p::app::AlertStepAction;
using p2p::app::is_valid_payment_code;
using p2p::app::JournalConfirmAction;
using p2p::app::JournalStepAction;
using p2p::app::kMaxCallbackBytes;
using p2p::app::make_alert_confirm_callback;
using p2p::app::make_alert_step_callback;
using p2p::app::make_journal_add_callback;
using p2p::app::make_journal_confirm_callback;
using p2p::app::make_journal_export_callback;
using p2p::app::make_journal_list_callback;
using p2p::app::make_journal_stats_callback;
using p2p::app::make_journal_step_callback;
using p2p::app::make_payment_filter_callback;
using p2p::app::make_spread_callback;
using p2p::app::parse_alert_confirm_callback;
using p2p::app::parse_alert_step_callback;
using p2p::app::parse_journal_add_callback;
using p2p::app::parse_journal_confirm_callback;
using p2p::app::parse_journal_export_callback;
using p2p::app::parse_journal_list_callback;
using p2p::app::parse_journal_stats_callback;
using p2p::app::parse_journal_step_callback;
using p2p::app::parse_scan_callback;
using p2p::app::parse_spread_callback;
using p2p::app::Period;
using p2p::app::ScanCallback;

TEST(SpreadCallback, ParsesValidPair) {
  const auto parsed = parse_spread_callback("spread:12:34");
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(parsed->buy_id, 12);
  EXPECT_EQ(parsed->sell_id, 34);
}

TEST(SpreadCallback, RejectsBrokenPayload) {
  for (const std::string data : {"spread:", "spread:abc", "spread:1:", "spread::2",
                                  "spread:1:2:3", "spread:1:2 ", "spread: 1:2", "spread:-1:2",
                                  "spread:0:2", "spread:1:0", "scan:1:2", ""}) {
    EXPECT_FALSE(parse_spread_callback(data).has_value()) << data;
  }
}

TEST(SpreadCallback, RejectsOverflow) {
  EXPECT_FALSE(parse_spread_callback("spread:9223372036854775808:1").has_value());
  EXPECT_FALSE(parse_spread_callback("spread:1:99999999999999999999").has_value());
}

TEST(SpreadCallback, MakesDataWithinTelegramLimit) {
  EXPECT_EQ(make_spread_callback(12, 34), "spread:12:34");

  const auto max = std::numeric_limits<std::int64_t>::max();
  const auto data = make_spread_callback(max, max);

  EXPECT_EQ(data.size(), 46u);
  EXPECT_LE(data.size(), kMaxCallbackBytes);

  const auto parsed = parse_spread_callback(data);
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(parsed->buy_id, max);
  EXPECT_EQ(parsed->sell_id, max);
}

TEST(SpreadCallback, RefusesNonPositiveIds) {
  EXPECT_THROW(make_spread_callback(0, 1), std::invalid_argument);
  EXPECT_THROW(make_spread_callback(1, 0), std::invalid_argument);
  EXPECT_THROW(make_spread_callback(-1, 2), std::invalid_argument);
}

TEST(PaymentFilterCallback, ValidatesCode) {
  EXPECT_TRUE(is_valid_payment_code("sber"));
  EXPECT_TRUE(is_valid_payment_code("sbp"));
  EXPECT_TRUE(is_valid_payment_code("sber_online"));
  EXPECT_TRUE(is_valid_payment_code(std::string(16, 'a')));

  EXPECT_FALSE(is_valid_payment_code(""));
  EXPECT_FALSE(is_valid_payment_code("Sber"));
  EXPECT_FALSE(is_valid_payment_code("sber-bank"));
  EXPECT_FALSE(is_valid_payment_code(std::string(17, 'a')));
}

TEST(PaymentFilterCallback, BuildsDataOrRejectsInvalidCode) {
  const auto sber = make_payment_filter_callback("sber");
  ASSERT_TRUE(sber.has_value());
  EXPECT_EQ(*sber, "scan:pm:sber");

  EXPECT_FALSE(make_payment_filter_callback("bad code").has_value());
  EXPECT_FALSE(make_payment_filter_callback(std::string(17, 'a')).has_value());
  EXPECT_FALSE(make_payment_filter_callback("").has_value());

  const auto longest = make_payment_filter_callback(std::string(16, 'a'));
  ASSERT_TRUE(longest.has_value());
  EXPECT_EQ(*longest, "scan:pm:" + std::string(16, 'a'));
  EXPECT_LE(longest->size(), kMaxCallbackBytes);
}

TEST(ScanCallback, ParsesAllAndPaymentFilter) {
  const auto all = parse_scan_callback("scan:all");
  ASSERT_TRUE(all.has_value());
  EXPECT_TRUE(all->kind == ScanCallback::Kind::all);
  EXPECT_TRUE(all->code.empty());

  const auto payment = parse_scan_callback("scan:pm:sber");
  ASSERT_TRUE(payment.has_value());
  EXPECT_TRUE(payment->kind == ScanCallback::Kind::payment);
  EXPECT_EQ(payment->code, "sber");
}

TEST(ScanCallback, AcceptsUnknownButWellFormedCode) {
  // Формат корректен; существование кода проверяется на данных, не парсером.
  const auto parsed = parse_scan_callback("scan:pm:nope");
  ASSERT_TRUE(parsed.has_value());
  EXPECT_TRUE(parsed->kind == ScanCallback::Kind::payment);
  EXPECT_EQ(parsed->code, "nope");
}

TEST(ScanCallback, RejectsBrokenPayload) {
  const std::string too_long = "scan:pm:" + std::string(17, 'a');
  const std::vector<std::string> payloads = {
      "scan:pm:", too_long, "scan:xx:foo", "scan:all:foo", "scan:", "scan:all ",
      "scan:pm:Sber", "scan:pm:sber-bank", "scan:PM:sber", "scan:pm:sber:extra", ""};

  for (const std::string& data : payloads) {
    EXPECT_FALSE(parse_scan_callback(data).has_value()) << data;
  }
}

TEST(JournalListCallback, ParsesValidAndRoundTrips) {
  const auto first = parse_journal_list_callback("journal:list:month:0");
  ASSERT_TRUE(first.has_value());
  EXPECT_EQ(first->period, Period::month);
  EXPECT_EQ(first->page, 0u);

  EXPECT_EQ(make_journal_list_callback(Period::week, 12), "journal:list:week:12");
  const auto round_trip = parse_journal_list_callback(make_journal_list_callback(Period::all, 7));
  ASSERT_TRUE(round_trip.has_value());
  EXPECT_EQ(round_trip->period, Period::all);
  EXPECT_EQ(round_trip->page, 7u);

  const auto max = parse_journal_list_callback(
      "journal:list:today:" + std::to_string(std::numeric_limits<std::size_t>::max()));
  ASSERT_TRUE(max.has_value());
  EXPECT_EQ(max->page, std::numeric_limits<std::size_t>::max());
}

TEST(JournalListCallback, RejectsBrokenPayload) {
  const std::vector<std::string> payloads = {
      "", "journal:list:", "journal:list:month", "journal:list:month:",
      "journal:list:bad:0", "journal:list:month:-1", "journal:list:month:+1",
      "journal:list:month:abc", "journal:list:month: 1", "journal:list:month:01",
      "journal:list:month:0:1", "journal:list:MONTH:0", "journal:list:month:0 ",
      "journal:list:month:999999999999999999999999999999"};
  for (const std::string& data : payloads) {
    EXPECT_FALSE(parse_journal_list_callback(data).has_value()) << data;
  }
}

TEST(JournalStatsCallback, ParsesAndRejectsBroken) {
  const auto week = parse_journal_stats_callback("journal:stats:week");
  ASSERT_TRUE(week.has_value());
  EXPECT_EQ(*week, Period::week);
  EXPECT_EQ(make_journal_stats_callback(Period::all), "journal:stats:all");

  for (const std::string data : {"", "journal:stats:", "journal:stats:bad",
                                 "journal:stats:week:0", "journal:stats:Week"}) {
    EXPECT_FALSE(parse_journal_stats_callback(data).has_value()) << data;
  }
}

TEST(JournalExportCallback, HasNoPeriod) {
  const auto parsed = parse_journal_export_callback("journal:export");
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(*parsed, Period::all);
  EXPECT_EQ(make_journal_export_callback(), "journal:export");

  for (const std::string data : {"", "journal:export:", "journal:export:month",
                                 "journal:export "}) {
    EXPECT_FALSE(parse_journal_export_callback(data).has_value()) << data;
  }
}

TEST(JournalAddCallback, ParsesAndMakesWithinLimit) {
  const auto parsed = parse_journal_add_callback("journal:add:12:34");
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(parsed->buy_id, 12);
  EXPECT_EQ(parsed->sell_id, 34);

  const auto max = std::numeric_limits<std::int64_t>::max();
  const auto data = make_journal_add_callback(max, max);
  EXPECT_EQ(data.size(), 51u);
  EXPECT_LE(data.size(), kMaxCallbackBytes);
  const auto round_trip = parse_journal_add_callback(data);
  ASSERT_TRUE(round_trip.has_value());
  EXPECT_EQ(round_trip->buy_id, max);
  EXPECT_EQ(round_trip->sell_id, max);
}

TEST(JournalAddCallback, RejectsBrokenPayloadAndNonPositiveIds) {
  for (const std::string data : {"", "journal:add:", "journal:add:1", "journal:add:1:",
                                 "journal:add::2", "journal:add:0:2", "journal:add:1:0",
                                 "journal:add:-1:2", "journal:add:1:2:3", "journal:add:abc:1",
                                 "journal:add:9223372036854775808:1"}) {
    EXPECT_FALSE(parse_journal_add_callback(data).has_value()) << data;
  }
  EXPECT_THROW((void)make_journal_add_callback(0, 1), std::invalid_argument);
  EXPECT_THROW((void)make_journal_add_callback(1, -1), std::invalid_argument);
}

TEST(JournalConfirmCallback, ParsesAndMakes) {
  EXPECT_EQ(make_journal_confirm_callback(JournalConfirmAction::yes), "journal:confirm:yes");
  EXPECT_EQ(make_journal_confirm_callback(JournalConfirmAction::no), "journal:confirm:no");
  EXPECT_EQ(make_journal_confirm_callback(JournalConfirmAction::cancel), "journal:confirm:cancel");

  const auto yes = parse_journal_confirm_callback("journal:confirm:yes");
  ASSERT_TRUE(yes.has_value());
  EXPECT_EQ(*yes, JournalConfirmAction::yes);
  const auto no = parse_journal_confirm_callback("journal:confirm:no");
  ASSERT_TRUE(no.has_value());
  EXPECT_EQ(*no, JournalConfirmAction::no);
  const auto cancel = parse_journal_confirm_callback("journal:confirm:cancel");
  ASSERT_TRUE(cancel.has_value());
  EXPECT_EQ(*cancel, JournalConfirmAction::cancel);

  for (const std::string data : {"", "journal:confirm:", "journal:confirm:maybe",
                                 "journal:confirm:YES", "journal:confirm:yes:no"}) {
    EXPECT_FALSE(parse_journal_confirm_callback(data).has_value()) << data;
  }
}

TEST(JournalStepCallback, ParsesAndMakesSkipKeep) {
  EXPECT_EQ(make_journal_step_callback(JournalStepAction::skip), "journal:skip");
  EXPECT_EQ(make_journal_step_callback(JournalStepAction::keep), "journal:keep");

  const auto skip = parse_journal_step_callback("journal:skip");
  ASSERT_TRUE(skip.has_value());
  EXPECT_EQ(*skip, JournalStepAction::skip);
  const auto keep = parse_journal_step_callback("journal:keep");
  ASSERT_TRUE(keep.has_value());
  EXPECT_EQ(*keep, JournalStepAction::keep);

  for (const std::string data : {"", "journal:skip:x", "journal:keep ", "journal:SKIP",
                                 "journal:skip:keep"}) {
    EXPECT_FALSE(parse_journal_step_callback(data).has_value()) << data;
  }
}

TEST(AlertConfirmCallback, ParsesAndMakesYesNoCancel) {
  EXPECT_EQ(make_alert_confirm_callback(AlertConfirmAction::yes), "alert:confirm:yes");
  EXPECT_EQ(make_alert_confirm_callback(AlertConfirmAction::no), "alert:confirm:no");
  EXPECT_EQ(make_alert_confirm_callback(AlertConfirmAction::cancel), "alert:confirm:cancel");

  const auto yes = parse_alert_confirm_callback("alert:confirm:yes");
  ASSERT_TRUE(yes.has_value());
  EXPECT_EQ(*yes, AlertConfirmAction::yes);
  const auto no = parse_alert_confirm_callback("alert:confirm:no");
  ASSERT_TRUE(no.has_value());
  EXPECT_EQ(*no, AlertConfirmAction::no);
  const auto cancel = parse_alert_confirm_callback("alert:confirm:cancel");
  ASSERT_TRUE(cancel.has_value());
  EXPECT_EQ(*cancel, AlertConfirmAction::cancel);
}

TEST(AlertConfirmCallback, RejectsBrokenPayload) {
  for (const std::string data : {"", "alert:confirm:", "alert:confirm:maybe",
                                 "alert:confirm:YES", "alert:confirm:yes:no",
                                 "journal:confirm:yes", "alert:confirm"}) {
    EXPECT_FALSE(parse_alert_confirm_callback(data).has_value()) << data;
  }
}

TEST(AlertStepCallback, ParsesAndMakesSkipOnly) {
  EXPECT_EQ(make_alert_step_callback(AlertStepAction::skip), "alert:skip");
  const auto skip = parse_alert_step_callback("alert:skip");
  ASSERT_TRUE(skip.has_value());
  EXPECT_EQ(*skip, AlertStepAction::skip);

  for (const std::string data : {"", "alert:skip:x", "alert:skip ", "alert:SKIP",
                                 "alert:keep", "journal:skip"}) {
    EXPECT_FALSE(parse_alert_step_callback(data).has_value()) << data;
  }
}

}  // namespace
