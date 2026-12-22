#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>

#include "p2p/adapters/scanners/mock_provider.hpp"
#include "p2p/adapters/storage/migrator.hpp"
#include "p2p/adapters/storage/postgres_offers.hpp"
#include "support/db_cleanup.hpp"

#ifndef P2P_MIGRATIONS_DIR
#define P2P_MIGRATIONS_DIR "migrations"
#endif

namespace {

using p2p::adapters::scanners::MockProvider;
using p2p::adapters::scanners::MockProviderOptions;
using p2p::adapters::storage::PostgresOfferRepository;
using p2p::domain::OfferQuery;

class PostgresOffersTest : public ::testing::Test {
 protected:
  void SetUp() override {
    dsn_ = p2p::test::test_database_url();
    if (dsn_.empty()) GTEST_SKIP() << "P2P_TEST_DATABASE_URL is not set";

    p2p::adapters::storage::Migrator migrator{dsn_, P2P_MIGRATIONS_DIR};
    migrator.run(false);

    cleanup();
  }

  void TearDown() override {
    if (dsn_.empty()) return;
    try {
      cleanup();
    } catch (...) {
      // Уборка не должна маскировать результат теста.
    }
  }

  void cleanup() {
    p2p::test::exec_sql(
        dsn_,
        "DELETE FROM p2p_offers WHERE platform_id IN "
        "(SELECT id FROM platforms WHERE code = 'mock');");
    p2p::test::exec_sql(
        dsn_,
        "DELETE FROM offer_snapshots WHERE platform_id IN "
        "(SELECT id FROM platforms WHERE code = 'mock');");
  }

  std::string dsn_;
};

}  // namespace

TEST_F(PostgresOffersTest, SaveAndReadLatestSnapshotRoundTrip) {
  MockProvider provider{MockProviderOptions{"mock", 42, 10}};
  auto snapshot = provider.fetch(OfferQuery{});
  ASSERT_EQ(snapshot.offers.size(), 10u);

  PostgresOfferRepository repository{dsn_, 2};
  repository.save_snapshot(snapshot);

  // Контракт порта: репозиторий заполняет идентификаторы прямо в снимке.
  for (const auto& saved : snapshot.offers) {
    EXPECT_GT(saved.id, 0);
    EXPECT_GT(saved.snapshot_id, 0);
  }

  const auto loaded = repository.latest("mock");
  ASSERT_EQ(loaded.size(), snapshot.offers.size());

  for (const auto& original : snapshot.offers) {
    const p2p::domain::P2POffer* match = nullptr;
    for (const auto& candidate : loaded) {
      if (candidate.external_id == original.external_id) {
        match = &candidate;
        break;
      }
    }

    ASSERT_NE(match, nullptr) << original.external_id;
    EXPECT_TRUE(match->side == original.side);
    EXPECT_EQ(match->platform_code, "mock");
    EXPECT_EQ(match->snapshot_id, original.snapshot_id);
    EXPECT_EQ(match->price.to_string(8), original.price.to_string(8));
    EXPECT_EQ(match->limits.min_amount.to_string(8), original.limits.min_amount.to_string(8));
    EXPECT_EQ(match->limits.max_amount.to_string(8), original.limits.max_amount.to_string(8));
    EXPECT_EQ(match->limits.available.to_string(8), original.limits.available.to_string(8));
    EXPECT_EQ(match->payment_method, original.payment_method);
    EXPECT_EQ(match->counterparty_rating, original.counterparty_rating);
    EXPECT_EQ(match->completed_orders, original.completed_orders);
    EXPECT_EQ(match->account_age_days, original.account_age_days);
    EXPECT_EQ(match->payment_method_kind, original.payment_method_kind);
  }
}

// payment_method_kind не хранится в p2p_offers: он восстанавливается join'ом
// с payment_methods (0004 засеял sber/tinkoff = bank, sbp = psp).
TEST_F(PostgresOffersTest, PaymentMethodKindIsPopulatedViaJoin) {
  MockProvider provider{MockProviderOptions{"mock", 42, 12}};
  auto snapshot = provider.fetch(OfferQuery{});
  PostgresOfferRepository repository{dsn_, 2};
  repository.save_snapshot(snapshot);

  const auto loaded = repository.latest("mock");
  ASSERT_EQ(loaded.size(), snapshot.offers.size());

  bool saw_bank = false;
  bool saw_psp = false;
  for (const auto& offer : loaded) {
    EXPECT_NE(offer.payment_method_kind, p2p::domain::PaymentMethodKind::unknown)
        << offer.payment_method;
    if (offer.payment_method == "sber" || offer.payment_method == "tinkoff") {
      EXPECT_EQ(offer.payment_method_kind, p2p::domain::PaymentMethodKind::bank);
      saw_bank = true;
    } else if (offer.payment_method == "sbp") {
      EXPECT_EQ(offer.payment_method_kind, p2p::domain::PaymentMethodKind::psp);
      saw_psp = true;
    } else {
      ADD_FAILURE() << "unexpected payment method: " << offer.payment_method;
    }
  }
  EXPECT_TRUE(saw_bank);
  EXPECT_TRUE(saw_psp);

  // find_by_id использует тот же SELECT и тот же join.
  const auto by_id = repository.find_by_id(loaded.front().id);
  ASSERT_TRUE(by_id.has_value());
  EXPECT_EQ(by_id->payment_method_kind, loaded.front().payment_method_kind);
}

