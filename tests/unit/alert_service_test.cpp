#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "p2p/app/alert_service.hpp"
#include "support/fakes.hpp"

namespace {

using namespace p2p::domain;
using namespace p2p::app;
using namespace p2p::test;

constexpr std::string_view kDisclaimerSha = "sha256:disclaimer-v1";

struct AlertServiceFixture : ::testing::Test {
  FakeAlertRepository alerts;
  FakeUserRepository users;
  FakeConsentRepository consents;
  FakeHasher hasher;

  ExternalUserId alice{1001};
  ExternalUserId bob{1002};
  ExternalUserId no_consent{1003};
  ExternalUserId stranger{9999};

  AlertServiceFixture() {
    users.add_user(alice, 1, UserRole::user);
    users.add_user(bob, 2, UserRole::user);
    users.add_user(no_consent, 3, UserRole::user);
    grant(alice);
    grant(bob);
  }

  void grant(ExternalUserId actor) {
    consents.grant(actor, std::nullopt, ConsentDocument::risk_disclaimer,
                   ConsentVersion{"v1", std::string{kDisclaimerSha}});
  }

  AlertService make_service() {
    return AlertService{alerts, users, consents, hasher, std::string{kDisclaimerSha}};
  }

  static AlertInput valid_input() {
    AlertInput input;
    input.min_net_profit = DynamicMoney::parse("10.5", "RUB");
    input.max_risk = 55;
    input.assets = {"USDT"};
    input.fiats = {"RUB"};
    input.payment_methods = {"sber"};
    input.quiet_hours = std::pair<std::string, std::string>{"22:00", "08:00"};
    input.enabled = true;
    return input;
  }
};

}  // namespace

TEST_F(AlertServiceFixture, CheckConsentOkForKnownConsentedUser) {
  auto service = make_service();
  EXPECT_EQ(service.check_consent(alice), AlertServiceStatus::ok);
  EXPECT_EQ(service.check_consent(bob), AlertServiceStatus::ok);
}

TEST_F(AlertServiceFixture, CheckConsentRequiresKnownUserAndGrant) {
  auto service = make_service();
  EXPECT_EQ(service.check_consent(no_consent), AlertServiceStatus::consent_required);
  EXPECT_EQ(service.check_consent(stranger), AlertServiceStatus::consent_required);

  grant(no_consent);
  EXPECT_EQ(service.check_consent(no_consent), AlertServiceStatus::ok);
}

TEST_F(AlertServiceFixture, AddRequiresKnownUserAndConsent) {
  auto service = make_service();

  EXPECT_EQ(service.add(no_consent, valid_input()).status, AlertServiceStatus::consent_required);
  EXPECT_EQ(service.add(stranger, valid_input()).status, AlertServiceStatus::consent_required);
  EXPECT_TRUE(alerts.alerts_.empty());
}

TEST_F(AlertServiceFixture, AddValidStoresAlert) {
  auto service = make_service();
  const auto result = service.add(alice, valid_input());

  ASSERT_EQ(result.status, AlertServiceStatus::ok);
  ASSERT_TRUE(result.id.has_value());
  EXPECT_GT(*result.id, 0);
  ASSERT_EQ(alerts.alerts_.size(), 1u);

  const auto& alert = alerts.alerts_.back();
  EXPECT_EQ(alert.id, *result.id);
  EXPECT_EQ(alert.user_id, 1);
  ASSERT_TRUE(alert.min_net_profit.has_value());
  EXPECT_EQ(alert.min_net_profit->currency(), "RUB");
  EXPECT_EQ(alert.min_net_profit->to_string(2), "10.50");
  ASSERT_TRUE(alert.max_risk.has_value());
  EXPECT_EQ(*alert.max_risk, 55);
  EXPECT_EQ(alert.assets, std::vector<std::string>{"USDT"});
  EXPECT_EQ(alert.fiats, std::vector<std::string>{"RUB"});
  EXPECT_EQ(alert.payment_methods, std::vector<std::string>{"sber"});
  ASSERT_TRUE(alert.quiet_hours.has_value());
  EXPECT_EQ(alert.quiet_hours->first, "22:00");
  EXPECT_EQ(alert.quiet_hours->second, "08:00");
  EXPECT_TRUE(alert.enabled);
}

TEST_F(AlertServiceFixture, AddAllowsZeroMinProfitButNotNegative) {
  auto service = make_service();

  auto zero = valid_input();
  zero.min_net_profit = DynamicMoney::from_minor(0, "RUB");
  EXPECT_EQ(service.add(alice, zero).status, AlertServiceStatus::ok);

  auto negative = valid_input();
  negative.min_net_profit = DynamicMoney::parse("-1", "RUB");
  EXPECT_EQ(service.add(alice, negative).status, AlertServiceStatus::invalid);
}

