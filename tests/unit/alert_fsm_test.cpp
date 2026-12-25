#include <gtest/gtest.h>

#include <chrono>

#include "p2p/app/alert_fsm.hpp"

namespace {

using p2p::app::AlertDraft;
using p2p::app::AlertFsm;
using p2p::app::AlertStep;
using p2p::domain::DynamicMoney;
using p2p::domain::ExternalUserId;

class AlertFsmTest : public ::testing::Test {
 protected:
  AlertFsmTest() : fsm_(std::chrono::minutes{10}, [this] { return now_; }) {}

  std::chrono::steady_clock::time_point now_{std::chrono::seconds{1000}};
  AlertFsm fsm_;
  ExternalUserId alice{1001};
  ExternalUserId bob{1002};
};

}  // namespace

TEST_F(AlertFsmTest, StartCreatesMinNetProfitDraft) {
  EXPECT_FALSE(fsm_.get(alice).has_value());

  const auto draft = fsm_.start(alice);
  EXPECT_EQ(draft.step, AlertStep::min_net_profit);
  EXPECT_EQ(draft.started_at, now_);
  EXPECT_FALSE(draft.min_net_profit.has_value());
  EXPECT_FALSE(draft.max_risk.has_value());
  EXPECT_TRUE(draft.assets.empty());

  const auto loaded = fsm_.get(alice);
  ASSERT_TRUE(loaded.has_value());
  EXPECT_EQ(loaded->step, AlertStep::min_net_profit);
  EXPECT_EQ(loaded->started_at, now_);
}

TEST_F(AlertFsmTest, PutUpdatesDraftAndPreservesStartedAt) {
  const auto started = fsm_.start(alice);
  now_ += std::chrono::minutes{2};

  AlertDraft draft = *fsm_.get(alice);
  draft.min_net_profit = DynamicMoney::parse("10.5", "RUB");
  draft.max_risk = 55;
  draft.assets = {"USDT"};
  draft.fiats = {};
  draft.step = AlertStep::assets;
  draft.started_at = now_ + std::chrono::minutes{5};

  const auto updated = fsm_.put(alice, draft);
  ASSERT_TRUE(updated.has_value());
  EXPECT_EQ(updated->step, AlertStep::assets);
  ASSERT_TRUE(updated->min_net_profit.has_value());
  EXPECT_EQ(updated->min_net_profit->to_string(2), "10.50");
  ASSERT_TRUE(updated->max_risk.has_value());
  EXPECT_EQ(*updated->max_risk, 55);
  EXPECT_EQ(updated->assets, std::vector<std::string>{"USDT"});
  EXPECT_EQ(updated->started_at, started.started_at);

  const auto loaded = fsm_.get(alice);
  ASSERT_TRUE(loaded.has_value());
  EXPECT_EQ(loaded->step, AlertStep::assets);
  EXPECT_EQ(loaded->started_at, started.started_at);
}

TEST_F(AlertFsmTest, PutWithoutDraftReturnsNullopt) {
  AlertDraft draft;
  draft.step = AlertStep::max_risk;
  EXPECT_FALSE(fsm_.put(alice, draft).has_value());
}

TEST_F(AlertFsmTest, ClearRemovesDraft) {
  (void)fsm_.start(alice);
  ASSERT_TRUE(fsm_.get(alice).has_value());

  fsm_.clear(alice);
  EXPECT_FALSE(fsm_.get(alice).has_value());
  EXPECT_FALSE(fsm_.get(bob).has_value());
}

TEST_F(AlertFsmTest, TtlBoundaryIsStillValid) {
  (void)fsm_.start(alice);
  now_ += std::chrono::minutes{10};

  const auto loaded = fsm_.get(alice);
  ASSERT_TRUE(loaded.has_value());
  EXPECT_EQ(loaded->step, AlertStep::min_net_profit);
  EXPECT_TRUE(fsm_.put(alice, *loaded).has_value());
}

TEST_F(AlertFsmTest, ExpiredDraftIsDroppedOnGet) {
  (void)fsm_.start(alice);
  now_ += std::chrono::minutes{10} + std::chrono::seconds{1};

  EXPECT_FALSE(fsm_.get(alice).has_value());
  EXPECT_FALSE(fsm_.get(alice).has_value());

  const auto restarted = fsm_.start(alice);
  EXPECT_EQ(restarted.started_at, now_);
}

TEST_F(AlertFsmTest, ExpiredDraftIsDroppedOnPut) {
  (void)fsm_.start(alice);
  AlertDraft draft = *fsm_.get(alice);
  draft.step = AlertStep::max_risk;
  now_ += std::chrono::minutes{11};

  EXPECT_FALSE(fsm_.put(alice, draft).has_value());

  const auto restarted = fsm_.start(alice);
  EXPECT_EQ(restarted.step, AlertStep::min_net_profit);
  EXPECT_EQ(restarted.started_at, now_);
}

TEST_F(AlertFsmTest, StartResetsExistingDraft) {
  (void)fsm_.start(alice);
  AlertDraft draft = *fsm_.get(alice);
  draft.min_net_profit = DynamicMoney::parse("5", "RUB");
  draft.assets = {"USDT"};
  draft.step = AlertStep::fiats;
  ASSERT_TRUE(fsm_.put(alice, draft).has_value());

  now_ += std::chrono::minutes{1};
  const auto restarted = fsm_.start(alice);
  EXPECT_EQ(restarted.step, AlertStep::min_net_profit);
  EXPECT_FALSE(restarted.min_net_profit.has_value());
  EXPECT_TRUE(restarted.assets.empty());
  EXPECT_EQ(restarted.started_at, now_);
}

TEST_F(AlertFsmTest, DifferentActorsAreIsolated) {
  (void)fsm_.start(alice);
  AlertDraft draft = *fsm_.get(alice);
  draft.max_risk = 30;
  draft.step = AlertStep::assets;
  ASSERT_TRUE(fsm_.put(alice, draft).has_value());

  EXPECT_FALSE(fsm_.get(bob).has_value());
  const auto bob_draft = fsm_.start(bob);
  EXPECT_EQ(bob_draft.step, AlertStep::min_net_profit);

  const auto alice_draft = fsm_.get(alice);
  ASSERT_TRUE(alice_draft.has_value());
  ASSERT_TRUE(alice_draft->max_risk.has_value());
  EXPECT_EQ(*alice_draft->max_risk, 30);
}
