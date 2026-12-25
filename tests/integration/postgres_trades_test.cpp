#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "p2p/adapters/storage/migrator.hpp"
#include "p2p/adapters/storage/postgres_trades.hpp"
#include "support/db_cleanup.hpp"

#ifndef P2P_MIGRATIONS_DIR
#define P2P_MIGRATIONS_DIR "migrations"
#endif

namespace {

using p2p::adapters::storage::PostgresTradeRepository;
using p2p::domain::DynamicMoney;
using p2p::domain::Percent;
using p2p::domain::Trade;

// Выделенный диапазон tg_user_id, чтобы не пересекаться с другими интеграционными тестами.
constexpr std::int64_t kAliceTg = 900000201;
constexpr std::int64_t kBobTg = 900000202;

class PostgresTradesTest : public ::testing::Test {
 protected:
  void SetUp() override {
    dsn_ = p2p::test::test_database_url();
    if (dsn_.empty()) GTEST_SKIP() << "P2P_TEST_DATABASE_URL is not set";

    // Реальные миграции: тест проверяет и схему 0008, и SQL репозитория.
    p2p::adapters::storage::Migrator migrator{dsn_, P2P_MIGRATIONS_DIR};
    migrator.run(false);

    p2p::test::exec_sql(dsn_, cleanup_sql());
    p2p::test::exec_sql(dsn_,
                        "INSERT INTO users (tg_user_id, status) VALUES "
                        "(900000201, 'active'), (900000202, 'active') "
                        "ON CONFLICT (tg_user_id) DO UPDATE SET status = 'active';");

    alice_id_ = lookup_user_id(kAliceTg);
    bob_id_ = lookup_user_id(kBobTg);
    ASSERT_GT(alice_id_, 0);
    ASSERT_GT(bob_id_, 0);

    repo_ = std::make_unique<PostgresTradeRepository>(dsn_, 2);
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
    return "DELETE FROM trades WHERE user_id IN "
           "(SELECT id FROM users WHERE tg_user_id IN (900000201, 900000202));"
           "DELETE FROM users WHERE tg_user_id IN (900000201, 900000202);";
  }

  static Trade make_trade(std::int64_t owner_id, std::string platform = "bybit",
                          std::optional<std::string> payment_method = std::nullopt,
                          std::optional<std::string> notes = std::nullopt) {
    Trade trade;
    trade.user_id = owner_id;
    trade.platform_code = std::move(platform);
    trade.asset = "USDT";
    trade.fiat = "RUB";
    trade.buy_price = DynamicMoney::parse("90", "RUB");
    trade.sell_price = DynamicMoney::parse("92.5", "RUB");
    trade.volume = DynamicMoney::parse("100", "USDT");
    trade.fees = DynamicMoney::parse("10", "RUB");
    trade.net_profit = DynamicMoney::parse("240", "RUB");
    trade.net_profit_pct = Percent::from_micro(2'666'667);
    trade.payment_method_code = std::move(payment_method);
    trade.notes = std::move(notes);
    return trade;
  }

  std::string dsn_;
  std::int64_t alice_id_{0};
  std::int64_t bob_id_{0};
  std::unique_ptr<PostgresTradeRepository> repo_;
};

}  // namespace

