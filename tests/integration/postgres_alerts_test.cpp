#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "p2p/adapters/storage/migrator.hpp"
#include "p2p/adapters/storage/postgres_alerts.hpp"
#include "support/db_cleanup.hpp"

#ifndef P2P_MIGRATIONS_DIR
#define P2P_MIGRATIONS_DIR "migrations"
#endif

namespace {

using p2p::adapters::storage::PostgresAlertRepository;
using p2p::domain::Alert;
using p2p::domain::DynamicMoney;
using p2p::domain::EnabledAlert;

// Выделенный диапазон tg_user_id, чтобы не пересекаться с другими интеграционными тестами.
constexpr std::int64_t kAliceTg = 900000301;
constexpr std::int64_t kBobTg = 900000302;
constexpr std::int64_t kBlockedTg = 900000303;

class PostgresAlertsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    dsn_ = p2p::test::test_database_url();
    if (dsn_.empty()) GTEST_SKIP() << "P2P_TEST_DATABASE_URL is not set";

    p2p::adapters::storage::Migrator migrator{dsn_, P2P_MIGRATIONS_DIR};
    migrator.run(false);

    p2p::test::exec_sql(dsn_, cleanup_sql());
    p2p::test::exec_sql(dsn_,
                        "INSERT INTO users (tg_user_id, status) VALUES "
                        "(900000301, 'active'), (900000302, 'active'), (900000303, 'blocked') "
                        "ON CONFLICT (tg_user_id) DO UPDATE SET status = EXCLUDED.status;");

    alice_id_ = lookup_user_id(kAliceTg);
    bob_id_ = lookup_user_id(kBobTg);
    blocked_id_ = lookup_user_id(kBlockedTg);
    ASSERT_GT(alice_id_, 0);
    ASSERT_GT(bob_id_, 0);
    ASSERT_GT(blocked_id_, 0);

    repo_ = std::make_unique<PostgresAlertRepository>(dsn_, 2);
  }

  void TearDown() override {
    repo_.reset();
    if (dsn_.empty()) return;
    try {
      p2p::test::exec_sql(dsn_, cleanup_sql());
    } catch (...) {
      // Уборка не должна маскировать результат теста.
    }
  }

  [[nodiscard]] std::int64_t lookup_user_id(std::int64_t tg_user_id) const {
    return p2p::test::query_count(
        dsn_, "SELECT id FROM users WHERE tg_user_id = " + std::to_string(tg_user_id));
  }

  static std::string cleanup_sql() {
    return "DELETE FROM alerts WHERE user_id IN "
           "(SELECT id FROM users WHERE tg_user_id IN (900000301, 900000302, 900000303));"
           "DELETE FROM users WHERE tg_user_id IN (900000301, 900000302, 900000303);";
  }

  static Alert make_alert(std::int64_t user_id) {
    Alert alert;
    alert.user_id = user_id;
    alert.min_net_profit = DynamicMoney::parse("10.5", "RUB");
    alert.max_risk = 55;
    alert.assets = {"USDT", "BTC"};
    alert.fiats = {"RUB"};
    alert.payment_methods = {"sber", "sbp"};
    alert.quiet_hours = std::pair<std::string, std::string>{"22:00", "08:00"};
    alert.enabled = true;
    return alert;
  }

  std::string dsn_;
  std::int64_t alice_id_{0};
  std::int64_t bob_id_{0};
  std::int64_t blocked_id_{0};
  std::unique_ptr<PostgresAlertRepository> repo_;
};

}  // namespace