TEST_F(AlertServiceFixture, AddRejectsInvalidMinProfitCurrency) {
  auto service = make_service();

  auto empty = valid_input();
  empty.min_net_profit = DynamicMoney{};
  EXPECT_EQ(service.add(alice, empty).status, AlertServiceStatus::invalid);

  auto bad = valid_input();
  bad.min_net_profit = DynamicMoney::from_minor(100, "R!");
  EXPECT_EQ(service.add(alice, bad).status, AlertServiceStatus::invalid);
}

TEST_F(AlertServiceFixture, AddValidatesMaxRiskBounds) {
  auto service = make_service();

  auto low = valid_input();
  low.max_risk = -1;
  EXPECT_EQ(service.add(alice, low).status, AlertServiceStatus::invalid);

  auto high = valid_input();
  high.max_risk = 101;
  EXPECT_EQ(service.add(alice, high).status, AlertServiceStatus::invalid);

  auto zero = valid_input();
  zero.max_risk = 0;
  EXPECT_EQ(service.add(alice, zero).status, AlertServiceStatus::ok);

  auto hundred = valid_input();
  hundred.max_risk = 100;
  EXPECT_EQ(service.add(alice, hundred).status, AlertServiceStatus::ok);
}

TEST_F(AlertServiceFixture, AddNormalizesAssetAndFiatFilters) {
  auto service = make_service();
  auto input = valid_input();
  input.assets = {"usdt", "btc"};
  input.fiats = {"rub"};
  input.payment_methods = {"sber", "sbp"};

  ASSERT_EQ(service.add(alice, input).status, AlertServiceStatus::ok);
  const auto& alert = alerts.alerts_.back();
  EXPECT_EQ(alert.assets, (std::vector<std::string>{"USDT", "BTC"}));
  EXPECT_EQ(alert.fiats, std::vector<std::string>{"RUB"});
  EXPECT_EQ(alert.payment_methods, (std::vector<std::string>{"sber", "sbp"}));
}

TEST_F(AlertServiceFixture, AddRejectsInvalidFilterElements) {
  auto service = make_service();

  auto empty_asset = valid_input();
  empty_asset.assets = {""};
  EXPECT_EQ(service.add(alice, empty_asset).status, AlertServiceStatus::invalid);

  auto short_asset = valid_input();
  short_asset.assets = {"U"};
  EXPECT_EQ(service.add(alice, short_asset).status, AlertServiceStatus::invalid);

  auto bad_fiat = valid_input();
  bad_fiat.fiats = {"rub!"};
  EXPECT_EQ(service.add(alice, bad_fiat).status, AlertServiceStatus::invalid);

  auto bad_method = valid_input();
  bad_method.payment_methods = {"BAD!"};
  EXPECT_EQ(service.add(alice, bad_method).status, AlertServiceStatus::invalid);

  auto empty_method = valid_input();
  empty_method.payment_methods = {""};
  EXPECT_EQ(service.add(alice, empty_method).status, AlertServiceStatus::invalid);

  auto long_method = valid_input();
  long_method.payment_methods = {std::string(17, 'a')};
  EXPECT_EQ(service.add(alice, long_method).status, AlertServiceStatus::invalid);

  EXPECT_TRUE(alerts.alerts_.empty());
}

TEST_F(AlertServiceFixture, AddValidatesQuietHours) {
  auto service = make_service();

  const std::vector<std::pair<std::string, std::string>> bad = {
      {"22:00", "22:00"}, {"25:00", "08:00"}, {"22:60", "08:00"},
      {"2:00", "08:00"},  {"22:00:00", "08:00"}, {"22-00", "08:00"},
      {"", "08:00"}};
  for (const auto& quiet : bad) {
    auto input = valid_input();
    input.quiet_hours = quiet;
    EXPECT_EQ(service.add(alice, input).status, AlertServiceStatus::invalid)
        << quiet.first << "-" << quiet.second;
  }

  auto valid = valid_input();
  valid.quiet_hours = std::pair<std::string, std::string>{"00:00", "23:59"};
  EXPECT_EQ(service.add(alice, valid).status, AlertServiceStatus::ok);

  auto around_midnight = valid_input();
  around_midnight.quiet_hours = std::pair<std::string, std::string>{"23:00", "07:00"};
  EXPECT_EQ(service.add(alice, around_midnight).status, AlertServiceStatus::ok);
}

TEST_F(AlertServiceFixture, AddStoresDisabledFlag) {
  auto service = make_service();
  auto input = valid_input();
  input.enabled = false;

  ASSERT_EQ(service.add(alice, input).status, AlertServiceStatus::ok);
  EXPECT_FALSE(alerts.alerts_.back().enabled);
}