TEST_F(PostgresTradesTest, AddAndListRoundTrip) {
  const auto id = repo_->add(make_trade(alice_id_, "bybit", std::string{"sber"},
                                        std::string{"test note"}));
  ASSERT_GT(id, 0);

  const auto trades = repo_->list_by_user(alice_id_, 10, 0);
  ASSERT_EQ(trades.size(), 1u);
  const auto& trade = trades[0];

  EXPECT_EQ(trade.id, id);
  EXPECT_EQ(trade.user_id, alice_id_);
  EXPECT_EQ(trade.platform_code, "bybit");
  EXPECT_EQ(trade.asset, "USDT");
  EXPECT_EQ(trade.fiat, "RUB");

  EXPECT_EQ(trade.buy_price.currency(), "RUB");
  EXPECT_EQ(trade.buy_price.to_string(8), "90.00000000");
  EXPECT_EQ(trade.sell_price.currency(), "RUB");
  EXPECT_EQ(trade.sell_price.to_string(8), "92.50000000");
  EXPECT_EQ(trade.volume.currency(), "USDT");
  EXPECT_EQ(trade.volume.to_string(8), "100.00000000");
  EXPECT_EQ(trade.fees.currency(), "RUB");
  EXPECT_EQ(trade.fees.to_string(8), "10.00000000");
  EXPECT_EQ(trade.net_profit.currency(), "RUB");
  EXPECT_EQ(trade.net_profit.to_string(8), "240.00000000");
  EXPECT_EQ(trade.net_profit_pct.micro(), 2'666'667);

  ASSERT_TRUE(trade.payment_method_code.has_value());
  EXPECT_EQ(*trade.payment_method_code, "sber");
  ASSERT_TRUE(trade.notes.has_value());
  EXPECT_EQ(*trade.notes, "test note");

  const auto now = std::chrono::system_clock::now();
  EXPECT_LE(trade.created_at, now);
  EXPECT_GE(trade.created_at, now - std::chrono::minutes(5));
}

TEST_F(PostgresTradesTest, OptionalFieldsRoundTripAsNull) {
  const auto id = repo_->add(make_trade(alice_id_));
  ASSERT_GT(id, 0);

  const auto trades = repo_->list_by_user(alice_id_, 10, 0);
  ASSERT_EQ(trades.size(), 1u);
  EXPECT_FALSE(trades[0].payment_method_code.has_value());
  EXPECT_FALSE(trades[0].notes.has_value());
}

TEST_F(PostgresTradesTest, NegativePercentRoundTripsExactly) {
  auto trade = make_trade(alice_id_);
  trade.net_profit = DynamicMoney::parse("-5.1", "RUB");
  trade.net_profit_pct = Percent::from_micro(-5'100'000);
  ASSERT_GT(repo_->add(trade), 0);

  auto fractional = make_trade(alice_id_);
  fractional.net_profit_pct = Percent::from_micro(123'456'789);
  ASSERT_GT(repo_->add(fractional), 0);

  const auto trades = repo_->list_by_user(alice_id_, 10, 0);
  ASSERT_EQ(trades.size(), 2u);
  EXPECT_EQ(trades[0].net_profit_pct.micro(), 123'456'789);
  EXPECT_EQ(trades[1].net_profit_pct.micro(), -5'100'000);
  EXPECT_EQ(trades[1].net_profit.to_string(2), "-5.10");
}

TEST_F(PostgresTradesTest, AddReturnsIncreasingIds) {
  const auto first = repo_->add(make_trade(alice_id_));
  const auto second = repo_->add(make_trade(alice_id_));
  EXPECT_GT(first, 0);
  EXPECT_GT(second, first);
}

TEST_F(PostgresTradesTest, ListOrdersNewestFirst) {
  const auto first = repo_->add(make_trade(alice_id_, "first"));
  const auto second = repo_->add(make_trade(alice_id_, "second"));
  const auto third = repo_->add(make_trade(alice_id_, "third"));

  const auto trades = repo_->list_by_user(alice_id_, 10, 0);
  ASSERT_EQ(trades.size(), 3u);
  EXPECT_EQ(trades[0].id, third);
  EXPECT_EQ(trades[1].id, second);
  EXPECT_EQ(trades[2].id, first);
  EXPECT_EQ(trades[0].platform_code, "third");
}