TEST_F(PostgresAlertsTest, AddAndListRoundTrip) {
  const auto id = repo_->add(make_alert(alice_id_));
  ASSERT_GT(id, 0);

  const auto alerts = repo_->list_by_user(alice_id_);
  ASSERT_EQ(alerts.size(), 1u);
  const auto& alert = alerts[0];

  EXPECT_EQ(alert.id, id);
  EXPECT_EQ(alert.user_id, alice_id_);
  ASSERT_TRUE(alert.min_net_profit.has_value());
  EXPECT_EQ(alert.min_net_profit->currency(), "RUB");
  EXPECT_EQ(alert.min_net_profit->to_string(8), "10.50000000");
  ASSERT_TRUE(alert.max_risk.has_value());
  EXPECT_EQ(*alert.max_risk, 55);
  EXPECT_EQ(alert.assets, (std::vector<std::string>{"USDT", "BTC"}));
  EXPECT_EQ(alert.fiats, std::vector<std::string>{"RUB"});
  EXPECT_EQ(alert.payment_methods, (std::vector<std::string>{"sber", "sbp"}));
  ASSERT_TRUE(alert.quiet_hours.has_value());
  EXPECT_EQ(alert.quiet_hours->first, "22:00");
  EXPECT_EQ(alert.quiet_hours->second, "08:00");
  EXPECT_TRUE(alert.enabled);

  const auto now = std::chrono::system_clock::now();
  EXPECT_LE(alert.created_at, now);
  EXPECT_GE(alert.created_at, now - std::chrono::minutes(5));
}

TEST_F(PostgresAlertsTest, EmptyArraysAndNullsRoundTrip) {
  Alert alert;
  alert.user_id = alice_id_;
  const auto id = repo_->add(alert);
  ASSERT_GT(id, 0);

  const auto alerts = repo_->list_by_user(alice_id_);
  ASSERT_EQ(alerts.size(), 1u);
  EXPECT_FALSE(alerts[0].min_net_profit.has_value());
  EXPECT_FALSE(alerts[0].max_risk.has_value());
  EXPECT_TRUE(alerts[0].assets.empty());
  EXPECT_TRUE(alerts[0].fiats.empty());
  EXPECT_TRUE(alerts[0].payment_methods.empty());
  EXPECT_FALSE(alerts[0].quiet_hours.has_value());
  EXPECT_TRUE(alerts[0].enabled);
}

TEST_F(PostgresAlertsTest, ArrayWithSpecialCharactersRoundTrips) {
  Alert alert;
  alert.user_id = alice_id_;
  alert.assets = {"USDT", "BTC,ETH", "say\"hi", "with space"};
  alert.enabled = true;
  ASSERT_GT(repo_->add(alert), 0);

  const auto alerts = repo_->list_by_user(alice_id_);
  ASSERT_EQ(alerts.size(), 1u);
  EXPECT_EQ(alerts[0].assets, alert.assets);
}

TEST_F(PostgresAlertsTest, ListByUserSeparatesUsersAndOrdersNewestFirst) {
  const auto first = repo_->add(make_alert(alice_id_));
  const auto second = repo_->add(make_alert(alice_id_));
  const auto other = repo_->add(make_alert(bob_id_));
  ASSERT_GT(first, 0);
  ASSERT_GT(second, first);

  const auto alice = repo_->list_by_user(alice_id_);
  ASSERT_EQ(alice.size(), 2u);
  EXPECT_EQ(alice[0].id, second);
  EXPECT_EQ(alice[1].id, first);

  const auto bob = repo_->list_by_user(bob_id_);
  ASSERT_EQ(bob.size(), 1u);
  EXPECT_EQ(bob[0].id, other);
}