TEST_F(AlertServiceFixture, ListReturnsUserAlertsAndForbidsUnknown) {
  auto service = make_service();
  ASSERT_EQ(service.add(alice, valid_input()).status, AlertServiceStatus::ok);
  ASSERT_EQ(service.add(alice, valid_input()).status, AlertServiceStatus::ok);
  ASSERT_EQ(service.add(bob, valid_input()).status, AlertServiceStatus::ok);

  const auto alice_list = service.list(alice);
  ASSERT_EQ(alice_list.status, AlertServiceStatus::ok);
  EXPECT_EQ(alice_list.items.size(), 2u);

  const auto bob_list = service.list(bob);
  ASSERT_EQ(bob_list.status, AlertServiceStatus::ok);
  EXPECT_EQ(bob_list.items.size(), 1u);

  // Чтение без consent разрешено, если пользователь есть (как /journal list).
  const auto no_consent_list = service.list(no_consent);
  ASSERT_EQ(no_consent_list.status, AlertServiceStatus::ok);
  EXPECT_TRUE(no_consent_list.items.empty());

  const auto stranger_list = service.list(stranger);
  EXPECT_EQ(stranger_list.status, AlertServiceStatus::forbidden);
  EXPECT_TRUE(stranger_list.items.empty());
}

TEST_F(AlertServiceFixture, OffAllDisablesAllRules) {
  auto service = make_service();
  ASSERT_EQ(service.add(alice, valid_input()).status, AlertServiceStatus::ok);
  ASSERT_EQ(service.add(alice, valid_input()).status, AlertServiceStatus::ok);

  const auto result = service.off(alice, std::nullopt);
  EXPECT_EQ(result.status, AlertServiceStatus::ok);
  EXPECT_EQ(result.affected, 2u);
  for (const auto& alert : alerts.alerts_) EXPECT_FALSE(alert.enabled);

  const auto second = service.off(alice, std::nullopt);
  EXPECT_EQ(second.status, AlertServiceStatus::ok);
  EXPECT_EQ(second.affected, 0u);
}

TEST_F(AlertServiceFixture, OffAllWithoutRulesIsOkZero) {
  auto service = make_service();
  const auto result = service.off(alice, std::nullopt);
  EXPECT_EQ(result.status, AlertServiceStatus::ok);
  EXPECT_EQ(result.affected, 0u);
}

TEST_F(AlertServiceFixture, OffByIdDisablesOnlyOwnRule) {
  auto service = make_service();
  const auto first = service.add(alice, valid_input());
  const auto second = service.add(alice, valid_input());
  const auto other = service.add(bob, valid_input());
  ASSERT_EQ(first.status, AlertServiceStatus::ok);
  ASSERT_EQ(second.status, AlertServiceStatus::ok);
  ASSERT_EQ(other.status, AlertServiceStatus::ok);

  const auto result = service.off(alice, first.id);
  EXPECT_EQ(result.status, AlertServiceStatus::ok);
  EXPECT_EQ(result.affected, 1u);

  const auto list = service.list(alice);
  ASSERT_EQ(list.items.size(), 2u);
  for (const auto& alert : list.items) {
    EXPECT_EQ(alert.enabled, alert.id == *second.id);
  }

  const auto foreign = service.off(alice, other.id);
  EXPECT_EQ(foreign.status, AlertServiceStatus::not_found);
  EXPECT_EQ(foreign.affected, 0u);

  const auto again = service.off(alice, first.id);
  EXPECT_EQ(again.status, AlertServiceStatus::not_found);
  EXPECT_EQ(again.affected, 0u);
}

TEST_F(AlertServiceFixture, OffAndRemoveRequireConsentAndKnownUser) {
  auto service = make_service();
  ASSERT_EQ(service.add(alice, valid_input()).status, AlertServiceStatus::ok);
  const auto id = alerts.alerts_.front().id;

  EXPECT_EQ(service.off(no_consent, std::nullopt).status, AlertServiceStatus::consent_required);
  EXPECT_EQ(service.off(no_consent, id).status, AlertServiceStatus::consent_required);
  EXPECT_EQ(service.remove(no_consent, id).status, AlertServiceStatus::consent_required);
  EXPECT_EQ(service.off(stranger, std::nullopt).status, AlertServiceStatus::forbidden);
  EXPECT_EQ(service.remove(stranger, id).status, AlertServiceStatus::forbidden);
}

TEST_F(AlertServiceFixture, RemoveOwnAndNotFound) {
  auto service = make_service();
  const auto alice_alert = service.add(alice, valid_input());
  const auto bob_alert = service.add(bob, valid_input());
  ASSERT_EQ(alice_alert.status, AlertServiceStatus::ok);
  ASSERT_EQ(bob_alert.status, AlertServiceStatus::ok);

  const auto foreign = service.remove(alice, *bob_alert.id);
  EXPECT_EQ(foreign.status, AlertServiceStatus::not_found);
  EXPECT_EQ(foreign.affected, 0u);

  const auto removed = service.remove(alice, *alice_alert.id);
  EXPECT_EQ(removed.status, AlertServiceStatus::ok);
  EXPECT_EQ(removed.affected, 1u);
  EXPECT_TRUE(service.list(alice).items.empty());

  const auto missing = service.remove(alice, *alice_alert.id);
  EXPECT_EQ(missing.status, AlertServiceStatus::not_found);

  EXPECT_EQ(service.list(bob).items.size(), 1u);
}