TEST_F(PostgresTradesTest, PaginationAndCount) {
  std::vector<std::int64_t> ids;
  for (int index = 0; index < 5; ++index) {
    ids.push_back(repo_->add(make_trade(alice_id_)));
  }
  ASSERT_EQ(repo_->count_by_user(alice_id_), 5u);

  const auto page_one = repo_->list_by_user(alice_id_, 2, 0);
  ASSERT_EQ(page_one.size(), 2u);
  EXPECT_EQ(page_one[0].id, ids[4]);
  EXPECT_EQ(page_one[1].id, ids[3]);

  const auto page_two = repo_->list_by_user(alice_id_, 2, 2);
  ASSERT_EQ(page_two.size(), 2u);
  EXPECT_EQ(page_two[0].id, ids[2]);
  EXPECT_EQ(page_two[1].id, ids[1]);

  const auto page_three = repo_->list_by_user(alice_id_, 2, 4);
  ASSERT_EQ(page_three.size(), 1u);
  EXPECT_EQ(page_three[0].id, ids[0]);

  EXPECT_TRUE(repo_->list_by_user(alice_id_, 2, 10).empty());
  EXPECT_EQ(repo_->count_by_user(bob_id_), 0u);
  EXPECT_TRUE(repo_->list_by_user(bob_id_, 10, 0).empty());
}

TEST_F(PostgresTradesTest, ListSeparatesUsers) {
  const auto alice_first = repo_->add(make_trade(alice_id_, "bybit"));
  const auto bob_trade = repo_->add(make_trade(bob_id_, "okx"));
  const auto alice_second = repo_->add(make_trade(alice_id_, "okx"));

  EXPECT_EQ(repo_->count_by_user(alice_id_), 2u);
  EXPECT_EQ(repo_->count_by_user(bob_id_), 1u);

  const auto alice = repo_->list_by_user(alice_id_, 10, 0);
  ASSERT_EQ(alice.size(), 2u);
  EXPECT_EQ(alice[0].id, alice_second);
  EXPECT_EQ(alice[1].id, alice_first);

  const auto bob = repo_->list_by_user(bob_id_, 10, 0);
  ASSERT_EQ(bob.size(), 1u);
  EXPECT_EQ(bob[0].id, bob_trade);
  EXPECT_EQ(bob[0].platform_code, "okx");
}

TEST_F(PostgresTradesTest, ListByUserSinceFiltersAndOrders) {
  const auto first = repo_->add(make_trade(alice_id_, "first"));
  // Гарантируем, что created_at второй сделки строго больше: от этого зависит
  // проверка включительной границы since ниже.
  std::this_thread::sleep_for(std::chrono::milliseconds(2));
  const auto second = repo_->add(make_trade(alice_id_, "second"));
  const auto bob_trade = repo_->add(make_trade(bob_id_, "bob"));
  ASSERT_GT(first, 0);
  ASSERT_GT(second, 0);
  ASSERT_GT(bob_trade, 0);

  const auto now = std::chrono::system_clock::now();
  EXPECT_TRUE(repo_->list_by_user_since(alice_id_, now + std::chrono::hours(1)).empty());

  const auto all = repo_->list_by_user_since(alice_id_, now - std::chrono::hours(1));
  ASSERT_EQ(all.size(), 2u);
  EXPECT_EQ(all[0].id, second);
  EXPECT_EQ(all[1].id, first);

  // Граница включительная: since, равный created_at самой свежей сделки, её возвращает.
  const auto from_newest = repo_->list_by_user_since(alice_id_, all.front().created_at);
  ASSERT_EQ(from_newest.size(), 1u);
  EXPECT_EQ(from_newest[0].id, second);

  EXPECT_TRUE(repo_->list_by_user_since(bob_id_, now + std::chrono::hours(1)).empty());
}

TEST_F(PostgresTradesTest, NegativeFeesAreRejectedByCheckConstraint) {
  auto trade = make_trade(alice_id_);
  trade.fees = DynamicMoney::parse("-1", "RUB");
  EXPECT_THROW((void)repo_->add(trade), std::exception);
  EXPECT_EQ(repo_->count_by_user(alice_id_), 0u);
}