// Код способа оплаты вне справочника не сохраняется: p2p_offers.payment_method_id NOT NULL.
TEST_F(PostgresOffersTest, UnknownPaymentMethodCodeIsRejectedOnSave) {
  MockProvider provider{MockProviderOptions{"mock", 42, 2}};
  auto snapshot = provider.fetch(OfferQuery{});
  ASSERT_FALSE(snapshot.offers.empty());
  snapshot.offers.front().payment_method = "no_such_code";

  PostgresOfferRepository repository{dsn_, 2};
  EXPECT_THROW(repository.save_snapshot(snapshot), std::runtime_error);
}

TEST_F(PostgresOffersTest, LatestReturnsOnlyNewestSnapshot) {
  PostgresOfferRepository repository{dsn_, 2};

  MockProvider first{MockProviderOptions{"mock", 1, 4}};
  auto first_snapshot = first.fetch(OfferQuery{});
  repository.save_snapshot(first_snapshot);

  MockProvider second{MockProviderOptions{"mock", 2, 6}};
  auto second_snapshot = second.fetch(OfferQuery{});
  repository.save_snapshot(second_snapshot);

  const auto loaded = repository.latest("mock");
  EXPECT_EQ(loaded.size(), 6u);
  for (const auto& offer : loaded) {
    EXPECT_EQ(offer.snapshot_id, second_snapshot.offers.front().snapshot_id);
  }
}

TEST_F(PostgresOffersTest, LatestSnapshotIdFollowsLastSave) {
  PostgresOfferRepository repository{dsn_, 2};
  EXPECT_EQ(repository.latest_snapshot_id("mock"), 0);

  MockProvider provider{MockProviderOptions{"mock", 5, 3}};
  auto first_snapshot = provider.fetch(OfferQuery{});
  repository.save_snapshot(first_snapshot);
  const auto first_id = repository.latest_snapshot_id("mock");
  EXPECT_EQ(first_id, first_snapshot.offers.front().snapshot_id);

  auto second_snapshot = provider.fetch(OfferQuery{});
  repository.save_snapshot(second_snapshot);
  const auto second_id = repository.latest_snapshot_id("mock");

  EXPECT_GT(second_id, first_id);
  EXPECT_EQ(second_id, second_snapshot.offers.front().snapshot_id);

  const auto by_id = repository.find_by_id(first_snapshot.offers.front().id);
  ASSERT_TRUE(by_id.has_value());
  EXPECT_EQ(by_id->snapshot_id, first_id);
}

TEST_F(PostgresOffersTest, LatestForUnknownPlatformIsEmpty) {
  PostgresOfferRepository repository{dsn_, 2};
  EXPECT_TRUE(repository.latest("no-such-platform").empty());
  EXPECT_EQ(repository.latest_snapshot_id("no-such-platform"), 0);
}

TEST_F(PostgresOffersTest, UnknownPlatformCodeIsRejectedOnSave) {
  MockProvider provider{MockProviderOptions{"no-such-platform", 1, 2}};
  auto snapshot = provider.fetch(OfferQuery{});
  PostgresOfferRepository repository{dsn_, 2};

  EXPECT_THROW(repository.save_snapshot(snapshot), std::runtime_error);
}

TEST_F(PostgresOffersTest, EmptySnapshotIsNoOp) {
  PostgresOfferRepository repository{dsn_, 2};

  MockProvider provider{MockProviderOptions{"mock", 1, 0}};
  auto snapshot = provider.fetch(OfferQuery{});
  EXPECT_NO_THROW(repository.save_snapshot(snapshot));
  EXPECT_TRUE(repository.latest("mock").empty());
  EXPECT_EQ(repository.latest_snapshot_id("mock"), 0);
}

TEST_F(PostgresOffersTest, FindByIdReturnsSavedOffer) {
  MockProvider provider{MockProviderOptions{"mock", 42, 4}};
  auto snapshot = provider.fetch(OfferQuery{});
  PostgresOfferRepository repository{dsn_, 2};
  repository.save_snapshot(snapshot);

  const auto loaded = repository.latest("mock");
  ASSERT_FALSE(loaded.empty());

  const auto by_id = repository.find_by_id(loaded.front().id);
  ASSERT_TRUE(by_id.has_value());
  EXPECT_EQ(by_id->external_id, loaded.front().external_id);
  EXPECT_EQ(by_id->price.to_string(8), loaded.front().price.to_string(8));
  EXPECT_EQ(by_id->snapshot_id, loaded.front().snapshot_id);
  EXPECT_TRUE(by_id->side == loaded.front().side);

  EXPECT_FALSE(repository.find_by_id(999999999).has_value());
}
