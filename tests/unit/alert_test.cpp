#include <gtest/gtest.h>

#include <chrono>
#include <utility>

#include "p2p/domain/alert.hpp"

namespace {

using namespace p2p::domain;

}  // namespace

TEST(Alert, DefaultsHaveEmptyFiltersAndEnabled) {
  const Alert alert;
  EXPECT_EQ(alert.id, 0);
  EXPECT_EQ(alert.user_id, 0);
  EXPECT_FALSE(alert.min_net_profit.has_value());
  EXPECT_FALSE(alert.max_risk.has_value());
  EXPECT_TRUE(alert.assets.empty());
  EXPECT_TRUE(alert.fiats.empty());
  EXPECT_TRUE(alert.payment_methods.empty());
  EXPECT_FALSE(alert.quiet_hours.has_value());
  EXPECT_TRUE(alert.enabled);
  EXPECT_EQ(alert.created_at, std::chrono::system_clock::time_point{});
}

TEST(Alert, StoresMinNetProfitWithCurrency) {
  Alert alert;
  alert.min_net_profit = DynamicMoney::parse("10.5", "rub");
  ASSERT_TRUE(alert.min_net_profit.has_value());
  EXPECT_EQ(alert.min_net_profit->currency(), "RUB");
  EXPECT_EQ(alert.min_net_profit->minor(), 1'050'000'000LL);
  EXPECT_EQ(alert.min_net_profit->to_string(2), "10.50");
}

TEST(Alert, StoresRiskThresholdAndQuietHours) {
  Alert alert;
  alert.max_risk = 55;
  alert.quiet_hours = std::pair<std::string, std::string>{"22:00", "08:00"};
  ASSERT_TRUE(alert.max_risk.has_value());
  EXPECT_EQ(*alert.max_risk, 55);
  ASSERT_TRUE(alert.quiet_hours.has_value());
  EXPECT_EQ(alert.quiet_hours->first, "22:00");
  EXPECT_EQ(alert.quiet_hours->second, "08:00");
}

TEST(Alert, StoresFiltersAndEnabledFlag) {
  Alert alert;
  alert.assets = {"USDT", "BTC"};
  alert.fiats = {"RUB"};
  alert.payment_methods = {"sber", "sbp"};
  alert.enabled = false;
  EXPECT_EQ(alert.assets.size(), 2u);
  EXPECT_EQ(alert.assets[1], "BTC");
  EXPECT_EQ(alert.fiats, std::vector<std::string>{"RUB"});
  EXPECT_EQ(alert.payment_methods, (std::vector<std::string>{"sber", "sbp"}));
  EXPECT_FALSE(alert.enabled);
}

TEST(Alert, EnabledAlertCarriesTelegramUserId) {
  EnabledAlert enabled;
  enabled.alert.id = 7;
  enabled.alert.user_id = 3;
  enabled.tg_user_id = 900000123;
  EXPECT_EQ(enabled.alert.id, 7);
  EXPECT_EQ(enabled.alert.user_id, 3);
  EXPECT_EQ(enabled.tg_user_id, 900000123);
}

TEST(Alert, CopiesAreIndependent) {
  Alert original;
  original.assets = {"USDT"};
  Alert copy = original;
  copy.assets.push_back("BTC");
  EXPECT_EQ(original.assets.size(), 1u);
  EXPECT_EQ(copy.assets.size(), 2u);
}
