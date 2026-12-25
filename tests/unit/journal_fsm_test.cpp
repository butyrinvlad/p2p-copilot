#include <gtest/gtest.h>

#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "p2p/app/journal_fsm.hpp"

namespace {

using p2p::app::JournalDraft;
using p2p::app::JournalFsm;
using p2p::app::JournalStep;
using p2p::domain::DynamicMoney;
using p2p::domain::ExternalUserId;

class JournalFsmTest : public ::testing::Test {
 protected:
  JournalFsmTest() : fsm_(std::chrono::minutes{10}, [this] { return now_; }) {}

  std::chrono::steady_clock::time_point now_{std::chrono::seconds{1000}};
  JournalFsm fsm_;
  ExternalUserId alice{1001};
  ExternalUserId bob{1002};
};

}  // namespace

TEST_F(JournalFsmTest, StartCreatesPlatformDraft) {
  EXPECT_FALSE(fsm_.get(alice).has_value());

  const auto draft = fsm_.start(alice);
  EXPECT_EQ(draft.step, JournalStep::platform);
  EXPECT_EQ(draft.started_at, now_);
  EXPECT_TRUE(draft.platform_code.empty());

  const auto loaded = fsm_.get(alice);
  ASSERT_TRUE(loaded.has_value());
  EXPECT_EQ(loaded->step, JournalStep::platform);
  EXPECT_EQ(loaded->started_at, now_);
}

TEST_F(JournalFsmTest, PutUpdatesDraftAndPreservesStartedAt) {
  const auto started = fsm_.start(alice);
  now_ += std::chrono::minutes{2};

  JournalDraft draft = *fsm_.get(alice);
  draft.platform_code = "mock";
  draft.step = JournalStep::asset;
  draft.started_at = now_ + std::chrono::minutes{5};  // вызывающий не должен продлевать TTL

  const auto updated = fsm_.put(alice, draft);
  ASSERT_TRUE(updated.has_value());
  EXPECT_EQ(updated->platform_code, "mock");
  EXPECT_EQ(updated->step, JournalStep::asset);
  EXPECT_EQ(updated->started_at, started.started_at);

  const auto loaded = fsm_.get(alice);
  ASSERT_TRUE(loaded.has_value());
  EXPECT_EQ(loaded->platform_code, "mock");
  EXPECT_EQ(loaded->started_at, started.started_at);
}

TEST_F(JournalFsmTest, PutWithoutDraftReturnsNullopt) {
  JournalDraft draft;
  draft.step = JournalStep::asset;
  EXPECT_FALSE(fsm_.put(alice, draft).has_value());
}

TEST_F(JournalFsmTest, ClearRemovesDraft) {
  (void)fsm_.start(alice);
  ASSERT_TRUE(fsm_.get(alice).has_value());

  fsm_.clear(alice);
  EXPECT_FALSE(fsm_.get(alice).has_value());
  EXPECT_FALSE(fsm_.get(bob).has_value());
}

TEST_F(JournalFsmTest, TtlBoundaryIsStillValid) {
  (void)fsm_.start(alice);
  now_ += std::chrono::minutes{10};

  const auto loaded = fsm_.get(alice);
  ASSERT_TRUE(loaded.has_value());
  EXPECT_EQ(loaded->step, JournalStep::platform);
  EXPECT_TRUE(fsm_.put(alice, *loaded).has_value());
}

TEST_F(JournalFsmTest, ExpiredDraftIsDroppedOnGet) {
  (void)fsm_.start(alice);
  now_ += std::chrono::minutes{10} + std::chrono::seconds{1};

  EXPECT_FALSE(fsm_.get(alice).has_value());
  // Повторное обращение тоже пустое: запись удалена.
  EXPECT_FALSE(fsm_.get(alice).has_value());

  const auto restarted = fsm_.start(alice);
  EXPECT_EQ(restarted.started_at, now_);
}

TEST_F(JournalFsmTest, ExpiredDraftIsDroppedOnPut) {
  (void)fsm_.start(alice);
  JournalDraft draft = *fsm_.get(alice);
  draft.step = JournalStep::asset;
  now_ += std::chrono::minutes{11};

  EXPECT_FALSE(fsm_.put(alice, draft).has_value());

  const auto restarted = fsm_.start(alice);
  EXPECT_EQ(restarted.step, JournalStep::platform);
  EXPECT_EQ(restarted.started_at, now_);
}

TEST_F(JournalFsmTest, StartResetsExistingDraft) {
  (void)fsm_.start(alice);
  JournalDraft draft = *fsm_.get(alice);
  draft.platform_code = "mock";
  draft.step = JournalStep::asset;
  ASSERT_TRUE(fsm_.put(alice, draft).has_value());

  now_ += std::chrono::minutes{1};
  const auto restarted = fsm_.start(alice);
  EXPECT_EQ(restarted.step, JournalStep::platform);
  EXPECT_TRUE(restarted.platform_code.empty());
  EXPECT_EQ(restarted.started_at, now_);

  const auto loaded = fsm_.get(alice);
  ASSERT_TRUE(loaded.has_value());
  EXPECT_TRUE(loaded->platform_code.empty());
}

TEST_F(JournalFsmTest, StartFromSpreadStartsAtVolumeWithPrefill) {
  JournalDraft prefilled;
  prefilled.platform_code = "mock→binance";
  prefilled.asset = "USDT";
  prefilled.fiat = "RUB";
  prefilled.buy_price = DynamicMoney::parse("90", "RUB");
  prefilled.sell_price = DynamicMoney::parse("92", "RUB");
  prefilled.payment_method_code = std::string{"sber"};

  const auto draft = fsm_.start_from_spread(alice, 11, 22, prefilled);
  EXPECT_EQ(draft.step, JournalStep::volume);
  EXPECT_EQ(draft.started_at, now_);
  EXPECT_EQ(draft.platform_code, "mock→binance");
  EXPECT_EQ(draft.asset, "USDT");
  EXPECT_EQ(draft.fiat, "RUB");
  EXPECT_EQ(draft.buy_price.minor(), prefilled.buy_price.minor());
  EXPECT_EQ(draft.sell_price.minor(), prefilled.sell_price.minor());
  ASSERT_TRUE(draft.buy_offer_id.has_value());
  ASSERT_TRUE(draft.sell_offer_id.has_value());
  EXPECT_EQ(*draft.buy_offer_id, 11);
  EXPECT_EQ(*draft.sell_offer_id, 22);
  ASSERT_TRUE(draft.payment_method_code.has_value());
  EXPECT_EQ(*draft.payment_method_code, "sber");

  const auto loaded = fsm_.get(alice);
  ASSERT_TRUE(loaded.has_value());
  EXPECT_EQ(loaded->step, JournalStep::volume);
  EXPECT_EQ(*loaded->buy_offer_id, 11);
}

TEST_F(JournalFsmTest, ConcurrentAccessSmoke) {
  std::vector<std::thread> threads;
  for (int index = 0; index < 4; ++index) {
    threads.emplace_back([this, index] {
      const ExternalUserId actor = 2000 + index;
      for (int step = 0; step < 50; ++step) {
        (void)fsm_.start(actor);
        auto draft = fsm_.get(actor);
        if (draft) {
          draft->platform_code = "mock";
          (void)fsm_.put(actor, *draft);
        }
        fsm_.clear(actor);
      }
    });
  }
  for (auto& thread : threads) thread.join();
  EXPECT_FALSE(fsm_.get(2000).has_value());
}