TEST_F(PostgresAlertsTest, ListEnabledJoinsActiveUsersAndExcludesDisabled) {
  const auto alice_enabled = repo_->add(make_alert(alice_id_));
  Alert alice_disabled = make_alert(alice_id_);
  alice_disabled.enabled = false;
  const auto disabled_id = repo_->add(alice_disabled);
  const auto bob_enabled = repo_->add(make_alert(bob_id_));
  const auto blocked_enabled = repo_->add(make_alert(blocked_id_));
  ASSERT_GT(alice_enabled, 0);
  ASSERT_GT(disabled_id, 0);
  ASSERT_GT(bob_enabled, 0);
  ASSERT_GT(blocked_enabled, 0);

  std::vector<EnabledAlert> ours;
  for (const auto& item : repo_->list_enabled()) {
    if (item.alert.user_id == alice_id_ || item.alert.user_id == bob_id_ ||
        item.alert.user_id == blocked_id_) {
      ours.push_back(item);
    }
  }

  ASSERT_EQ(ours.size(), 2u);
  for (const auto& item : ours) {
    EXPECT_NE(item.alert.id, disabled_id);
    EXPECT_NE(item.alert.id, blocked_enabled);
    EXPECT_NE(item.alert.user_id, blocked_id_);
    if (item.alert.id == alice_enabled) {
      EXPECT_EQ(item.alert.user_id, alice_id_);
      EXPECT_EQ(item.tg_user_id, kAliceTg);
    } else {
      EXPECT_EQ(item.alert.id, bob_enabled);
      EXPECT_EQ(item.alert.user_id, bob_id_);
      EXPECT_EQ(item.tg_user_id, kBobTg);
    }
  }
}

TEST_F(PostgresAlertsTest, DisableAllAndById) {
  const auto first = repo_->add(make_alert(alice_id_));
  const auto second = repo_->add(make_alert(alice_id_));
  const auto third = repo_->add(make_alert(alice_id_));
  ASSERT_GT(first, 0);
  ASSERT_GT(second, 0);
  ASSERT_GT(third, 0);

  EXPECT_EQ(repo_->disable(alice_id_, std::nullopt), 3u);
  EXPECT_EQ(repo_->disable(alice_id_, std::nullopt), 0u);
  for (const auto& alert : repo_->list_by_user(alice_id_)) EXPECT_FALSE(alert.enabled);

  const auto fourth = repo_->add(make_alert(alice_id_));
  const auto fifth = repo_->add(make_alert(alice_id_));
  EXPECT_EQ(repo_->disable(alice_id_, fourth), 1u);
  EXPECT_EQ(repo_->disable(alice_id_, fourth), 0u);
  EXPECT_EQ(repo_->disable(alice_id_, 999999), 0u);

  bool fourth_enabled = true;
  bool fifth_enabled = false;
  for (const auto& alert : repo_->list_by_user(alice_id_)) {
    if (alert.id == fourth) fourth_enabled = alert.enabled;
    if (alert.id == fifth) fifth_enabled = alert.enabled;
  }
  EXPECT_FALSE(fourth_enabled);
  EXPECT_TRUE(fifth_enabled);
}

TEST_F(PostgresAlertsTest, RemoveOwnAndForeign) {
  const auto alice_alert = repo_->add(make_alert(alice_id_));
  const auto bob_alert = repo_->add(make_alert(bob_id_));
  ASSERT_GT(alice_alert, 0);
  ASSERT_GT(bob_alert, 0);

  EXPECT_FALSE(repo_->remove(alice_id_, bob_alert));
  EXPECT_TRUE(repo_->remove(alice_id_, alice_alert));
  EXPECT_TRUE(repo_->list_by_user(alice_id_).empty());
  EXPECT_FALSE(repo_->remove(alice_id_, alice_alert));
  EXPECT_EQ(repo_->list_by_user(bob_id_).size(), 1u);
}

TEST_F(PostgresAlertsTest, DisabledRuleRoundTripsAndIsNotEnabled) {
  Alert alert = make_alert(alice_id_);
  alert.enabled = false;
  const auto id = repo_->add(alert);
  ASSERT_GT(id, 0);

  const auto alerts = repo_->list_by_user(alice_id_);
  ASSERT_EQ(alerts.size(), 1u);
  EXPECT_FALSE(alerts[0].enabled);

  for (const auto& item : repo_->list_enabled()) {
    EXPECT_NE(item.alert.id, id);
  }
}
