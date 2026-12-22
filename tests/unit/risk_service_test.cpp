#include <gtest/gtest.h>

#include <optional>
#include <utility>

#include "p2p/app/risk_service.hpp"
#include "support/fakes.hpp"

namespace {

using namespace p2p::domain;
using namespace p2p::app;
using namespace p2p::test;

P2POffer make_offer() {
  P2POffer offer;
  offer.id = 1;
  offer.platform_code = "mock";
  offer.snapshot_id = 10;
  offer.payment_method = "sber";
  offer.payment_method_kind = PaymentMethodKind::bank;
  offer.counterparty_rating = 100;
  offer.completed_orders = 100;
  offer.account_age_days = 365;
  return offer;
}

BlacklistEntry make_blacklist_entry(std::string hash, BlacklistStatus status) {
  BlacklistEntry entry;
  entry.type = BlacklistType::payment_method;
  entry.value_hash = std::move(hash);
  entry.status = status;
  entry.added_by = 99;
  return entry;
}

class RiskServiceTest : public ::testing::Test {
 protected:
  void SetUp() override { offers.seed_offer(make_offer()); }

  void reseed(const P2POffer& offer) {
    offers = FakeOfferRepository{};
    offers.seed_offer(offer);
  }

  RiskService make() { return RiskService{offers, blacklist, hasher}; }

  FakeOfferRepository offers;
  FakeBlacklistRepository blacklist;
  FakeHasher hasher;
};

}  // namespace

TEST_F(RiskServiceTest, HealthyBankNoBlacklist) {
  auto service = make();
  const auto result = service.evaluate(1);

  ASSERT_EQ(result.status, RiskStatus::ok);
  ASSERT_TRUE(result.score.has_value());
  EXPECT_EQ(result.score->value, 5);  // rating 100->0, orders 100->0, age 365->0, bank->5
  EXPECT_EQ(result.score->factors.rating, 0);
  EXPECT_EQ(result.score->factors.orders, 0);
  EXPECT_EQ(result.score->factors.age, 0);
  EXPECT_EQ(result.score->factors.payment, 5);
  EXPECT_FALSE(result.blacklist_hit);
  ASSERT_TRUE(result.offer.has_value());
  EXPECT_EQ(result.offer->id, 1);
}

TEST_F(RiskServiceTest, CryptoRaisesRisk) {
  auto offer = make_offer();
  offer.payment_method = "usdt_trc";
  offer.payment_method_kind = PaymentMethodKind::crypto;
  reseed(offer);

  const auto result = make().evaluate(1);

  ASSERT_EQ(result.status, RiskStatus::ok);
  ASSERT_TRUE(result.score.has_value());
  EXPECT_EQ(result.score->value, 20);
  EXPECT_EQ(result.score->factors.payment, 20);
}

TEST_F(RiskServiceTest, BlacklistRaisesBankTo20) {
  blacklist.seed(make_blacklist_entry("sha256:sber", BlacklistStatus::approved));

  const auto result = make().evaluate(1);

  ASSERT_EQ(result.status, RiskStatus::ok);
  ASSERT_TRUE(result.score.has_value());
  EXPECT_TRUE(result.blacklist_hit);
  EXPECT_EQ(result.score->value, 20);  // max(5, 20)
  EXPECT_EQ(result.score->factors.payment, 20);
}

TEST_F(RiskServiceTest, BlacklistDoesNotLowerCrypto) {
  auto offer = make_offer();
  offer.payment_method = "usdt_trc";
  offer.payment_method_kind = PaymentMethodKind::crypto;
  reseed(offer);
  blacklist.seed(make_blacklist_entry("sha256:usdt_trc", BlacklistStatus::approved));

  const auto result = make().evaluate(1);

  ASSERT_EQ(result.status, RiskStatus::ok);
  ASSERT_TRUE(result.score.has_value());
  EXPECT_TRUE(result.blacklist_hit);
  EXPECT_EQ(result.score->value, 20);  // max(20, 20), не понижает
}

TEST_F(RiskServiceTest, PendingBlacklistIsNotAHit) {
  blacklist.seed(make_blacklist_entry("sha256:sber", BlacklistStatus::pending));

  const auto result = make().evaluate(1);

  ASSERT_EQ(result.status, RiskStatus::ok);
  EXPECT_FALSE(result.blacklist_hit);
  EXPECT_EQ(result.score->value, 5);
}

TEST_F(RiskServiceTest, NotFound) {
  const auto result = make().evaluate(999);

  EXPECT_EQ(result.status, RiskStatus::not_found);
  EXPECT_FALSE(result.offer.has_value());
  EXPECT_FALSE(result.score.has_value());
  EXPECT_FALSE(result.blacklist_hit);
}

TEST_F(RiskServiceTest, Stale) {
  offers.last_snapshot_id = 11;  // последний снимок ушёл вперёд

  const auto result = make().evaluate(1);

  EXPECT_EQ(result.status, RiskStatus::stale);
  EXPECT_FALSE(result.score.has_value());
}

TEST_F(RiskServiceTest, UnknownKindGives20) {
  auto offer = make_offer();
  offer.payment_method_kind = PaymentMethodKind::unknown;
  reseed(offer);

  const auto result = make().evaluate(1);

  ASSERT_EQ(result.status, RiskStatus::ok);
  ASSERT_TRUE(result.score.has_value());
  EXPECT_EQ(result.score->factors.payment, 20);
  EXPECT_EQ(result.score->value, 20);
}

TEST_F(RiskServiceTest, EvaluateForOfferSkipsFind) {
  const auto result = make().evaluate_for_offer(make_offer());

  ASSERT_EQ(result.status, RiskStatus::ok);
  EXPECT_TRUE(result.offer.has_value());
  EXPECT_EQ(offers.find_calls, 0);
}

TEST_F(RiskServiceTest, NoSnapshotIsStale) {
  offers = FakeOfferRepository{};

  const auto result = make().evaluate_for_offer(make_offer());

  EXPECT_EQ(result.status, RiskStatus::stale);
  EXPECT_FALSE(result.score.has_value());
}
