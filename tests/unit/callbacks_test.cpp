#include <gtest/gtest.h>

#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "p2p/app/callbacks.hpp"

namespace {

using p2p::app::is_valid_payment_code;
using p2p::app::kMaxCallbackBytes;
using p2p::app::make_payment_filter_callback;
using p2p::app::make_spread_callback;
using p2p::app::parse_scan_callback;
using p2p::app::parse_spread_callback;
using p2p::app::ScanCallback;

TEST(SpreadCallback, ParsesValidPair) {
  const auto parsed = parse_spread_callback("spread:12:34");
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(parsed->buy_id, 12);
  EXPECT_EQ(parsed->sell_id, 34);
}

TEST(SpreadCallback, RejectsBrokenPayload) {
  for (const std::string& data : {"spread:", "spread:abc", "spread:1:", "spread::2",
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

}  // namespace
